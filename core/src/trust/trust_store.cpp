#include "trust/trust_store.h"

#include "model/sha256.h"
#include "trust/ed25519.h"

#include <fcntl.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>

namespace edgeflow::trust {

namespace fs = std::filesystem;

namespace {

std::atomic<std::uint64_t> g_nonce{1};

ef_status_t fail(std::string* error, ef_status_t status, const std::string& message) {
    if (error != nullptr) *error = message;
    return status;
}

std::string nonce() {
    return std::to_string(static_cast<long long>(::getpid())) + "-" +
           std::to_string(g_nonce.fetch_add(1));
}

bool write_all(int fd, const char* data, std::size_t size) {
    std::size_t written = 0;
    while (written < size) {
        const ssize_t n = ::write(fd, data + written, size - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        written += static_cast<std::size_t>(n);
    }
    return true;
}

bool fsync_dir(const std::string& path) {
    const int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) return false;
    const bool ok = ::fsync(fd) == 0;
    ::close(fd);
    return ok;
}

bool write_file_atomic(const std::string& path, const std::string& content, std::string* error) {
    const std::string temp = path + ".tmp." + nonce();
    const int fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        fail(error, EF_INTERNAL_ERROR, "cannot create trust state temporary file");
        return false;
    }
    bool ok = write_all(fd, content.data(), content.size());
    if (ok) ok = ::fsync(fd) == 0;
    if (::close(fd) != 0) ok = false;
    if (!ok) {
        ::unlink(temp.c_str());
        fail(error, EF_INTERNAL_ERROR, "cannot write trust state file");
        return false;
    }
    if (::rename(temp.c_str(), path.c_str()) != 0) {
        ::unlink(temp.c_str());
        fail(error, EF_INTERNAL_ERROR, "cannot commit trust state file");
        return false;
    }
    fsync_dir(fs::path(path).parent_path().string());
    return true;
}

bool read_text_file(const std::string& path, std::string* out) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream.is_open()) return false;
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    if (!stream.good() && !stream.eof()) return false;
    *out = buffer.str();
    return true;
}

bool parse_u64(const std::string& text, std::uint64_t* out) {
    if (text.empty() || text.size() > 20) return false;
    std::uint64_t value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        const std::uint64_t digit = static_cast<std::uint64_t>(c - '0');
        if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) return false;
        value = value * 10 + digit;
    }
    *out = value;
    return true;
}

bool parse_i64(const std::string& text, std::int64_t* out) {
    if (text.empty()) return false;
    std::string digits = text;
    const bool negative = text[0] == '-';
    if (negative) digits = text.substr(1);
    std::uint64_t value = 0;
    if (!parse_u64(digits, &value) ||
        value > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        return false;
    }
    *out = negative ? -static_cast<std::int64_t>(value) : static_cast<std::int64_t>(value);
    return true;
}

bool all_zero(const std::uint8_t key[EF_TRUST_PUBLIC_KEY_SIZE]) {
    for (std::size_t i = 0; i < EF_TRUST_PUBLIC_KEY_SIZE; ++i) {
        if (key[i] != 0) return false;
    }
    return true;
}

bool add_saturated(std::int64_t value, std::int64_t delta) {
    (void)value;
    (void)delta;
    return false;
}

void copy_cstr(char* destination, std::size_t capacity, const std::string& source) {
    if (capacity == 0) return;
    const std::size_t length = source.size() < capacity - 1 ? source.size() : capacity - 1;
    std::memcpy(destination, source.data(), length);
    destination[length] = '\0';
}

void set_verdict(
    ef_trust_verdict_report_t* report,
    ef_trust_verdict_t verdict,
    const std::string& reason) {
    report->verdict = verdict;
    copy_cstr(report->reason, sizeof report->reason, reason);
}

}  // namespace

