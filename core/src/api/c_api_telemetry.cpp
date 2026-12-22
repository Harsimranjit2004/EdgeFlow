#include <edgeflow/edgeflow.h>

#include "error/error.h"
#include "error/exception_boundary.h"
#include "telemetry/telemetry_internal.h"

#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct ef_telemetry {
    unsigned char reserved;
};

namespace {

using edgeflow::telemetry::TelemetryHub;

class TelemetryStore final {
public:
    ef_telemetry_t* add(std::shared_ptr<TelemetryHub> hub) {
        if (!hub) return nullptr;
        auto token = std::make_unique<ef_telemetry>(ef_telemetry{0});
        ef_telemetry_t* key = token.get();
        std::lock_guard<std::mutex> lock(mutex_);
        hubs_.emplace(key, std::move(hub));
        retired_.push_back(std::move(token));
        return key;
    }
    std::shared_ptr<TelemetryHub> get(const ef_telemetry_t* key) const {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = hubs_.find(const_cast<ef_telemetry_t*>(key));
        return it == hubs_.end() ? nullptr : it->second;
    }
    std::shared_ptr<TelemetryHub> take(ef_telemetry_t* key) {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = hubs_.find(key);
        if (it == hubs_.end()) return nullptr;
        auto hub = std::move(it->second);
        hubs_.erase(it);
        return hub;
    }

private:
    mutable std::mutex mutex_;
    std::unordered_map<ef_telemetry_t*, std::shared_ptr<TelemetryHub>> hubs_;
    std::vector<std::unique_ptr<ef_telemetry>> retired_;
};

TelemetryStore& store() {
    static TelemetryStore instance;
    return instance;
}

ef_status_t set_error(ef_status_t status, const char* message) {
    if (status != EF_OK) edgeflow::error::set(status, message);
    return status;
}

bool valid_header(const void* pointer, size_t minimum_size, uint32_t version,
                  uint32_t expected) {
    if (pointer == nullptr) return false;
    const auto* bytes = static_cast<const unsigned char*>(pointer);
    uint32_t struct_size = 0;
    uint32_t struct_version = 0;
    std::memcpy(&struct_size, bytes, sizeof struct_size);
    std::memcpy(&struct_version, bytes + sizeof struct_size, sizeof struct_version);
    return struct_size >= minimum_size && struct_version == expected;
}

}  // namespace

extern "C" EF_API ef_status_t ef_telemetry_configure(
    const ef_telemetry_config_t* config,
    ef_telemetry_t** out_telemetry) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_telemetry == nullptr) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry output pointer is null");
        }
        *out_telemetry = nullptr;
        if (config == nullptr || !valid_header(config, sizeof(ef_telemetry_config_t),
                                               EF_TELEMETRY_CONFIG_VERSION,
                                               EF_TELEMETRY_CONFIG_VERSION) ||
            config->flags != 0) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry config is null or invalid");
        }
        if (config->enabled > 1 || config->export_enabled > 1) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry enable flags must be 0 or 1");
        }
        if (config->capacity < EF_TELEMETRY_MIN_CAPACITY ||
            config->capacity > EF_TELEMETRY_MAX_CAPACITY) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry capacity is out of bounds");
        }
        if (config->export_batch_max < 1 ||
            config->export_batch_max > EF_TELEMETRY_MAX_EXPORT_BATCH) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry export batch is out of bounds");
        }
        if (config->sampling_divisor < 1 ||
            config->sampling_divisor > EF_TELEMETRY_MAX_SAMPLING_DIVISOR) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry sampling divisor is out of bounds");
        }
        edgeflow::telemetry::HubConfig hub_config;
        hub_config.enabled = config->enabled != 0;
        hub_config.export_enabled = config->export_enabled != 0;
        hub_config.capacity = config->capacity;
        hub_config.export_batch_max = config->export_batch_max;
        hub_config.export_min_interval_ns = config->export_min_interval_ns;
        hub_config.sampling_divisor = config->sampling_divisor;
        auto hub = std::make_shared<TelemetryHub>(hub_config);
        edgeflow::telemetry::set_active_hub(hub);
        ef_telemetry_t* handle = store().add(hub);
        if (handle == nullptr) {
            edgeflow::telemetry::clear_active_hub(hub.get());
            return set_error(EF_INTERNAL_ERROR, "Telemetry handle registration failed");
        }
        *out_telemetry = handle;
        return EF_OK;
    });
}

