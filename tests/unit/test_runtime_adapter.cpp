// M3-A01/A04 unit tests — internal RuntimeAdapter lifecycle contract, fake
// adapter error/ownership/close rules, RuntimeAdapterExecution bridge and
// process-wide provider registration (ADR-0020).
#include "adapter/runtime_adapter.h"
#include "adapter/runtime_adapter_bridge.h"
#include "adapter/runtime_provider.h"
#include "buffer/buffer.h"
#include "error/status_error.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using edgeflow::Buffer;
using edgeflow::RuntimeAdapterExecution;
using edgeflow::adapter::AdapterIdentity;
using edgeflow::adapter::AdapterState;
using edgeflow::adapter::PinnedModelArtifact;
using edgeflow::adapter::RuntimeAdapter;

#define CHECK(condition)                                                                     \
    do {                                                                                     \
        if (!(condition)) {                                                                  \
            std::fprintf(stderr, "CHECK FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                                        \
        }                                                                                    \
    } while (0)

namespace {

struct FakeStats {
    int probe_calls = 0;
    int validate_calls = 0;
    int load_calls = 0;
    int warm_calls = 0;
    int execute_calls = 0;
    int close_calls = 0;
    int open_resources = 0;
    ef_status_t probe_fail = EF_OK;
    ef_status_t validate_fail = EF_OK;
    ef_status_t load_fail = EF_OK;
    ef_status_t warm_fail = EF_OK;
    ef_status_t execute_fail = EF_OK;
    bool fail_next_load = false;
    bool fail_next_warm = false;
    bool fail_next_execute = false;
};

PinnedModelArtifact make_pinned() {
    PinnedModelArtifact artifact;
    artifact.model_id = "tinycnn";
    artifact.version = 1;
    artifact.variant = "fp32";
    artifact.manifest_digest = std::string(64, 'a');
    artifact.artifact_path = "/tmp/pinned.pte";
    artifact.artifact_sha256 = std::string(64, 'b');
    artifact.artifact_size = 4;
    artifact.format = "pte";
    return artifact;
}

class FakeRuntimeAdapter final : public RuntimeAdapter {
public:
    FakeRuntimeAdapter(std::shared_ptr<FakeStats> stats, std::vector<std::byte> output)
        : stats_(std::move(stats)), output_(std::move(output)) {
        input_spec_.dtype = EF_DTYPE_FLOAT32;
        input_spec_.rank = 1;
        input_spec_.shape[0] = 4;
        input_spec_.element_count = 4;
        input_spec_.byte_count = 16;
        output_spec_.dtype = EF_DTYPE_FLOAT32;
        output_spec_.rank = 1;
        output_spec_.shape[0] = 2;
        output_spec_.element_count = 2;
        output_spec_.byte_count = 8;
    }

    AdapterIdentity identity() const override {
        return AdapterIdentity{"fake-rt", "2.1.0", "2.1.0+abc"};
    }

    ef_status_t probe(ef_runtime_capabilities_t* out, std::string* error) override {
        ++stats_->probe_calls;
        if (state_ == AdapterState::Closed) {
            if (error) *error = "closed";
            return EF_INVALID_STATE;
        }
        if (stats_->probe_fail != EF_OK) {
            if (error) *error = "probe failed";
            return stats_->probe_fail;
        }
        if (!out) {
            if (error) *error = "null";
            return EF_INVALID_ARGUMENT;
        }
        std::memset(out, 0, sizeof *out);
        out->struct_size = sizeof *out;
        out->struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
        std::strcpy(out->runtime_id, "fake-rt");
        std::strcpy(out->runtime_version, "2.1.0");
        std::strcpy(out->build_id, "2.1.0+abc");
        std::strcpy(out->report_version, "2.1.0+abc");
        out->runtime_abi_version = 1;
        std::strcpy(out->source, "fake adapter unit test");
        out->confidence = 50;
        return EF_OK;
    }

    ef_status_t validate(const PinnedModelArtifact& artifact, std::string* error) override {
        ++stats_->validate_calls;
        if (state_ == AdapterState::Closed || state_ == AdapterState::Loaded) {
            if (error) *error = "invalid state for validate";
            return EF_INVALID_STATE;
        }
        if (stats_->validate_fail != EF_OK) {
            if (error) *error = "validate failed";
            return stats_->validate_fail;
        }
        if (artifact.model_id.empty() || artifact.manifest_digest.empty()) {
            if (error) *error = "incomplete artifact";
            return EF_INVALID_ARGUMENT;
        }
        validated_ = artifact;
        state_ = AdapterState::Validated;
        return EF_OK;
    }

    ef_status_t load(const PinnedModelArtifact& artifact, std::string* error) override {
        ++stats_->load_calls;
        if (state_ != AdapterState::Validated) {
            if (error) *error = "validate first";
            return EF_INVALID_STATE;
        }
        if (!same(artifact, validated_)) {
            if (error) *error = "pinned artifact mismatch";
            return EF_INVALID_STATE;
        }
        if (stats_->fail_next_load || stats_->load_fail != EF_OK) {
            stats_->fail_next_load = false;
            if (error) *error = "load failed";
            return stats_->load_fail != EF_OK ? stats_->load_fail : EF_RUNTIME_ERROR;
        }
        ++stats_->open_resources;
        state_ = AdapterState::Loaded;
        return EF_OK;
    }

    const edgeflow::TensorSpec& input_spec() const override { return input_spec_; }
    const edgeflow::TensorSpec& output_spec() const override { return output_spec_; }

    ef_status_t warm(std::string* error) override {
        ++stats_->warm_calls;
        if (state_ != AdapterState::Loaded) {
            if (error) *error = "not loaded";
            return EF_INVALID_STATE;
        }
        if (stats_->fail_next_warm || stats_->warm_fail != EF_OK) {
            stats_->fail_next_warm = false;
            if (error) *error = "warm failed";
            return stats_->warm_fail != EF_OK ? stats_->warm_fail : EF_RUNTIME_ERROR;
        }
        return EF_OK;
    }

    ef_status_t execute(
        const Buffer&,
        std::shared_ptr<Buffer>* out_output,
        std::string* error) override {
        ++stats_->execute_calls;
        if (out_output) out_output->reset();
        if (state_ != AdapterState::Loaded) {
            if (error) *error = "not loaded";
            return EF_INVALID_STATE;
        }
        if (!out_output) {
            if (error) *error = "null output";
            return EF_INVALID_ARGUMENT;
        }
        if (stats_->fail_next_execute || stats_->execute_fail != EF_OK) {
            stats_->fail_next_execute = false;
            if (error) *error = "execute failed";
            return stats_->execute_fail != EF_OK ? stats_->execute_fail : EF_RUNTIME_ERROR;
        }
        *out_output = Buffer::copy_from(output_.data(), output_.size());
        return EF_OK;
    }

    ef_status_t close(std::string* error) override {
        ++stats_->close_calls;
        if (state_ == AdapterState::Closed) {
            if (error) error->clear();
            return EF_OK;
        }
        if (stats_->open_resources > 0) --stats_->open_resources;
        state_ = AdapterState::Closed;
        if (error) error->clear();
        return EF_OK;
    }

    AdapterState state() const override { return state_; }

private:
    static bool same(const PinnedModelArtifact& left, const PinnedModelArtifact& right) {
        return left.model_id == right.model_id && left.version == right.version &&
               left.variant == right.variant &&
               left.manifest_digest == right.manifest_digest &&
               left.artifact_path == right.artifact_path &&
               left.artifact_sha256 == right.artifact_sha256 &&
               left.artifact_size == right.artifact_size && left.format == right.format;
    }

    std::shared_ptr<FakeStats> stats_;
    std::vector<std::byte> output_;
    edgeflow::TensorSpec input_spec_;
    edgeflow::TensorSpec output_spec_;
    PinnedModelArtifact validated_;
    AdapterState state_ = AdapterState::Created;
};

std::shared_ptr<FakeStats> g_provider_stats;
std::vector<std::byte> g_provider_output;

std::unique_ptr<RuntimeAdapter> make_fake_provider_adapter() {
    return std::make_unique<FakeRuntimeAdapter>(g_provider_stats, g_provider_output);
}

void fake_provider_probe(ef_runtime_capabilities_t* out) {
    if (!out) return;
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
    std::strcpy(out->runtime_id, "fake-rt");
    std::strcpy(out->runtime_version, "2.1.0");
    std::strcpy(out->build_id, "2.1.0+abc");
    std::strcpy(out->report_version, "2.1.0+abc");
    out->runtime_abi_version = 1;
    std::strcpy(out->source, "fake provider probe");
    out->confidence = 50;
}

int test_lifecycle_contract() {
    auto stats = std::make_shared<FakeStats>();
    const std::vector<std::byte> payload{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4},
                                         std::byte{5}, std::byte{6}, std::byte{7}, std::byte{8}};
    auto adapter = std::make_unique<FakeRuntimeAdapter>(stats, payload);
    const PinnedModelArtifact pinned = make_pinned();

    CHECK(adapter->state() == AdapterState::Created);
    CHECK(adapter->identity().runtime_id == "fake-rt");

    // Operations out of order fail with INVALID_STATE, not a crash.
    std::shared_ptr<Buffer> out;
    std::string error;
    CHECK(adapter->execute(*Buffer::copy_from(payload.data(), 4), &out, &error) ==
          EF_INVALID_STATE);
    CHECK(adapter->warm(&error) == EF_INVALID_STATE);
    CHECK(adapter->load(pinned, &error) == EF_INVALID_STATE);

    ef_runtime_capabilities_t caps;
    CHECK(adapter->probe(&caps, &error) == EF_OK);
    CHECK(std::strcmp(caps.runtime_id, "fake-rt") == 0);
    CHECK(adapter->validate(PinnedModelArtifact{}, &error) == EF_INVALID_ARGUMENT);

    CHECK(adapter->validate(pinned, &error) == EF_OK);
    CHECK(adapter->state() == AdapterState::Validated);

    PinnedModelArtifact changed = pinned;
    changed.manifest_digest = std::string(64, 'c');
    CHECK(adapter->load(changed, &error) == EF_INVALID_STATE);
    CHECK(adapter->state() == AdapterState::Validated);

    CHECK(adapter->load(pinned, &error) == EF_OK);
    CHECK(adapter->state() == AdapterState::Loaded);
    CHECK(adapter->validate(pinned, &error) == EF_INVALID_STATE);
    CHECK(adapter->warm(&error) == EF_OK);

    auto input = Buffer::copy_from(payload.data(), 4);
    CHECK(adapter->execute(*input, &out, &error) == EF_OK);
    CHECK(out && out->size() == payload.size());
    auto first = out;
    CHECK(adapter->execute(*input, &out, &error) == EF_OK);
    CHECK(out && out != first);
    CHECK(std::memcmp(first->data(), payload.data(), payload.size()) == 0);
    CHECK(std::memcmp(out->data(), payload.data(), payload.size()) == 0);

    CHECK(adapter->close(&error) == EF_OK);
    CHECK(adapter->state() == AdapterState::Closed);
    CHECK(stats->close_calls == 1);
    CHECK(stats->open_resources == 0);
    CHECK(adapter->close(&error) == EF_OK);
    CHECK(stats->close_calls == 2);
    CHECK(stats->open_resources == 0);
    CHECK(adapter->execute(*input, &out, &error) == EF_INVALID_STATE);
    CHECK(out == nullptr);
    CHECK(adapter->probe(&caps, &error) == EF_INVALID_STATE);
    CHECK(adapter->validate(pinned, &error) == EF_INVALID_STATE);
    // Output ownership survives both later calls and adapter close.
    CHECK(std::memcmp(first->data(), payload.data(), payload.size()) == 0);
    return 0;
}

int test_failure_injection_cleanup() {
    auto stats = std::make_shared<FakeStats>();
    const std::vector<std::byte> payload(8, std::byte{9});
    auto adapter = std::make_unique<FakeRuntimeAdapter>(stats, payload);
    const PinnedModelArtifact pinned = make_pinned();
    std::string error;
    ef_runtime_capabilities_t caps;

    stats->probe_fail = EF_NOT_SUPPORTED;
    CHECK(adapter->probe(&caps, &error) == EF_NOT_SUPPORTED);
    CHECK(error == "probe failed");
    stats->probe_fail = EF_OK;

    stats->validate_fail = EF_INTEGRITY;
    CHECK(adapter->validate(pinned, &error) == EF_INTEGRITY);
    CHECK(error == "validate failed");
    CHECK(adapter->state() == AdapterState::Created);
    stats->validate_fail = EF_OK;

    CHECK(adapter->validate(pinned, &error) == EF_OK);
    stats->fail_next_load = true;
    CHECK(adapter->load(pinned, &error) == EF_RUNTIME_ERROR);
    CHECK(error == "load failed");
    CHECK(adapter->state() == AdapterState::Validated);
    CHECK(stats->open_resources == 0);
    CHECK(adapter->load(pinned, &error) == EF_OK);
    CHECK(adapter->state() == AdapterState::Loaded);
    CHECK(stats->open_resources == 1);

    stats->warm_fail = EF_RUNTIME_ERROR;
    CHECK(adapter->warm(&error) == EF_RUNTIME_ERROR);
    CHECK(error == "warm failed");
    stats->warm_fail = EF_OK;

    auto input = Buffer::copy_from(payload.data(), 4);
    auto sentinel = Buffer::copy_from(payload.data(), 4);
    std::shared_ptr<Buffer> out = sentinel;
    stats->execute_fail = EF_INVALID_STATE;
    CHECK(adapter->execute(*input, &out, &error) == EF_INVALID_STATE);
    CHECK(error == "execute failed");
    CHECK(out == nullptr);  // no partial output on failure
    stats->execute_fail = EF_OK;

    CHECK(adapter->close(&error) == EF_OK);
    CHECK(stats->open_resources == 0);
    return 0;
}

int test_bridge_and_output_ownership() {
    auto stats = std::make_shared<FakeStats>();
    const std::vector<std::byte> payload(8, std::byte{7});
    auto adapter = std::make_unique<FakeRuntimeAdapter>(stats, payload);
    adapter->validate(make_pinned(), nullptr);
    adapter->load(make_pinned(), nullptr);
    auto* fake = adapter.get();
    auto bridge = std::make_unique<RuntimeAdapterExecution>(std::move(adapter));

    CHECK(bridge->input_spec().byte_count == 16);
    CHECK(bridge->output_spec().byte_count == 8);
    bridge->warm();
    CHECK(fake->state() == AdapterState::Loaded);

    auto input = Buffer::copy_from(payload.data(), 4);
    auto output = bridge->execute(*input);
    CHECK(output && output->size() == payload.size());
    CHECK(std::memcmp(output->data(), payload.data(), payload.size()) == 0);

    stats->execute_fail = EF_RUNTIME_ERROR;
    bool threw = false;
    try {
        (void)bridge->execute(*input);
    } catch (const edgeflow::error::StatusError& failure) {
        threw = true;
        CHECK(failure.status() == EF_RUNTIME_ERROR);
    }
    CHECK(threw);
    stats->execute_fail = EF_OK;

    bridge.reset();
    CHECK(stats->close_calls == 1);
    CHECK(stats->open_resources == 0);
    CHECK(std::memcmp(output->data(), payload.data(), payload.size()) == 0);
    return 0;
}

int test_provider_registration() {
    edgeflow::adapter::clear_runtime_provider();
    CHECK(edgeflow::adapter::create_registered_runtime_adapter() == nullptr);
    ef_runtime_capabilities_t caps;
    CHECK(!edgeflow::adapter::probe_registered_runtime_capabilities(&caps));

    g_provider_stats = std::make_shared<FakeStats>();
    g_provider_output = {std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}};
    edgeflow::adapter::set_runtime_provider(&make_fake_provider_adapter, &fake_provider_probe);

    auto adapter = edgeflow::adapter::create_registered_runtime_adapter();
    CHECK(adapter != nullptr);
    CHECK(adapter->identity().build_id == "2.1.0+abc");
    std::memset(&caps, 0, sizeof caps);
    CHECK(edgeflow::adapter::probe_registered_runtime_capabilities(&caps));
    CHECK(std::strcmp(caps.runtime_id, "fake-rt") == 0);
    CHECK(std::strcmp(caps.source, "fake provider probe") == 0);

    edgeflow::adapter::clear_runtime_provider();
    CHECK(edgeflow::adapter::create_registered_runtime_adapter() == nullptr);
    CHECK(!edgeflow::adapter::probe_registered_runtime_capabilities(&caps));
    return 0;
}

}  // namespace

int main() {
    if (test_lifecycle_contract() != 0) return 1;
    if (test_failure_injection_cleanup() != 0) return 1;
    if (test_bridge_and_output_ownership() != 0) return 1;
    if (test_provider_registration() != 0) return 1;
    std::printf("M3 adapter seam contract OK\n");
    return 0;
}