ef_status_t TrustStore::validate_keys(
    const ef_trust_key_t* keys,
    std::uint32_t key_count,
    std::uint32_t min_signatures,
    std::vector<TrustKey>* out_keys,
    std::string* error) {
    if (keys == nullptr || out_keys == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, "trust key array is null");
    }
    if (key_count == 0 || key_count > EF_TRUST_MAX_KEYS) {
        return fail(error, EF_INVALID_ARGUMENT, "trust key count is out of range");
    }
    if (min_signatures == 0 || min_signatures > key_count) {
        return fail(error, EF_INVALID_ARGUMENT, "min_signatures is out of range");
    }
    std::vector<TrustKey> parsed;
    std::set<std::pair<std::string, std::string>> seen;
    for (std::uint32_t index = 0; index < key_count; ++index) {
        const ef_trust_key_t& source = keys[index];
        if (source.struct_size < sizeof(ef_trust_key_t)) {
            return fail(error, EF_INVALID_ARGUMENT, "trust key struct is too small");
        }
        if (source.struct_version != EF_TRUST_KEY_VERSION) {
            return fail(error, EF_NOT_SUPPORTED, "unsupported trust key struct_version");
        }
        if (source.flags != 0) {
            return fail(error, EF_INVALID_ARGUMENT, "unknown critical trust key flag set");
        }
        if (source.algorithm == nullptr || std::strcmp(source.algorithm, "ed25519") != 0) {
            return fail(error, EF_NOT_SUPPORTED, "unsupported trust key algorithm");
        }
        TrustKey key;
        key.publisher_id = source.publisher_id;
        key.key_id = source.key_id;
        if (!valid_publisher_id(key.publisher_id)) {
            return fail(error, EF_INVALID_ARGUMENT, "trust key publisher_id is invalid");
        }
        if (!valid_key_id(key.key_id)) {
            return fail(error, EF_INVALID_ARGUMENT, "trust key key_id is invalid");
        }
        if (source.key_state != EF_TRUST_KEY_ACTIVE && source.key_state != EF_TRUST_KEY_REVOKED) {
            return fail(error, EF_INVALID_ARGUMENT, "trust key state is invalid");
        }
        if (all_zero(source.public_key)) {
            return fail(error, EF_INVALID_ARGUMENT, "trust key public key is all zero");
        }
        if (!seen.insert({key.publisher_id, key.key_id}).second) {
            return fail(error, EF_INVALID_ARGUMENT, "duplicate publisher/key_id in trust roots");
        }
        key.state = source.key_state;
        std::memcpy(key.public_key.data(), source.public_key, EF_TRUST_PUBLIC_KEY_SIZE);
        parsed.push_back(std::move(key));
    }
    *out_keys = std::move(parsed);
    return EF_OK;
}

std::string TrustStore::state_path() const {
    return (fs::path(root_) / "trust.meta").string();
}

ef_status_t TrustStore::load_locked(std::string* error) {
    states_.clear();
    corrupt_ = false;
    const std::string path = state_path();
    std::error_code ec;
    if (!fs::exists(path, ec)) return EF_OK;
    std::string content;
    if (!read_text_file(path, &content)) {
        return fail(error, EF_INVALID_ARGUMENT, "cannot read trust state");
    }
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < content.size()) {
        const std::size_t newline = content.find('\n', start);
        if (newline == std::string::npos) {
            return fail(error, EF_INVALID_ARGUMENT, "trust state is not newline terminated");
        }
        lines.push_back(content.substr(start, newline - start));
        start = newline + 1;
    }
    if (lines.empty() || lines[0] != "EDGEFLOW-TRUST-STATE 1") {
        return fail(error, EF_INVALID_ARGUMENT, "trust state header is invalid");
    }
    std::map<std::string, TrustStateEntry> loaded;
    for (std::size_t index = 1; index < lines.size(); ++index) {
        std::vector<std::string> tokens;
        std::size_t token_start = 0;
        const std::string& line = lines[index];
        while (true) {
            const std::size_t space = line.find(' ', token_start);
            if (space == std::string::npos) {
                tokens.push_back(line.substr(token_start));
                break;
            }
            tokens.push_back(line.substr(token_start, space - token_start));
            token_start = space + 1;
        }
        if (tokens.size() != 6 || tokens[0] != "P") {
            return fail(error, EF_INVALID_ARGUMENT, "task trust state line is invalid");
        }
        std::uint64_t metadata_version = 0, rollback_epoch = 0;
        std::int64_t last_observed = 0;
        if (!valid_publisher_id(tokens[1]) ||
            !parse_u64(tokens[2], &metadata_version) || metadata_version < 1 ||
            !parse_u64(tokens[3], &rollback_epoch) || rollback_epoch < 1 ||
            !parse_i64(tokens[4], &last_observed) || last_observed < 0 ||
            !edgeflow::model::is_sha256_hex(tokens[5]) ||
            loaded.find(tokens[1]) != loaded.end()) {
            return fail(error, EF_INVALID_ARGUMENT, "trust state entry is invalid");
        }
        TrustStateEntry entry;
        entry.metadata_version = metadata_version;
        entry.rollback_epoch = rollback_epoch;
        entry.last_observed_time = last_observed;
        entry.metadata_digest = tokens[5];
        loaded[tokens[1]] = std::move(entry);
    }
    states_ = std::move(loaded);
    return EF_OK;
}

