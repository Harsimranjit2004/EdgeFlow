#include "stream/stream_engine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <sstream>
#include <thread>

namespace edgeflow::stream {

namespace {

void copy_token(char* dest, size_t cap, const char* src) {
    if (cap == 0) return;
    std::snprintf(dest, cap, "%s", src == nullptr ? "" : src);
}

bool parse_u64(const std::string& text, uint64_t* out) {
    if (text.empty()) return false;
    uint64_t v = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        const uint64_t d = static_cast<uint64_t>(c - '0');
        if (v > (std::numeric_limits<uint64_t>::max() - d) / 10) return false;
        v = v * 10 + d;
    }
    *out = v;
    return true;
}

bool dtype_supported(uint32_t dtype) { return dtype >= EF_DTYPE_FLOAT32 && dtype <= EF_DTYPE_BOOL; }

uint32_t dtype_bytes(uint32_t dtype) {
    switch (dtype) {
        case EF_DTYPE_FLOAT32: return 4;
        case EF_DTYPE_FLOAT16: return 2;
        case EF_DTYPE_INT8:
        case EF_DTYPE_UINT8:
        case EF_DTYPE_BOOL: return 1;
        case EF_DTYPE_INT32: return 4;
        case EF_DTYPE_INT64: return 8;
        default: return 0;
    }
}

bool compute_bytes(uint32_t dtype, uint32_t rank, const uint64_t* dims, uint64_t* out) {
    const uint32_t elem = dtype_bytes(dtype);
    if (elem == 0) return false;
    uint64_t count = 1;
    for (uint32_t i = 0; i < rank; ++i) {
        if (dims[i] == 0 || dims[i] > (1ull << 30)) return false;
        if (count > std::numeric_limits<uint64_t>::max() / dims[i]) return false;
        count *= dims[i];
    }
    if (count > std::numeric_limits<uint64_t>::max() / elem) return false;
    *out = count * elem;
    return true;
}

uint32_t state_for_event(uint32_t event) {
    switch (event) {
        case EF_STREAM_EVENT_UNAVAILABLE: return EF_STREAM_STATE_UNAVAILABLE;
        case EF_STREAM_EVENT_PERMISSION_DENIED: return EF_STREAM_STATE_PERMISSION_DENIED;
        case EF_STREAM_EVENT_EOS: return EF_STREAM_STATE_EOS;
        case EF_STREAM_EVENT_FAILED: return EF_STREAM_STATE_FAILED;
        default: return EF_STREAM_STATE_FAILED;
    }
}

}  // namespace

void clear_error(ef_stream_error_t* error) {
    if (error == nullptr) return;
    std::memset(error, 0, sizeof *error);
    error->struct_size = sizeof *error;
    error->struct_version = EF_STREAM_ERROR_VERSION;
}

ef_status_t fail(ef_stream_error_t* error, ef_status_t status, uint32_t code,
                 const char* field, const char* message) {
    if (error != nullptr) {
        clear_error(error);
        error->status = status;
        error->code = code;
        if (field != nullptr) copy_token(error->field, sizeof error->field, field);
        if (message != nullptr) copy_token(error->message, sizeof error->message, message);
    }
    return status;
}

bool valid_token(const char* text, size_t max_len) {
    if (text == nullptr) return false;
    const size_t len = std::strlen(text);
    if (len == 0 || len > max_len) return false;
    for (size_t i = 0; i < len; ++i) {
        const char c = text[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' ||
                        c == ':' || c == '+';
        if (!ok) return false;
    }
    return true;
}

bool valid_digest(const char* text) {
    if (text == nullptr || std::strlen(text) != EF_MODEL_DIGEST_HEX) return false;
    for (size_t i = 0; i < EF_MODEL_DIGEST_HEX; ++i) {
        const char c = text[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

StreamManager::StreamManager(const ef_stream_config_t& config) : config_(config) {}

ef_status_t StreamManager::create(const ef_stream_config_t* config,
                                  std::shared_ptr<StreamManager>* out,
                                  ef_stream_error_t* error) {
    clear_error(error);
    if (out == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT, "stream",
                    "stream output is null");
    }
    *out = nullptr;
    if (config == nullptr || config->struct_size != sizeof(*config) ||
        config->struct_version != EF_STREAM_CONFIG_VERSION || config->flags != 0) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT, "config",
                    "stream config struct invalid");
    }
    if (!valid_token(config->stream_id, EF_STREAM_ID_MAX) ||
        !valid_token(config->source_id, EF_STREAM_ID_MAX) ||
        config->edge_count == 0 || config->edge_count > EF_STREAM_MAX_EDGES) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_FIELD, "config",
                    "stream/source ids or edge count invalid");
    }
    std::set<std::string> ids;
    for (uint32_t i = 0; i < config->edge_count; ++i) {
        const auto& e = config->edges[i];
        if (e.struct_size != sizeof(e) || e.struct_version != EF_STREAM_EDGE_CONFIG_VERSION ||
            e.flags != 0 || !valid_token(e.edge_id, EF_STREAM_EDGE_ID_MAX) ||
            e.capacity_items < 1 || e.capacity_items > EF_STREAM_CAPACITY_ITEMS_MAX ||
            e.capacity_bytes < EF_STREAM_SLOT_OVERHEAD_BYTES + 1 ||
            e.capacity_bytes > (1ull << 30) ||
            e.policy < EF_STREAM_POLICY_LATEST_ONLY ||
            e.policy > EF_STREAM_POLICY_BLOCK_IF_ALLOWED ||
            e.topology < EF_STREAM_TOPOLOGY_SPSC || e.topology > EF_STREAM_TOPOLOGY_MPSC ||
            e.producer_may_block > 1) {
            return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_FIELD, "edge_config",
                        "edge config fields invalid or out of bounds");
        }
        if (e.policy == EF_STREAM_POLICY_BLOCK_IF_ALLOWED && e.producer_may_block != 1) {
            return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_BLOCK_FORBIDDEN, "policy",
                        "blocking policy rejected for producer not allowed to block");
        }
        const uint64_t max_packet =
            e.max_packet_bytes == 0 ? EF_STREAM_MAX_PACKET_BYTES : e.max_packet_bytes;
        if (max_packet > EF_STREAM_MAX_PACKET_BYTES ||
            max_packet + EF_STREAM_SLOT_OVERHEAD_BYTES > e.capacity_bytes) {
            return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_FIELD, "max_packet_bytes",
                        "edge max packet bytes exceed configured byte capacity");
        }
        if (!ids.insert(e.edge_id).second) {
            return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_FIELD, "edge_id",
                        "duplicate edge id");
        }
    }
    auto manager = std::shared_ptr<StreamManager>(new StreamManager(*config));
    for (uint32_t i = 0; i < config->edge_count; ++i) {
        auto edge = std::make_unique<Edge>();
        edge->config = config->edges[i];
        edge->config.max_packet_bytes = edge->config.max_packet_bytes == 0
                                            ? EF_STREAM_MAX_PACKET_BYTES
                                            : edge->config.max_packet_bytes;
        edge->ring.resize(edge->config.capacity_items);
        manager->edge_index_[edge->config.edge_id] = i;
        manager->edges_.push_back(std::move(edge));
    }
    *out = manager;
    return EF_OK;
}

