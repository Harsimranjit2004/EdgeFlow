#include "adapter/executorch/executorch_runtime_adapter.h"

#include "adapter/executorch/executorch_adapter.h"
#include "adapter/executorch/executorch_capabilities.h"
#include "error/status_error.h"
#include "model/sha256.h"

#include <cstring>
#include <exception>
#include <filesystem>
#include <system_error>

namespace edgeflow::adapter::executorch {
namespace {

ef_status_t set_error(std::string* error, ef_status_t status, const char* message) {
    if (error != nullptr) *error = message;
    return status;
}

bool same_pinned(const PinnedModelArtifact& left, const PinnedModelArtifact& right) {
    return left.model_id == right.model_id && left.version == right.version &&
           left.variant == right.variant && left.manifest_digest == right.manifest_digest &&
           left.artifact_path == right.artifact_path &&
           left.artifact_sha256 == right.artifact_sha256 &&
           left.artifact_size == right.artifact_size && left.format == right.format;
}

}  // namespace

ExecuTorchRuntimeAdapter::ExecuTorchRuntimeAdapter() {
    const compat::RuntimeCapabilities report = executorch_runtime_capabilities();
    identity_.runtime_id = report.runtime_id;
    identity_.runtime_version = report.runtime_version;
    identity_.build_id = report.report_version;
}

ExecuTorchRuntimeAdapter::~ExecuTorchRuntimeAdapter() {
    execution_.reset();
    state_ = AdapterState::Closed;
}

AdapterIdentity ExecuTorchRuntimeAdapter::identity() const {
    return identity_;
}

ef_status_t ExecuTorchRuntimeAdapter::probe(
    ef_runtime_capabilities_t* out_capabilities,
    std::string* error) {
    if (state_ == AdapterState::Closed) {
        return set_error(error, EF_INVALID_STATE, "adapter is closed");
    }
    if (out_capabilities == nullptr) {
        return set_error(error, EF_INVALID_ARGUMENT, "capability output is null");
    }
    *out_capabilities = executorch_runtime_capability_snapshot();
    return EF_OK;
}

ef_status_t ExecuTorchRuntimeAdapter::validate(
    const PinnedModelArtifact& artifact,
    std::string* error) {
    if (state_ == AdapterState::Loaded) {
        return set_error(error, EF_INVALID_STATE, "adapter is already loaded");
    }
    if (state_ != AdapterState::Created && state_ != AdapterState::Validated) {
        return set_error(error, EF_INVALID_STATE, "adapter is closed");
    }
    if (artifact.model_id.empty() || artifact.version < 1 || artifact.variant.empty() ||
        !edgeflow::model::is_sha256_hex(artifact.manifest_digest.c_str()) ||
        !edgeflow::model::is_sha256_hex(artifact.artifact_sha256.c_str()) ||
        artifact.artifact_path.empty() || artifact.artifact_size == 0 ||
        artifact.format.empty()) {
        return set_error(error, EF_INVALID_ARGUMENT, "pinned artifact identity is incomplete");
    }
    if (artifact.format != "pte") {
        return set_error(error, EF_NOT_SUPPORTED, "ExecuTorch accepts only pte artifacts");
    }
    std::error_code ec;
    const std::filesystem::path path(artifact.artifact_path);
    if (!std::filesystem::exists(path, ec) || !std::filesystem::is_regular_file(path, ec)) {
        return set_error(error, EF_NOT_FOUND, "pinned artifact file is missing");
    }
    const std::uintmax_t size = std::filesystem::file_size(path, ec);
    if (ec || size != artifact.artifact_size) {
        return set_error(error, EF_INTEGRITY, "pinned artifact size does not match its identity");
    }
    validated_ = artifact;
    state_ = AdapterState::Validated;
    if (error != nullptr) error->clear();
    return EF_OK;
}

ef_status_t ExecuTorchRuntimeAdapter::load(
    const PinnedModelArtifact& artifact,
    std::string* error) {
    if (state_ != AdapterState::Validated) {
        return set_error(error, EF_INVALID_STATE,
                         "load requires a validated pinned artifact");
    }
    if (!same_pinned(artifact, validated_)) {
        return set_error(error, EF_INVALID_STATE,
                         "load artifact does not match the validated pinned artifact");
    }
    try {
        execution_ = std::make_unique<::edgeflow::adapter::executorch::ExecuTorchAdapter>(
            validated_.artifact_path);
        input_spec_ = execution_->input_spec();
        output_spec_ = execution_->output_spec();
    } catch (const edgeflow::error::StatusError& failure) {
        execution_.reset();
        state_ = AdapterState::Validated;
        if (error != nullptr) *error = failure.what();
        return failure.status();
    } catch (const std::exception& failure) {
        execution_.reset();
        state_ = AdapterState::Validated;
        if (error != nullptr) *error = "runtime load failed";
        (void)failure;
        return EF_RUNTIME_ERROR;
    } catch (...) {
        execution_.reset();
        state_ = AdapterState::Validated;
        return set_error(error, EF_RUNTIME_ERROR, "runtime load failed");
    }
    state_ = AdapterState::Loaded;
    if (error != nullptr) error->clear();
    return EF_OK;
}

const TensorSpec& ExecuTorchRuntimeAdapter::input_spec() const {
    return input_spec_;
}

const TensorSpec& ExecuTorchRuntimeAdapter::output_spec() const {
    return output_spec_;
}

ef_status_t ExecuTorchRuntimeAdapter::warm(std::string* error) {
    if (state_ != AdapterState::Loaded || !execution_) {
        return set_error(error, EF_INVALID_STATE, "warm requires a loaded adapter");
    }
    try {
        execution_->warm();
    } catch (const edgeflow::error::StatusError& failure) {
        if (error != nullptr) *error = failure.what();
        return failure.status();
    } catch (const std::exception&) {
        return set_error(error, EF_RUNTIME_ERROR, "runtime warm-up failed");
    } catch (...) {
        return set_error(error, EF_RUNTIME_ERROR, "runtime warm-up failed");
    }
    if (error != nullptr) error->clear();
    return EF_OK;
}

ef_status_t ExecuTorchRuntimeAdapter::execute(
    const Buffer& input,
    std::shared_ptr<Buffer>* out_output,
    std::string* error) {
    if (out_output == nullptr) {
        return set_error(error, EF_INVALID_ARGUMENT, "output pointer is null");
    }
    out_output->reset();
    if (state_ != AdapterState::Loaded || !execution_) {
        return set_error(error, EF_INVALID_STATE, "execute requires a loaded adapter");
    }
    try {
        std::shared_ptr<Buffer> output = execution_->execute(input);
        if (!output) {
            return set_error(error, EF_RUNTIME_ERROR, "runtime returned no output");
        }
        *out_output = std::move(output);
    } catch (const edgeflow::error::StatusError& failure) {
        if (error != nullptr) *error = failure.what();
        return failure.status();
    } catch (const std::exception&) {
        return set_error(error, EF_RUNTIME_ERROR, "runtime execution failed");
    } catch (...) {
        return set_error(error, EF_RUNTIME_ERROR, "runtime execution failed");
    }
    if (error != nullptr) error->clear();
    return EF_OK;
}

ef_status_t ExecuTorchRuntimeAdapter::close(std::string* error) {
    if (state_ == AdapterState::Closed) {
        if (error != nullptr) error->clear();
        return EF_OK;
    }
    execution_.reset();
    input_spec_ = TensorSpec{};
    output_spec_ = TensorSpec{};
    state_ = AdapterState::Closed;
    if (error != nullptr) error->clear();
    return EF_OK;
}

AdapterState ExecuTorchRuntimeAdapter::state() const {
    return state_;
}

std::unique_ptr<RuntimeAdapter> create_executorch_runtime_adapter() {
    return std::make_unique<ExecuTorchRuntimeAdapter>();
}

}  // namespace edgeflow::adapter::executorch