ef_status_t TrustStore::persist_locked(
    const std::map<std::string, TrustStateEntry>& states,
    std::string* error) const {
    std::ostringstream out;
    out << "EDGEFLOW-TRUST-STATE 1\n";
    for (const auto& entry : states) {
        out << "P " << entry.first << ' ' << entry.second.metadata_version << ' '
            << entry.second.rollback_epoch << ' ' << entry.second.last_observed_time << ' '
            << entry.second.metadata_digest << "\n";
    }
    if (!write_file_atomic(state_path(), out.str(), error)) {
        return EF_INTERNAL_ERROR;
    }
    return EF_OK;
}

ef_status_t TrustStore::create(
    const ef_trust_store_config_t* config,
    std::shared_ptr<TrustStore>* out_store,
    std::string* error) {
    if (out_store == nullptr) return fail(error, EF_INVALID_ARGUMENT, "trust store output is null");
    *out_store = nullptr;
    if (config == nullptr || config->struct_size < sizeof(ef_trust_store_config_t)) {
        return fail(error, EF_INVALID_ARGUMENT, "trust store config is null or undersized");
    }
    if (config->struct_version != EF_TRUST_STORE_CONFIG_VERSION) {
        return fail(error, EF_NOT_SUPPORTED, "unsupported trust store config version");
    }
    if (config->flags != 0) {
        return fail(error, EF_INVALID_ARGUMENT, "unknown critical trust store config flag");
    }
    if (config->storage_root == nullptr || config->storage_root[0] == '\0') {
        return fail(error, EF_INVALID_ARGUMENT, "trust store storage_root is missing");
    }
    if (config->max_clock_skew_seconds < 0) {
        return fail(error, EF_INVALID_ARGUMENT, "max_clock_skew_seconds must be >= 0");
    }
    std::vector<TrustKey> keys;
    ef_status_t status = validate_keys(config->keys, config->key_count,
                                       config->min_signatures, &keys, error);
    if (status != EF_OK) return status;

    std::error_code ec;
    fs::create_directories(fs::path(config->storage_root), ec);
    if (ec) return fail(error, EF_INTERNAL_ERROR, "cannot create trust store directory");

    auto store = std::shared_ptr<TrustStore>(new TrustStore());
    store->root_ = config->storage_root;
    store->keys_ = std::move(keys);
    store->min_signatures_ = config->min_signatures;
    store->max_clock_skew_seconds_ = config->max_clock_skew_seconds;
    {
        std::lock_guard<std::mutex> lock(store->mutex_);
        const ef_status_t loaded = store->load_locked(error);
        if (loaded != EF_OK) {
            // Preserve corrupt trust state and fail closed until an explicit
            // owner-approved reset (never silently reset the floor).
            store->corrupt_ = true;
            store->states_.clear();
            std::error_code rename_ec;
            fs::rename(store->state_path(),
                       (fs::path(store->root_) / ("trust.meta.corrupt." + nonce())).string(),
                       rename_ec);
        }
    }
    *out_store = store;
    return EF_OK;
}