StreamManager::Edge* StreamManager::find_edge_locked(const std::string& id) const {
    auto it = edge_index_.find(id);
    return it == edge_index_.end() ? nullptr : edges_[it->second].get();
}

uint64_t StreamManager::insert_payload_locked(uint32_t edge_index,
                                              std::shared_ptr<std::vector<uint8_t>> data) {
    const uint64_t token = next_token_++;
    if (token == 0) return 0;
    Payload p;
    p.bytes = std::move(data);
    p.edge_index = edge_index;
    payloads_.emplace(token, std::move(p));
    return token;
}

void StreamManager::release_token_locked(uint64_t token, bool count_double,
                                         uint32_t* edge_index_out) {
    auto it = payloads_.find(token);
    if (it == payloads_.end()) {
        if (count_double && released_lookup_.count(token)) {
            if (edge_index_out != nullptr) *edge_index_out = 0xFFFFFFFFu;
        }
        return;
    }
    const uint32_t edge_index = it->second.edge_index;
    if (edge_index_out != nullptr) *edge_index_out = edge_index;
    payloads_.erase(it);
    recently_released_.push_back(token);
    released_lookup_.insert(token);
    if (recently_released_.size() > 1024) {
        released_lookup_.erase(recently_released_.front());
        recently_released_.pop_front();
    }
    if (edge_index < edges_.size() && edges_[edge_index]) {
        // Callers hold the edge mutex when releasing queued/evicted slots; payload-only
        // releases update counters in release_packet via payload record instead.
    }
}

void StreamManager::drop_all_edges_locked(uint32_t* dropped_total) {
    uint32_t total = 0;
    for (auto& edge_ptr : edges_) {
        Edge& edge = *edge_ptr;
        std::lock_guard<std::mutex> edge_lock(edge.mutex);
        std::lock_guard<std::mutex> payload_lock(payload_mutex_);
        for (uint32_t i = 0; i < edge.count; ++i) {
            const Slot& slot = edge.ring[edge.head];
            payloads_.erase(slot.token);
            recently_released_.push_back(slot.token);
            released_lookup_.insert(slot.token);
            if (recently_released_.size() > 1024) {
                released_lookup_.erase(recently_released_.front());
                recently_released_.pop_front();
            }
            edge.head = (edge.head + 1) % edge.config.capacity_items;
            edge.dropped_packets++;
            edge.dropped_bytes += slot.bytes;
            edge.released_payloads++;
            total++;
        }
        edge.count = 0;
        edge.bytes = 0;
        edge.head = 0;
        edge.tail = 0;
        edge.pending_gap_valid = false;
        edge.pending_gap_count = 0;
        edge.sequence_valid = false;
        edge.last_sequence = 0;
        edge.eos_seen = false;
        edge.cv.notify_all();
    }
    if (dropped_total != nullptr) *dropped_total = total;
}