extern "C" EF_API void ef_telemetry_destroy(ef_telemetry_t* telemetry) {
    (void)edgeflow::error::boundary([&]() -> ef_status_t {
        if (telemetry == nullptr) return EF_OK;
        auto hub = store().take(telemetry);
        if (!hub) return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid telemetry handle");
        edgeflow::telemetry::clear_active_hub(hub.get());
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_telemetry_validate_event(
    const ef_telemetry_event_t* event,
    ef_telemetry_validation_t* out_validation) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_validation == nullptr) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry validation output is null");
        }
        if (!valid_header(out_validation, sizeof(ef_telemetry_validation_t),
                          EF_TELEMETRY_VALIDATION_VERSION,
                          EF_TELEMETRY_VALIDATION_VERSION)) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry validation output is invalid");
        }
        out_validation->status = EF_OK;
        out_validation->code = EF_TELEMETRY_VALIDATION_OK;
        out_validation->field_id = 0;
        out_validation->flags = 0;
        if (event == nullptr) {
            out_validation->status = EF_INVALID_ARGUMENT;
            out_validation->code = EF_TELEMETRY_VALIDATION_INVALID_FIELD;
            out_validation->field_id = 1;
            return set_error(EF_INVALID_ARGUMENT, "Telemetry event is null");
        }
        const auto outcome = edgeflow::telemetry::validate_event(*event);
        out_validation->status = outcome.status;
        out_validation->code = outcome.code;
        out_validation->field_id = outcome.field_id;
        if (outcome.status != EF_OK) {
            return set_error(outcome.status, "Telemetry event rejected by closed schema/privacy rules");
        }
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_telemetry_emit(
    ef_telemetry_t* telemetry,
    const ef_telemetry_event_t* event) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (telemetry == nullptr) {
            return set_error(EF_INVALID_HANDLE, "Telemetry handle is null");
        }
        auto hub = store().get(telemetry);
        if (!hub) return set_error(EF_INVALID_HANDLE, "Invalid or released telemetry handle");
        if (event == nullptr) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry event is null");
        }
        edgeflow::telemetry::ValidateOutcome validation;
        const ef_status_t status = hub->record(*event, &validation);
        if (status != EF_OK) {
            edgeflow::error::set(status,
                                 validation.code == EF_TELEMETRY_VALIDATION_FORBIDDEN_PRIVACY
                                     ? "Telemetry event rejected by privacy allowlist"
                                     : "Telemetry event rejected by closed schema/limits");
        }
        return status;
    });
}

extern "C" EF_API ef_status_t ef_telemetry_snapshot(
    ef_telemetry_t* telemetry,
    const ef_telemetry_query_t* query,
    ef_telemetry_event_t* out_records,
    uint32_t capacity,
    ef_telemetry_snapshot_info_t* out_info) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (telemetry == nullptr) {
            return set_error(EF_INVALID_HANDLE, "Telemetry handle is null");
        }
        auto hub = store().get(telemetry);
        if (!hub) return set_error(EF_INVALID_HANDLE, "Invalid or released telemetry handle");
        if (query == nullptr ||
            !valid_header(query, sizeof(ef_telemetry_query_t), EF_TELEMETRY_QUERY_VERSION,
                          EF_TELEMETRY_QUERY_VERSION) ||
            query->flags != 0) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry query is null or invalid");
        }
        if (out_info == nullptr ||
            !valid_header(out_info, sizeof(ef_telemetry_snapshot_info_t),
                          EF_TELEMETRY_SNAPSHOT_INFO_VERSION,
                          EF_TELEMETRY_SNAPSHOT_INFO_VERSION)) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry snapshot info output is invalid");
        }
        if (capacity > 0 && out_records == nullptr) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry snapshot records array is null");
        }
        return hub->snapshot(*query, out_records, capacity, out_info);
    });
}