ef_status_t TrustStore::verify(
    const ef_signed_manifest_t* signed_manifest,
    std::int64_t now_unix,
    ef_trust_verdict_report_t* out_verdict,
    ManifestData* out_manifest,
    std::string* error) {
    if (signed_manifest == nullptr || out_verdict == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, "verify argument is null");
    }
    std::lock_guard<std::mutex> lock(mutex_);
    std::memset(out_verdict, 0, sizeof(*out_verdict));
    out_verdict->struct_size = sizeof(*out_verdict);
    out_verdict->struct_version = EF_TRUST_VERDICT_VERSION;
    out_verdict->required_signatures = min_signatures_;

    SignedMeta meta;
    ef_trust_verdict_t parse_verdict = EF_TRUST_VERDICT_MALFORMED;
    std::string reason;
    const ef_status_t parse_status =
        parse_signed_manifest(signed_manifest, &meta, &parse_verdict, &reason);
    if (parse_status != EF_OK) {
        set_verdict(out_verdict, parse_verdict, reason);
        return EF_OK;
    }
    copy_cstr(out_verdict->publisher_id, sizeof out_verdict->publisher_id, meta.publisher_id);
    out_verdict->metadata_version = meta.metadata_version;
    out_verdict->rollback_epoch = meta.rollback_epoch;
    out_verdict->issued_at_unix = meta.issued_at_unix;
    out_verdict->expires_at_unix = meta.expires_at_unix;
    copy_cstr(out_verdict->manifest_digest, sizeof out_verdict->manifest_digest,
              meta.manifest.digest);
    const std::string payload = build_signed_payload(meta);
    const std::string metadata_digest = metadata_digest_hex(meta);
    copy_cstr(out_verdict->metadata_digest, sizeof out_verdict->metadata_digest, metadata_digest);

    if (corrupt_) {
        set_verdict(out_verdict, EF_TRUST_VERDICT_POLICY_REJECTED,
                    "trust state is corrupt; explicit recovery reset is required");
        return EF_OK;
    }
    if (now_unix < 0) {
        set_verdict(out_verdict, EF_TRUST_VERDICT_MALFORMED, "now_unix is negative");
        return EF_OK;
    }

    // Signature envelope verification: fail closed on any unknown/revoked key
    // or invalid signature; threshold counts distinct valid active keys.
    std::set<std::string> valid_keys;
    for (const SignatureData& signature : meta.signatures) {
        const TrustKey* key = nullptr;
        for (const TrustKey& candidate : keys_) {
            if (candidate.publisher_id == meta.publisher_id &&
                candidate.key_id == signature.key_id) {
                key = &candidate;
                break;
            }
        }
        if (key == nullptr) {
            set_verdict(out_verdict, EF_TRUST_VERDICT_UNKNOWN_KEY,
                        "signature key is not enrolled for publisher");
            return EF_OK;
        }
        if (key->state == EF_TRUST_KEY_REVOKED) {
            set_verdict(out_verdict, EF_TRUST_VERDICT_REVOKED,
                        "signature key is revoked");
            return EF_OK;
        }
        if (!verify_ed25519(key->public_key.data(),
                            reinterpret_cast<const std::uint8_t*>(payload.data()),
                            payload.size(), signature.signature.data())) {
            set_verdict(out_verdict, EF_TRUST_VERDICT_UNTRUSTED,
                        "signature verification failed");
            return EF_OK;
        }
        valid_keys.insert(signature.key_id);
    }
    if (valid_keys.size() < min_signatures_) {
        set_verdict(out_verdict, EF_TRUST_VERDICT_THRESHOLD_FAILED,
                    "not enough distinct valid signatures");
        return EF_OK;
    }
    out_verdict->valid_signatures = static_cast<std::uint32_t>(valid_keys.size());
    copy_cstr(out_verdict->key_id, sizeof out_verdict->key_id, *valid_keys.begin());

    // Freshness and durable replay/rollback policy.
    if (now_unix > meta.expires_at_unix) {
        set_verdict(out_verdict, EF_TRUST_VERDICT_EXPIRED, "signed metadata is expired");
        return EF_OK;
    }
    if (meta.issued_at_unix > now_unix &&
        meta.issued_at_unix - now_unix > max_clock_skew_seconds_) {
        set_verdict(out_verdict, EF_TRUST_VERDICT_NOT_YET_VALID,
                    "signed metadata is not yet valid");
        return EF_OK;
    }
    const auto existing = states_.find(meta.publisher_id);
    if (existing != states_.end()) {
        const TrustStateEntry& prior = existing->second;
        bool idempotent = false;
        if (meta.metadata_version < prior.metadata_version) {
            set_verdict(out_verdict, EF_TRUST_VERDICT_REPLAY,
                        "stale metadata version replay rejected");
            return EF_OK;
        }
        if (meta.metadata_version == prior.metadata_version) {
            if (metadata_digest == prior.metadata_digest) {
                idempotent = true;
            } else {
                set_verdict(out_verdict, EF_TRUST_VERDICT_CONFLICT,
                            "same metadata version with a different digest");
                return EF_OK;
            }
        } else if (meta.rollback_epoch < prior.rollback_epoch) {
            set_verdict(out_verdict, EF_TRUST_VERDICT_ROLLBACK_REJECTED,
                        "security rollback epoch decreased");
            return EF_OK;
        }
        if (now_unix < prior.last_observed_time &&
            prior.last_observed_time - now_unix > max_clock_skew_seconds_) {
            set_verdict(out_verdict, EF_TRUST_VERDICT_CLOCK_ROLLBACK,
                        "device clock moved backwards beyond allowed skew");
            return EF_OK;
        }
        (void)idempotent;
    }

    std::map<std::string, TrustStateEntry> next = states_;
    TrustStateEntry updated;
    if (existing != states_.end()) updated = existing->second;
    if (meta.metadata_version > updated.metadata_version) {
        updated.metadata_version = meta.metadata_version;
    }
    if (meta.rollback_epoch > updated.rollback_epoch) {
        updated.rollback_epoch = meta.rollback_epoch;
    }
    if (now_unix > updated.last_observed_time) {
        updated.last_observed_time = now_unix;
    }
    updated.metadata_digest = metadata_digest;
    next[meta.publisher_id] = updated;
    const ef_status_t persisted = persist_locked(next, error);
    if (persisted != EF_OK) {
        set_verdict(out_verdict, EF_TRUST_VERDICT_POLICY_REJECTED,
                    "failed to persist trust state");
        return persisted;
    }
    states_ = std::move(next);
    set_verdict(out_verdict, EF_TRUST_VERDICT_TRUSTED, "trusted");
    if (out_manifest != nullptr) *out_manifest = meta.manifest;
    return EF_OK;
}