ef_status_t StreamManager::source_command(uint32_t command, uint64_t now_ns,
                                          ef_stream_source_result_t* out,
                                          ef_stream_error_t* error) {
    clear_error(error);
    if (out == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT, "result",
                    "source result output is null");
    }
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_STREAM_SOURCE_RESULT_VERSION;
    (void)now_ns;
    if (command < EF_STREAM_CMD_CONFIGURE || command > EF_STREAM_CMD_RESTART) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_ENUM, "command",
                    "source command is invalid");
    }
    uint32_t event = EF_STREAM_EVENT_NONE;
    uint32_t dropped = 0;
    {
        std::lock_guard<std::mutex> lock(source_mutex_);
        const uint32_t prev_state = state_;
        switch (command) {
            case EF_STREAM_CMD_CONFIGURE:
                if (state_ == EF_STREAM_STATE_CONFIGURED) {
                    event = EF_STREAM_EVENT_DUPLICATE_COMMAND;
                } else if (state_ == EF_STREAM_STATE_STOPPED) {
                    state_ = EF_STREAM_STATE_CONFIGURED;
                    event = EF_STREAM_EVENT_STOPPED; /* configured after stop */
                } else {
                    return fail(error, EF_INVALID_STATE, EF_STREAM_ERR_INVALID_STATE, "command",
                                "configure is only valid from stopped/configured");
                }
                break;
            case EF_STREAM_CMD_START:
                if (state_ == EF_STREAM_STATE_RUNNING) {
                    event = EF_STREAM_EVENT_DUPLICATE_COMMAND;
                } else if (state_ == EF_STREAM_STATE_CONFIGURED ||
                           state_ == EF_STREAM_STATE_STOPPED) {
                    if (generation_ == std::numeric_limits<uint64_t>::max()) {
                        event = EF_STREAM_EVENT_GENERATION_OVERFLOW;
                        state_ = EF_STREAM_STATE_FAILED;
                        last_event_ = event;
                        out->state = state_;
                        out->event = event;
                        out->generation = generation_;
                        return fail(error, EF_QUOTA, EF_STREAM_ERR_GENERATION_OVERFLOW, "generation",
                                    "source generation overflow");
                    }
                    generation_++;
                    state_ = EF_STREAM_STATE_RUNNING;
                    event = EF_STREAM_EVENT_STARTED;
                } else {
                    return fail(error, EF_INVALID_STATE, EF_STREAM_ERR_INVALID_STATE, "command",
                                "start is invalid from current source state");
                }
                break;
            case EF_STREAM_CMD_PAUSE:
                if (state_ == EF_STREAM_STATE_RUNNING) {
                    state_ = EF_STREAM_STATE_PAUSED;
                    event = EF_STREAM_EVENT_PAUSED;
                } else if (state_ == EF_STREAM_STATE_PAUSED) {
                    event = EF_STREAM_EVENT_DUPLICATE_COMMAND;
                } else {
                    return fail(error, EF_INVALID_STATE, EF_STREAM_ERR_INVALID_STATE, "command",
                                "pause requires running state");
                }
                break;
            case EF_STREAM_CMD_RESUME:
                if (state_ == EF_STREAM_STATE_PAUSED) {
                    state_ = EF_STREAM_STATE_RUNNING;
                    event = EF_STREAM_EVENT_RESUMED;
                } else if (state_ == EF_STREAM_STATE_RUNNING) {
                    event = EF_STREAM_EVENT_DUPLICATE_COMMAND;
                } else {
                    return fail(error, EF_INVALID_STATE, EF_STREAM_ERR_INVALID_STATE, "command",
                                "resume requires paused state");
                }
                break;
            case EF_STREAM_CMD_STOP:
                if (state_ == EF_STREAM_STATE_STOPPED) {
                    event = EF_STREAM_EVENT_DUPLICATE_COMMAND;
                } else {
                    if (generation_ != std::numeric_limits<uint64_t>::max()) generation_++;
                    state_ = EF_STREAM_STATE_STOPPED;
                    event = EF_STREAM_EVENT_STOPPED;
                }
                break;
            case EF_STREAM_CMD_RESTART:
                if (generation_ == std::numeric_limits<uint64_t>::max()) {
                    event = EF_STREAM_EVENT_GENERATION_OVERFLOW;
                    state_ = EF_STREAM_STATE_FAILED;
                    last_event_ = event;
                    out->state = state_;
                    out->event = event;
                    out->generation = generation_;
                    return fail(error, EF_QUOTA, EF_STREAM_ERR_GENERATION_OVERFLOW, "generation",
                                "source generation overflow");
                }
                generation_++;
                state_ = EF_STREAM_STATE_RUNNING;
                event = EF_STREAM_EVENT_RESTARTED;
                break;
            default:
                return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_ENUM, "command",
                            "unsupported source command");
        }
        last_event_ = event;
        out->state = state_;
        out->event = event;
        out->generation = generation_;
        if (prev_state == EF_STREAM_STATE_RUNNING && command == EF_STREAM_CMD_STOP) {
            /* drop below */
        }
    }
    if (command == EF_STREAM_CMD_STOP || command == EF_STREAM_CMD_RESTART) {
        drop_all_edges_locked(&dropped);
        out->dropped_packets = dropped;
    }
    return EF_OK;
}

ef_status_t StreamManager::source_event(uint32_t event, ef_stream_source_result_t* out,
                                        ef_stream_error_t* error) {
    clear_error(error);
    if (out == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT, "result",
                    "source result output is null");
    }
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_STREAM_SOURCE_RESULT_VERSION;
    if (event != EF_STREAM_EVENT_UNAVAILABLE && event != EF_STREAM_EVENT_PERMISSION_DENIED &&
        event != EF_STREAM_EVENT_EOS && event != EF_STREAM_EVENT_FAILED) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_ENUM, "event",
                    "unsupported injected source event");
    }
    bool drop = false;
    {
        std::lock_guard<std::mutex> lock(source_mutex_);
        if (event == EF_STREAM_EVENT_EOS) {
            if (state_ == EF_STREAM_STATE_EOS) {
                out->event = EF_STREAM_EVENT_NONE;
                out->state = state_;
                out->generation = generation_;
                return EF_OK;
            }
            state_ = EF_STREAM_STATE_EOS;
            last_event_ = EF_STREAM_EVENT_EOS;
        } else {
            state_ = state_for_event(event);
            last_event_ = event;
            if (generation_ != std::numeric_limits<uint64_t>::max()) generation_++;
            drop = true;
        }
        out->state = state_;
        out->event = last_event_;
        out->generation = generation_;
    }
    uint32_t dropped = 0;
    if (drop) {
        drop_all_edges_locked(&dropped);
        out->dropped_packets = dropped;
    }
    return EF_OK;
}

ef_status_t StreamManager::source_state(ef_stream_source_state_t* out,
                                        ef_stream_error_t* error) const {
    clear_error(error);
    if (out == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT, "state",
                    "source state output is null");
    }
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_STREAM_SOURCE_STATE_VERSION;
    std::lock_guard<std::mutex> lock(source_mutex_);
    out->state = state_;
    out->last_event = last_event_;
    out->generation = generation_;
    return EF_OK;
}