extern "C" EF_API ef_status_t ef_telemetry_report(
    ef_telemetry_t* telemetry,
    ef_telemetry_report_t* out_report) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (telemetry == nullptr) {
            return set_error(EF_INVALID_HANDLE, "Telemetry handle is null");
        }
        auto hub = store().get(telemetry);
        if (!hub) return set_error(EF_INVALID_HANDLE, "Invalid or released telemetry handle");
        if (out_report == nullptr ||
            !valid_header(out_report, sizeof(ef_telemetry_report_t),
                          EF_TELEMETRY_REPORT_VERSION, EF_TELEMETRY_REPORT_VERSION)) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry report output is invalid");
        }
        return hub->report(out_report);
    });
}

extern "C" EF_API ef_status_t ef_telemetry_inspect(
    ef_telemetry_t* telemetry,
    ef_telemetry_inspector_t* out_inspector) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (telemetry == nullptr) {
            return set_error(EF_INVALID_HANDLE, "Telemetry handle is null");
        }
        auto hub = store().get(telemetry);
        if (!hub) return set_error(EF_INVALID_HANDLE, "Invalid or released telemetry handle");
        if (out_inspector == nullptr ||
            !valid_header(out_inspector, sizeof(ef_telemetry_inspector_t),
                          EF_TELEMETRY_INSPECTOR_VERSION, EF_TELEMETRY_INSPECTOR_VERSION)) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry inspector output is invalid");
        }
        return hub->inspect(out_inspector);
    });
}

extern "C" EF_API ef_status_t ef_telemetry_inspect_run(
    ef_telemetry_t* telemetry,
    uint64_t run_id,
    ef_telemetry_run_inspection_t* out_inspection) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (telemetry == nullptr) {
            return set_error(EF_INVALID_HANDLE, "Telemetry handle is null");
        }
        auto hub = store().get(telemetry);
        if (!hub) return set_error(EF_INVALID_HANDLE, "Invalid or released telemetry handle");
        if (out_inspection == nullptr ||
            !valid_header(out_inspection, sizeof(ef_telemetry_run_inspection_t),
                          EF_TELEMETRY_RUN_INSPECTION_VERSION,
                          EF_TELEMETRY_RUN_INSPECTION_VERSION)) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry run inspection output is invalid");
        }
        return hub->inspect_run(run_id, out_inspection);
    });
}

extern "C" EF_API ef_status_t ef_telemetry_export_pull(
    ef_telemetry_t* telemetry,
    char* out_buffer,
    size_t capacity,
    ef_telemetry_export_result_t* out_result) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (telemetry == nullptr) {
            return set_error(EF_INVALID_HANDLE, "Telemetry handle is null");
        }
        auto hub = store().get(telemetry);
        if (!hub) return set_error(EF_INVALID_HANDLE, "Invalid or released telemetry handle");
        if (out_result == nullptr ||
            !valid_header(out_result, sizeof(ef_telemetry_export_result_t),
                          EF_TELEMETRY_EXPORT_RESULT_VERSION,
                          EF_TELEMETRY_EXPORT_RESULT_VERSION)) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry export result output is invalid");
        }
        if (out_buffer == nullptr || capacity == 0) {
            return set_error(EF_INVALID_ARGUMENT, "Telemetry export buffer is null or empty");
        }
        const ef_status_t status = hub->export_pull(out_buffer, capacity, out_result);
        if (status == EF_NOT_SUPPORTED) {
            return set_error(status, "Telemetry export is disabled by configuration");
        }
        if (status == EF_BUSY) {
            return set_error(status, "Telemetry export rate limit active");
        }
        if (status == EF_QUOTA) {
            return set_error(status, "Telemetry export buffer is too small for the next record");
        }
        return status;
    });
}