ef_status_t TrustStore::update_roots(
    const ef_trust_key_t* keys,
    std::uint32_t key_count,
    std::uint32_t min_signatures,
    std::string* error) {
    std::vector<TrustKey> parsed;
    const ef_status_t status = validate_keys(keys, key_count, min_signatures, &parsed, error);
    if (status != EF_OK) return status;
    std::lock_guard<std::mutex> lock(mutex_);
    keys_ = std::move(parsed);
    min_signatures_ = min_signatures;
    return EF_OK;
}

ef_status_t TrustStore::reset_state(
    std::uint32_t flags,
    std::uint64_t* out_prev_metadata_version,
    std::uint64_t* out_prev_rollback_epoch,
    std::string* error) {
    if (flags != EF_TRUST_RESET_APPROVED) {
        return fail(error, EF_INVALID_ARGUMENT,
                    "trust state reset requires explicit owner-approved flag");
    }
    std::lock_guard<std::mutex> lock(mutex_);
    std::uint64_t prev_metadata = 0;
    std::uint64_t prev_epoch = 0;
    for (const auto& entry : states_) {
        if (entry.second.metadata_version > prev_metadata) {
            prev_metadata = entry.second.metadata_version;
        }
        if (entry.second.rollback_epoch > prev_epoch) prev_epoch = entry.second.rollback_epoch;
    }
    std::map<std::string, TrustStateEntry> empty;
    const ef_status_t persisted = persist_locked(empty, error);
    if (persisted != EF_OK) return persisted;
    states_.clear();
    corrupt_ = false;
    if (out_prev_metadata_version != nullptr) *out_prev_metadata_version = prev_metadata;
    if (out_prev_rollback_epoch != nullptr) *out_prev_rollback_epoch = prev_epoch;
    return EF_OK;
}

ef_status_t TrustStore::get_state(
    const std::string& publisher_id,
    ef_trust_state_t* out_state,
    std::string* error) const {
    if (out_state == nullptr) return fail(error, EF_INVALID_ARGUMENT, "state output is null");
    if (!valid_publisher_id(publisher_id)) {
        return fail(error, EF_INVALID_ARGUMENT, "publisher_id is invalid");
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (corrupt_) {
        return fail(error, EF_INVALID_STATE,
                    "trust state is corrupt; explicit recovery reset is required");
    }
    const auto it = states_.find(publisher_id);
    if (it == states_.end()) {
        return fail(error, EF_NOT_FOUND, "no trust state recorded for publisher");
    }
    std::memset(out_state, 0, sizeof(*out_state));
    out_state->struct_size = sizeof(*out_state);
    out_state->struct_version = EF_TRUST_STATE_VERSION;
    copy_cstr(out_state->publisher_id, sizeof out_state->publisher_id, publisher_id);
    out_state->metadata_version = it->second.metadata_version;
    out_state->rollback_epoch = it->second.rollback_epoch;
    out_state->last_observed_time = it->second.last_observed_time;
    copy_cstr(out_state->metadata_digest, sizeof out_state->metadata_digest,
              it->second.metadata_digest);
    return EF_OK;
}

}  // namespace edgeflow::trust