ef_status_t StreamManager::push(const ef_stream_push_t* push, ef_stream_packet_t* out_packet,
                                ef_stream_error_t* error) {
    clear_error(error);
    if (out_packet == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT, "packet",
                    "packet output is null");
    }
    std::memset(out_packet, 0, sizeof *out_packet);
    out_packet->struct_size = sizeof *out_packet;
    out_packet->struct_version = EF_STREAM_PACKET_VERSION;
    if (push == nullptr || push->struct_size != sizeof(*push) ||
        push->struct_version != EF_STREAM_PUSH_VERSION || push->flags != 0) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT, "push",
                    "push request struct is invalid");
    }
    if (std::strcmp(push->stream_id, config_.stream_id) != 0 ||
        std::strcmp(push->source_id, config_.source_id) != 0) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_MALFORMED_PACKET, "stream_id",
                    "packet stream/source identity does not match stream manager");
    }
    auto edge_it = edge_index_.find(push->edge_id);
    if (edge_it == edge_index_.end()) {
        return fail(error, EF_NOT_FOUND, EF_STREAM_ERR_UNKNOWN_EDGE, "edge_id",
                    "packet edge is not configured");
    }
    const uint32_t edge_index = edge_it->second;
    Edge& edge = *edges_[edge_index];
    if (!valid_token(push->clock_id, EF_STREAM_ID_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_UNKNOWN_CLOCK, "clock_id",
                    "source clock identity is missing or invalid");
    }
    if (!dtype_supported(push->payload_dtype) || push->payload_rank == 0 ||
        push->payload_rank > EF_STREAM_MAX_DIMENSIONS ||
        push->payload_layout < EF_CONTRACT_LAYOUT_NCHW ||
        push->payload_layout > EF_CONTRACT_LAYOUT_FLAT) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_UNKNOWN_PAYLOAD_TYPE, "payload",
                    "payload dtype/rank/layout metadata invalid");
    }
    uint64_t expected_bytes = 0;
    if (!compute_bytes(push->payload_dtype, push->payload_rank, push->payload_dims,
                       &expected_bytes)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_MALFORMED_PACKET, "payload_dims",
                    "payload dimensions invalid or overflow");
    }
    if (push->payload_bytes != expected_bytes ||
        push->payload_bytes > EF_STREAM_MAX_PACKET_BYTES ||
        (push->payload_bytes > 0 && push->payload_data == nullptr)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_MALFORMED_PACKET, "payload_bytes",
                    "payload size does not match dtype/shape metadata");
    }
    if (push->contract_digest[0] != '\0' && !valid_digest(push->contract_digest)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_MALFORMED_PACKET, "contract_digest",
                    "contract digest must be empty or 64 lowercase hex");
    }
    if ((push->packet_flags & ~(EF_STREAM_PACKET_FLAG_EOS | EF_STREAM_PACKET_FLAG_DISCONTINUITY)) != 0) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_FIELD, "packet_flags",
                    "caller packet flags may only declare EOS/DISCONTINUITY");
    }
    uint64_t mapped = 0;
    bool mapping_valid = push->timestamp_mapping_valid != 0;
    if (push->timestamp_mapping_valid > 1) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_CLOCK_MAPPING, "mapping",
                    "timestamp mapping validity flag invalid");
    }
    if (mapping_valid) {
        if (push->clock_mapping_method != EF_STREAM_CLOCK_MAPPING_OFFSET &&
            push->clock_mapping_method != EF_STREAM_CLOCK_MAPPING_PLATFORM_SYNC) {
            return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_CLOCK_MAPPING, "mapping",
                        "unsupported or invalid clock mapping method");
        }
        if (push->clock_mapping_uncertainty_ns > (1ull << 40) ||
            push->clock_mapping_age_ns > (1ull << 40)) {
            return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_CLOCK_MAPPING,
                        "uncertainty", "clock mapping uncertainty/age exceeds bounds");
        }
        if (push->clock_mapping_method == EF_STREAM_CLOCK_MAPPING_OFFSET) {
            if (push->source_timestamp_ns >
                std::numeric_limits<uint64_t>::max() - push->clock_mapping_offset_ns) {
                return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_CLOCK_MAPPING,
                            "offset", "clock offset mapping overflows");
            }
            mapped = push->source_timestamp_ns + push->clock_mapping_offset_ns;
        } else {
            mapped = push->mapped_monotonic_ns;
        }
    } else {
        if (push->clock_mapping_method != EF_STREAM_CLOCK_MAPPING_NONE ||
            push->mapped_monotonic_ns != 0) {
            return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_CLOCK_MAPPING,
                        "mapped_monotonic_ns",
                        "unmapped timestamp must not provide a mapped monotonic value");
        }
    }
    if (push->deadline_valid > 1) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_FIELD, "deadline",
                    "deadline validity flag invalid");
    }
    if (push->deadline_valid == 1 && push->deadline_monotonic_ns <= push->now_monotonic_ns) {
        std::lock_guard<std::mutex> edge_lock(edge.mutex);
        edge.deadline_rejected++;
        return fail(error, EF_TIMEOUT, EF_STREAM_ERR_DEADLINE_EXPIRED, "deadline",
                    "packet deadline is already expired at enqueue time");
    }
    const uint64_t cost = push->payload_bytes + EF_STREAM_SLOT_OVERHEAD_BYTES;
    const uint64_t max_packet = edge.config.max_packet_bytes;
    if (push->payload_bytes > max_packet) {
        std::lock_guard<std::mutex> edge_lock(edge.mutex);
        edge.rejected_packets++;
        return fail(error, EF_QUOTA, EF_STREAM_ERR_PACKET_OVERSIZE, "payload_bytes",
                    "packet exceeds edge max packet bytes");
    }
    /* Copy borrowed bytes only once the request is otherwise valid. */
    std::shared_ptr<std::vector<uint8_t>> data;
    try {
        data = std::make_shared<std::vector<uint8_t>>(
            static_cast<const uint8_t*>(push->payload_data),
            static_cast<const uint8_t*>(push->payload_data) + push->payload_bytes);
    } catch (...) {
        return fail(error, EF_OUT_OF_MEMORY, EF_STREAM_ERR_PACKET_OVERSIZE, "payload",
                    "payload allocation failed");
    }

    std::unique_lock<std::mutex> edge_lock(edge.mutex);
    for (;;) {
        bool source_ok = false;
        bool stale = false;
        bool state_bad = false;
        {
            std::lock_guard<std::mutex> src_lock(source_mutex_);
            if (push->generation != generation_) {
                stale = true;
            } else if (state_ != EF_STREAM_STATE_RUNNING) {
                state_bad = true;
            } else {
                source_ok = true;
            }
        }
        if (stale) {
            edge.stale_generation_rejected++;
            return fail(error, EF_STALE, EF_STREAM_ERR_STALE_GENERATION, "generation",
                        "packet generation is stale (source stopped/restarted)");
        }
        if (state_bad) {
            edge.rejected_packets++;
            return fail(error, EF_INVALID_STATE, EF_STREAM_ERR_INVALID_STATE, "state",
                        "source is not running (paused/stopped/eos/unavailable/failed)");
        }
        (void)source_ok;
        if (edge.sequence_valid && push->sequence <= edge.last_sequence) {
            edge.sequence_rejected++;
            return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_SEQUENCE_ORDER, "sequence",
                        "source sequence must be strictly increasing within a generation");
        }
        if (edge.eos_seen) {
            edge.rejected_packets++;
            return fail(error, EF_INVALID_STATE, EF_STREAM_ERR_INVALID_STATE, "sequence",
                        "packet arrives after EOS on this edge");
        }
        const bool full = edge.count >= edge.config.capacity_items ||
                          edge.bytes + cost > edge.config.capacity_bytes;
        if (!full) break;
        if (edge.config.policy == EF_STREAM_POLICY_LATEST_ONLY) {
            while (edge.count > 0 &&
                   (edge.count >= edge.config.capacity_items ||
                    edge.bytes + cost > edge.config.capacity_bytes)) {
                Slot& victim = edge.ring[edge.head];
                edge.head = (edge.head + 1) % edge.config.capacity_items;
                edge.count--;
                edge.bytes -= victim.bytes;
                edge.dropped_packets++;
                edge.dropped_bytes += victim.bytes;
                edge.released_payloads++;
                if (!edge.pending_gap_valid) {
                    edge.pending_gap_valid = true;
                    edge.pending_gap_start = victim.packet.sequence;
                }
                edge.pending_gap_count++;
                {
                    std::lock_guard<std::mutex> payload_lock(payload_mutex_);
                    auto pit = payloads_.find(victim.token);
                    if (pit != payloads_.end()) payloads_.erase(pit);
                    recently_released_.push_back(victim.token);
                    released_lookup_.insert(victim.token);
                    if (recently_released_.size() > 1024) {
                        released_lookup_.erase(recently_released_.front());
                        recently_released_.pop_front();
                    }
                }
                victim.token = 0;
            }
            break;
        }
        if (edge.config.policy == EF_STREAM_POLICY_PRESERVE_ALL_REJECT_NEW) {
            if (edge.sequence_valid && push->sequence == edge.last_sequence + 1) {
                edge.last_sequence = push->sequence;
                if (!edge.pending_gap_valid) {
                    edge.pending_gap_valid = true;
                    edge.pending_gap_start = push->sequence;
                }
                edge.pending_gap_count++;
            } else if (!edge.sequence_valid) {
                edge.sequence_valid = true;
                edge.last_sequence = push->sequence;
            } else {
                edge.last_sequence = push->sequence;
            }
            edge.rejected_packets++;
            return fail(error, EF_QUOTA, EF_STREAM_ERR_QUEUE_FULL, "queue",
                        "preserve-all edge is full; new packet rejected");
        }
        /* BLOCK_IF_ALLOWED: bounded wait; producer capability checked at create. */
        edge_lock.unlock();
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        edge_lock.lock();
    }

    /* Accepted: compute gaps from missing sequence + pending drops/rejections. */
    uint64_t pending_start = edge.pending_gap_start;
    uint64_t pending_count = edge.pending_gap_count;
    bool pending_valid = edge.pending_gap_valid;
    if (edge.sequence_valid && push->sequence > edge.last_sequence + 1) {
        const uint64_t missing = push->sequence - edge.last_sequence - 1;
        if (!pending_valid) {
            pending_valid = true;
            pending_start = edge.last_sequence + 1;
        }
        pending_count += missing;
    }
    ef_stream_packet_t packet{};
    packet.struct_size = sizeof packet;
    packet.struct_version = EF_STREAM_PACKET_VERSION;
    copy_token(packet.stream_id, sizeof packet.stream_id, config_.stream_id);
    copy_token(packet.source_id, sizeof packet.source_id, config_.source_id);
    copy_token(packet.edge_id, sizeof packet.edge_id, edge.config.edge_id);
    copy_token(packet.clock_id, sizeof packet.clock_id, push->clock_id);
    packet.generation = push->generation;
    packet.sequence = push->sequence;
    packet.source_timestamp_ns = push->source_timestamp_ns;
    packet.timestamp_mapping_valid = mapping_valid ? 1u : 0u;
    packet.clock_mapping_method = mapping_valid ? push->clock_mapping_method
                                                : EF_STREAM_CLOCK_MAPPING_NONE;
    packet.clock_mapping_offset_ns = mapping_valid ? push->clock_mapping_offset_ns : 0;
    packet.clock_mapping_uncertainty_ns = mapping_valid ? push->clock_mapping_uncertainty_ns : 0;
    packet.clock_mapping_age_ns = mapping_valid ? push->clock_mapping_age_ns : 0;
    packet.mapped_monotonic_ns = mapping_valid ? mapped : 0;
    packet.payload_kind = 1;
    packet.payload_dtype = push->payload_dtype;
    packet.payload_rank = push->payload_rank;
    packet.payload_layout = push->payload_layout;
    for (uint32_t i = 0; i < push->payload_rank; ++i) {
        packet.payload_dims[i] = push->payload_dims[i];
    }
    packet.payload_bytes = push->payload_bytes;
    copy_token(packet.contract_digest, sizeof packet.contract_digest, push->contract_digest);
    packet.flags = push->packet_flags;
    if (!mapping_valid) packet.flags |= EF_STREAM_PACKET_FLAG_TIMESTAMP_UNAVAILABLE;
    if (pending_valid && pending_count > 0) {
        packet.flags |= EF_STREAM_PACKET_FLAG_GAP;
        packet.gap_start_sequence = pending_start;
        packet.gap_count = pending_count > EF_STREAM_GAP_COUNT_MAX
                               ? EF_STREAM_GAP_COUNT_MAX
                               : static_cast<uint32_t>(pending_count);
        edge.gap_packets++;
        edge.gap_sequences += pending_count;
    }
    packet.deadline_valid = push->deadline_valid;
    packet.deadline_monotonic_ns = push->deadline_valid ? push->deadline_monotonic_ns : 0;
    packet.enqueue_monotonic_ns = push->now_monotonic_ns;
    uint64_t token = 0;
    {
        std::lock_guard<std::mutex> payload_lock(payload_mutex_);
        token = insert_payload_locked(edge_index, data);
    }
    if (token == 0) {
        return fail(error, EF_OUT_OF_MEMORY, EF_STREAM_ERR_PACKET_OVERSIZE, "payload",
                    "payload token allocation failed");
    }
    packet.payload_token = token;
    Slot& slot = edge.ring[edge.tail];
    slot.packet = packet;
    slot.token = token;
    slot.bytes = cost;
    edge.tail = (edge.tail + 1) % edge.config.capacity_items;
    edge.count++;
    edge.bytes += cost;
    edge.high_water_items = std::max(edge.high_water_items, edge.count);
    edge.high_water_bytes = std::max(edge.high_water_bytes, edge.bytes);
    edge.accepted_packets++;
    edge.last_sequence = push->sequence;
    edge.sequence_valid = true;
    edge.pending_gap_valid = false;
    edge.pending_gap_count = 0;
    edge.pending_gap_start = 0;
    if ((push->packet_flags & EF_STREAM_PACKET_FLAG_EOS) != 0) {
        edge.eos_seen = true;
        std::lock_guard<std::mutex> src_lock(source_mutex_);
        state_ = EF_STREAM_STATE_EOS;
        last_event_ = EF_STREAM_EVENT_EOS;
    }
    *out_packet = packet;
    edge.cv.notify_all();
    return EF_OK;
}

ef_status_t StreamManager::pop(const std::string& edge_id, uint64_t now_ns,
                               ef_stream_packet_t* out_packet, ef_stream_error_t* error) {
    clear_error(error);
    if (out_packet == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT, "packet",
                    "packet output is null");
    }
    auto it = edge_index_.find(edge_id);
    if (it == edge_index_.end()) {
        return fail(error, EF_NOT_FOUND, EF_STREAM_ERR_UNKNOWN_EDGE, "edge_id",
                    "edge is not configured");
    }
    Edge& edge = *edges_[it->second];
    std::lock_guard<std::mutex> lock(edge.mutex);
    if (edge.count == 0) {
        return fail(error, EF_NOT_FOUND, EF_STREAM_ERR_INVALID_STATE, "edge_id",
                    "edge queue is empty");
    }
    const Slot& slot = edge.ring[edge.head];
    ef_stream_packet_t packet = slot.packet;
    edge.head = (edge.head + 1) % edge.config.capacity_items;
    edge.count--;
    edge.bytes -= slot.bytes;
    edge.popped_packets++;
    if (packet.deadline_valid != 0 && now_ns >= packet.deadline_monotonic_ns) {
        packet.flags |= EF_STREAM_PACKET_FLAG_DEADLINE_EXPIRED;
    }
    *out_packet = packet;
    edge.cv.notify_all();
    return EF_OK;
}

ef_status_t StreamManager::payload_view(uint64_t token, const void** out_data,
                                        uint64_t* out_size, ef_stream_error_t* error) const {
    clear_error(error);
    if (out_data == nullptr || out_size == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT, "view",
                    "payload view outputs are null");
    }
    *out_data = nullptr;
    *out_size = 0;
    std::lock_guard<std::mutex> lock(payload_mutex_);
    auto it = payloads_.find(token);
    if (it == payloads_.end()) {
        const bool double_release = released_lookup_.count(token) != 0;
        return fail(error, EF_NOT_FOUND,
                    double_release ? EF_STREAM_ERR_DOUBLE_RELEASE : EF_STREAM_ERR_UNKNOWN_TOKEN,
                    "payload_token", "payload token is not active");
    }
    *out_data = it->second.bytes->empty() ? nullptr : it->second.bytes->data();
    *out_size = it->second.bytes->size();
    return EF_OK;
}

ef_status_t StreamManager::release_packet(uint64_t token, ef_stream_error_t* error) {
    clear_error(error);
    if (token == 0) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_UNKNOWN_TOKEN, "payload_token",
                    "payload token must be nonzero");
    }
    std::lock_guard<std::mutex> lock(payload_mutex_);
    auto it = payloads_.find(token);
    if (it == payloads_.end()) {
        if (released_lookup_.count(token)) {
            return fail(error, EF_NOT_FOUND, EF_STREAM_ERR_DOUBLE_RELEASE, "payload_token",
                        "payload token was already released (double release)");
        }
        return fail(error, EF_NOT_FOUND, EF_STREAM_ERR_UNKNOWN_TOKEN, "payload_token",
                    "payload token is unknown");
    }
    payloads_.erase(it);
    recently_released_.push_back(token);
    released_lookup_.insert(token);
    if (recently_released_.size() > 1024) {
        released_lookup_.erase(recently_released_.front());
        recently_released_.pop_front();
    }
    return EF_OK;
}

ef_status_t StreamManager::edge_stats(const std::string& edge_id, ef_stream_stats_t* out,
                                      ef_stream_error_t* error) const {
    clear_error(error);
    if (out == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT, "stats",
                    "stats output is null");
    }
    auto it = edge_index_.find(edge_id);
    if (it == edge_index_.end()) {
        return fail(error, EF_NOT_FOUND, EF_STREAM_ERR_UNKNOWN_EDGE, "edge_id",
                    "edge is not configured");
    }
    const uint32_t edge_index = it->second;
    Edge& edge = *edges_[edge_index];
    std::lock_guard<std::mutex> edge_lock(edge.mutex);
    std::lock_guard<std::mutex> payload_lock(payload_mutex_);
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_STREAM_STATS_VERSION;
    copy_token(out->edge_id, sizeof out->edge_id, edge.config.edge_id);
    out->capacity_items = edge.config.capacity_items;
    out->capacity_bytes = edge.config.capacity_bytes;
    out->policy = edge.config.policy;
    out->topology = edge.config.topology;
    out->items = edge.count;
    out->bytes = edge.bytes;
    out->high_water_items = edge.high_water_items;
    out->high_water_bytes = edge.high_water_bytes;
    out->accepted_packets = edge.accepted_packets;
    out->dropped_packets = edge.dropped_packets;
    out->dropped_bytes = edge.dropped_bytes;
    out->rejected_packets = edge.rejected_packets;
    out->stale_generation_rejected = edge.stale_generation_rejected;
    out->sequence_rejected = edge.sequence_rejected;
    out->deadline_rejected = edge.deadline_rejected;
    out->gap_packets = edge.gap_packets;
    out->gap_sequences = edge.gap_sequences;
    out->popped_packets = edge.popped_packets;
    out->released_payloads = edge.released_payloads;
    out->double_release_attempts = edge.double_release_attempts;
    uint64_t active = 0;
    for (const auto& kv : payloads_) {
        if (kv.second.edge_index == edge_index) active++;
    }
    out->active_payload_tokens = active;
    out->eos_seen = edge.eos_seen ? 1u : 0u;
    out->high_water_slots_valid = 1;
    return EF_OK;
}

ef_status_t StreamManager::drain_edge(const std::string& edge_id, uint32_t* out_dropped,
                                      ef_stream_error_t* error) {
    clear_error(error);
    if (out_dropped == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT, "dropped",
                    "drop count output is null");
    }
    auto it = edge_index_.find(edge_id);
    if (it == edge_index_.end()) {
        return fail(error, EF_NOT_FOUND, EF_STREAM_ERR_UNKNOWN_EDGE, "edge_id",
                    "edge is not configured");
    }
    Edge& edge = *edges_[it->second];
    std::lock_guard<std::mutex> edge_lock(edge.mutex);
    std::lock_guard<std::mutex> payload_lock(payload_mutex_);
    uint32_t dropped = 0;
    while (edge.count > 0) {
        const Slot& slot = edge.ring[edge.head];
        payloads_.erase(slot.token);
        recently_released_.push_back(slot.token);
        released_lookup_.insert(slot.token);
        if (recently_released_.size() > 1024) {
            released_lookup_.erase(recently_released_.front());
            recently_released_.pop_front();
        }
        edge.head = (edge.head + 1) % edge.config.capacity_items;
        edge.count--;
        edge.bytes -= slot.bytes;
        edge.dropped_packets++;
        edge.dropped_bytes += slot.bytes;
        edge.released_payloads++;
        dropped++;
    }
    edge.head = 0;
    edge.tail = 0;
    edge.pending_gap_valid = false;
    edge.pending_gap_count = 0;
    *out_dropped = dropped;
    edge.cv.notify_all();
    return EF_OK;
}

namespace {

std::string packet_text(const ef_stream_packet_t& p) {
    std::ostringstream o;
    o << "edgeflow.stream.packet.v1\n";
    o << "stream=" << p.stream_id << "\nsource=" << p.source_id << "\nedge=" << p.edge_id
      << "\nclock=" << p.clock_id << "\ngeneration=" << p.generation << "\nsequence=" << p.sequence
      << "\nsource_ts=" << p.source_timestamp_ns << "\nmapping_valid=" << p.timestamp_mapping_valid
      << "\nmapping_method=" << p.clock_mapping_method
      << "\nmapping_offset=" << p.clock_mapping_offset_ns
      << "\nmapping_uncertainty=" << p.clock_mapping_uncertainty_ns
      << "\nmapping_age=" << p.clock_mapping_age_ns << "\nmapped=" << p.mapped_monotonic_ns
      << "\npayload_kind=" << p.payload_kind << "\ndtype=" << p.payload_dtype
      << "\nrank=" << p.payload_rank << "\nlayout=" << p.payload_layout << "\ndims=";
    for (uint32_t i = 0; i < p.payload_rank; ++i) {
        if (i) o << ",";
        o << p.payload_dims[i];
    }
    o << "\npayload_bytes=" << p.payload_bytes << "\npayload_token=" << p.payload_token
      << "\ncontract_digest=" << p.contract_digest << "\nflags=" << p.flags
      << "\ngap_start=" << p.gap_start_sequence << "\ngap_count=" << p.gap_count
      << "\ndeadline_valid=" << p.deadline_valid << "\ndeadline=" << p.deadline_monotonic_ns
      << "\nenqueue_ns=" << p.enqueue_monotonic_ns << "\n";
    return o.str();
}

}  // namespace

ef_status_t serialize_packet(const ef_stream_packet_t* packet, char* out_text,
                             size_t capacity, size_t* out_length, ef_stream_error_t* error) {
    clear_error(error);
    if (packet == nullptr || out_text == nullptr || out_length == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT, "packet",
                    "packet serialization arguments invalid");
    }
    if (packet->struct_size != sizeof(*packet) ||
        packet->struct_version != EF_STREAM_PACKET_VERSION ||
        !valid_token(packet->stream_id, EF_STREAM_ID_MAX) ||
        !valid_token(packet->source_id, EF_STREAM_ID_MAX) ||
        !valid_token(packet->edge_id, EF_STREAM_EDGE_ID_MAX) ||
        !valid_token(packet->clock_id, EF_STREAM_ID_MAX) ||
        packet->payload_kind != 1 || packet->payload_rank == 0 ||
        packet->payload_rank > EF_STREAM_MAX_DIMENSIONS ||
        (packet->flags & ~EF_STREAM_PACKET_FLAG_ALLOW_MASK) != 0 ||
        (packet->contract_digest[0] != '\0' && !valid_digest(packet->contract_digest))) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_MALFORMED_PACKET, "packet",
                    "packet metadata is invalid for serialization");
    }
    const std::string text = packet_text(*packet);
    *out_length = text.size();
    if (capacity < text.size() + 1) {
        return fail(error, EF_QUOTA, EF_STREAM_ERR_PACKET_OVERSIZE, "capacity",
                    "packet serialization buffer too small");
    }
    std::memcpy(out_text, text.data(), text.size());
    out_text[text.size()] = '\0';
    return EF_OK;
}

ef_status_t deserialize_packet(const char* text, size_t length, ef_stream_packet_t* out_packet,
                               ef_stream_error_t* error) {
    clear_error(error);
    if (out_packet == nullptr || text == nullptr || length == 0 || length > 16384) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT, "text",
                    "packet text missing or oversize");
    }
    std::memset(out_packet, 0, sizeof *out_packet);
    out_packet->struct_size = sizeof *out_packet;
    out_packet->struct_version = EF_STREAM_PACKET_VERSION;
    std::string body(text, length);
    size_t pos = body.find('\n');
    if (pos == std::string::npos || body.substr(0, pos) != "edgeflow.stream.packet.v1") {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_MALFORMED_PACKET, "header",
                    "missing or unsupported packet header");
    }
    std::map<std::string, std::string> fields;
    while (pos < body.size()) {
        size_t next = body.find('\n', pos + 1);
        if (next == std::string::npos) next = body.size();
        const std::string line = body.substr(pos + 1, next - pos - 1);
        pos = next;
        if (line.empty()) continue;
        if (line.rfind("opt.", 0) == 0) continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_MALFORMED_PACKET, "line",
                        "malformed packet line");
        }
        const std::string key = line.substr(0, eq);
        if (fields.count(key)) {
            return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_MALFORMED_PACKET, key.c_str(),
                        "duplicate packet field");
        }
        fields[key] = line.substr(eq + 1);
    }
    static const char* required[] = {
        "stream", "source", "edge", "clock", "generation", "sequence", "source_ts",
        "mapping_valid", "mapping_method", "mapping_offset", "mapping_uncertainty", "mapping_age",
        "mapped", "payload_kind", "dtype", "rank", "layout", "dims", "payload_bytes",
        "payload_token", "contract_digest", "flags", "gap_start", "gap_count", "deadline_valid",
        "deadline", "enqueue_ns"};
    for (const char* key : required) {
        if (!fields.count(key)) {
            return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_MALFORMED_PACKET, key,
                        "required packet field missing");
        }
    }
    for (const auto& kv : fields) {
        bool known = false;
        for (const char* key : required) if (kv.first == key) { known = true; break; }
        if (!known) {
            return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_MALFORMED_PACKET, kv.first.c_str(),
                        "unrecognized critical packet field");
        }
    }
    copy_token(out_packet->stream_id, sizeof out_packet->stream_id, fields["stream"].c_str());
    copy_token(out_packet->source_id, sizeof out_packet->source_id, fields["source"].c_str());
    copy_token(out_packet->edge_id, sizeof out_packet->edge_id, fields["edge"].c_str());
    copy_token(out_packet->clock_id, sizeof out_packet->clock_id, fields["clock"].c_str());
    copy_token(out_packet->contract_digest, sizeof out_packet->contract_digest,
               fields["contract_digest"].c_str());
    uint64_t u = 0;
    auto parse_field = [&](const char* key, uint64_t* target) -> bool {
        uint64_t v = 0;
        if (!parse_u64(fields[key], &v)) return false;
        *target = v;
        return true;
    };
    uint64_t mapping_valid = 0, method = 0, offset = 0, uncertainty = 0, age = 0, mapped = 0;
    uint64_t kind = 0, dtype = 0, rank = 0, layout = 0, pbytes = 0, token = 0, flags = 0;
    uint64_t gap_start = 0, gap_count = 0, dl_valid = 0, deadline = 0, enqueue = 0;
    if (!parse_field("generation", &u) || !parse_field("sequence", &out_packet->sequence)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_MALFORMED_PACKET, "numbers",
                    "packet integer field invalid");
    }
    out_packet->generation = u;
    if (!parse_field("source_ts", &out_packet->source_timestamp_ns) ||
        !parse_field("mapping_valid", &mapping_valid) ||
        !parse_field("mapping_method", &method) || !parse_field("mapping_offset", &offset) ||
        !parse_field("mapping_uncertainty", &uncertainty) ||
        !parse_field("mapping_age", &age) || !parse_field("mapped", &mapped) ||
        !parse_field("payload_kind", &kind) || !parse_field("dtype", &dtype) ||
        !parse_field("rank", &rank) || !parse_field("layout", &layout) ||
        !parse_field("payload_bytes", &pbytes) || !parse_field("payload_token", &token) ||
        !parse_field("flags", &flags) || !parse_field("gap_start", &gap_start) ||
        !parse_field("gap_count", &gap_count) || !parse_field("deadline_valid", &dl_valid) ||
        !parse_field("deadline", &deadline) || !parse_field("enqueue_ns", &enqueue)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_MALFORMED_PACKET, "numbers",
                    "packet integer field invalid");
    }
    out_packet->timestamp_mapping_valid = static_cast<uint32_t>(mapping_valid);
    out_packet->clock_mapping_method = static_cast<uint32_t>(method);
    out_packet->clock_mapping_offset_ns = offset;
    out_packet->clock_mapping_uncertainty_ns = uncertainty;
    out_packet->clock_mapping_age_ns = age;
    out_packet->mapped_monotonic_ns = mapped;
    out_packet->payload_kind = static_cast<uint32_t>(kind);
    out_packet->payload_dtype = static_cast<uint32_t>(dtype);
    out_packet->payload_rank = static_cast<uint32_t>(rank);
    out_packet->payload_layout = static_cast<uint32_t>(layout);
    out_packet->payload_bytes = pbytes;
    out_packet->payload_token = token;
    out_packet->flags = static_cast<uint32_t>(flags);
    out_packet->gap_start_sequence = gap_start;
    out_packet->gap_count = static_cast<uint32_t>(gap_count);
    out_packet->deadline_valid = static_cast<uint32_t>(dl_valid);
    out_packet->deadline_monotonic_ns = deadline;
    out_packet->enqueue_monotonic_ns = enqueue;
    const auto dims = fields["dims"];
    if (rank == 0 || rank > EF_STREAM_MAX_DIMENSIONS) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_MALFORMED_PACKET, "rank",
                    "packet rank invalid");
    }
    std::vector<std::string> parts;
    { std::string cur; for (char c : dims) { if (c == ',') { parts.push_back(cur); cur.clear(); } else cur.push_back(c); } parts.push_back(cur); }
    if (parts.size() != rank) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_MALFORMED_PACKET, "dims",
                    "packet dims count does not match rank");
    }
    for (uint32_t i = 0; i < rank; ++i) {
        if (!parse_u64(parts[i], &out_packet->payload_dims[i])) {
            return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_MALFORMED_PACKET, "dims",
                        "packet dimension invalid");
        }
    }
    if (!valid_token(out_packet->stream_id, EF_STREAM_ID_MAX) ||
        !valid_token(out_packet->source_id, EF_STREAM_ID_MAX) ||
        !valid_token(out_packet->edge_id, EF_STREAM_EDGE_ID_MAX) ||
        !valid_token(out_packet->clock_id, EF_STREAM_ID_MAX) ||
        out_packet->generation == 0 || out_packet->payload_kind != 1 ||
        !dtype_supported(out_packet->payload_dtype) ||
        (out_packet->flags & ~EF_STREAM_PACKET_FLAG_ALLOW_MASK) != 0 ||
        out_packet->timestamp_mapping_valid > 1 || out_packet->deadline_valid > 1 ||
        (out_packet->contract_digest[0] != '\0' && !valid_digest(out_packet->contract_digest))) {
        return fail(error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_MALFORMED_PACKET, "packet",
                    "deserialized packet metadata is invalid");
    }
    return EF_OK;
}

}  // namespace edgeflow::stream
