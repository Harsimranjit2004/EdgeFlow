#include <edgeflow/edgeflow.h>

#include "api/handle_registry.h"
#include "buffer/buffer.h"
#include "error/error.h"
#include "error/exception_boundary.h"
#include "scheduler/scheduler.h"
#include "scheduler/scheduler_policy.h"
#include "scheduler/scheduler_tokens.h"
#include "session/session_manager.h"
#include "session/session_tokens.h"
#include "tensor/tensor_spec.h"
#include "tensor/tensor_validation.h"

#include <cstring>
#include <memory>
#include <string>
#include <utility>

namespace {

ef_status_t return_status(ef_status_t status, const std::string& error) {
    if (status != EF_OK) {
        edgeflow::error::set(status, error.empty() ? "scheduler operation failed" : error.c_str());
    }
    return status;
}

ef_status_t valid_struct(const void* pointer, std::size_t minimum_size, uint32_t version,
                         uint32_t version_expected, const char* name) {
    if (pointer == nullptr) return edgeflow::error::set(EF_INVALID_ARGUMENT, name);
    const auto* bytes = static_cast<const unsigned char*>(pointer);
    uint32_t struct_size = 0;
    uint32_t struct_version = 0;
    std::memcpy(&struct_size, bytes, sizeof struct_size);
    std::memcpy(&struct_version, bytes + sizeof struct_size, sizeof struct_version);
    if (struct_size < minimum_size) {
        return edgeflow::error::set(EF_INVALID_ARGUMENT, "structure is too small");
    }
    if (struct_version != version_expected) {
        return edgeflow::error::set(EF_NOT_SUPPORTED, name);
    }
    (void)version;
    return EF_OK;
}

}  // namespace

extern "C" EF_API ef_status_t ef_scheduler_create(
    const ef_scheduler_config_t* config,
    ef_scheduler_t** out_scheduler) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_scheduler == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Scheduler output pointer is null");
        }
        *out_scheduler = nullptr;
        if (config == nullptr ||
            config->struct_size < sizeof(ef_scheduler_config_t) ||
            config->struct_version != EF_SCHEDULER_CONFIG_VERSION || config->flags != 0) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Scheduler config is invalid");
        }
        if (config->policy_version != EF_SCHEDULER_POLICY_VERSION) {
            return edgeflow::error::set(EF_NOT_SUPPORTED, "Unsupported scheduler policy version");
        }
        std::shared_ptr<edgeflow::resource::ResourceGovernor> governor;
        if (config->session_manager != nullptr) {
            auto manager = edgeflow::session::acquire_manager(config->session_manager);
            if (!manager) {
                return edgeflow::error::set(EF_INVALID_HANDLE,
                                            "Invalid session manager handle");
            }
            governor = manager->governor();
        }
        edgeflow::scheduler::Scheduler::InternalConfig internal;
        internal.policy.queue_capacity[0] = config->queue_capacity_background;
        internal.policy.queue_capacity[1] = config->queue_capacity_interactive;
        internal.policy.queue_capacity[2] = config->queue_capacity_system;
        internal.policy.aging_interval_ns = config->aging_interval_ns;
        internal.policy.aging_boost_per_interval = config->aging_boost_per_interval;
        internal.policy.estimate_confidence_min = config->estimate_confidence_min;
        internal.policy.policy_version = config->policy_version;
        internal.worker_count = config->worker_count;
        internal.governor = std::move(governor);
        std::shared_ptr<edgeflow::scheduler::Scheduler> scheduler;
        std::string error;
        const ef_status_t status =
            edgeflow::scheduler::Scheduler::create(internal, &scheduler, &error);
        if (status != EF_OK) return return_status(status, error);
        ef_scheduler_t* handle =
            edgeflow::scheduler::register_scheduler(std::move(scheduler));
        if (handle == nullptr) {
            return edgeflow::error::set(EF_INTERNAL_ERROR, "Scheduler registration failed");
        }
        *out_scheduler = handle;
        return EF_OK;
    });
}

extern "C" EF_API void ef_scheduler_destroy(ef_scheduler_t* scheduler) {
    (void)edgeflow::error::boundary([&]() -> ef_status_t {
        if (scheduler == nullptr) return EF_OK;
        auto object = edgeflow::scheduler::take_scheduler(scheduler);
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid scheduler handle");
        }
        object->shutdown();
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_scheduler_submit(
    ef_scheduler_t* scheduler,
    const ef_scheduler_task_desc_t* descriptor,
    ef_scheduler_task_t** out_task,
    ef_scheduler_decision_t* out_decision) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_task == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Task output pointer is null");
        }
        *out_task = nullptr;
        if (scheduler == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Scheduler handle is null");
        }
        if (descriptor == nullptr ||
            descriptor->struct_size < sizeof(ef_scheduler_task_desc_t) ||
            descriptor->struct_version != EF_SCHEDULER_TASK_DESC_VERSION ||
            (descriptor->flags & ~EF_SCHEDULER_TASK_FLAG_DEADLINE_ABSOLUTE) != 0) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Task descriptor is invalid");
        }
        auto object = edgeflow::scheduler::acquire_scheduler(scheduler);
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released scheduler handle");
        }
        const char* id_end = static_cast<const char*>(
            std::memchr(descriptor->request_id, '\0', sizeof descriptor->request_id));
        if (id_end == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "request_id is not terminated");
        }
        const std::string request_id(descriptor->request_id);

        edgeflow::scheduler::TaskExecutor executor;
        bool cancel_supported = false;
        if (descriptor->session != nullptr) {
            if (descriptor->input == nullptr) {
                return edgeflow::error::set(EF_INVALID_ARGUMENT,
                                            "Input descriptor is required for a session task");
            }
            auto session = edgeflow::session::acquire_session(descriptor->session);
            if (!session) {
                return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid session handle");
            }
            edgeflow::TensorSpec parsed;
            const ef_status_t validation = edgeflow::validate_tensor_desc(descriptor->input, parsed);
            if (validation != EF_OK) return validation;
            edgeflow::TensorSpec expected;
            std::string error;
            const ef_status_t spec_status = session->input_spec(&expected, &error);
            if (spec_status != EF_OK) return return_status(spec_status, error);
            if (!edgeflow::tensor_specs_match(expected, parsed)) {
                return edgeflow::error::set(EF_INVALID_ARGUMENT,
                                            "Input tensor does not match session input contract");
            }
            auto input_copy =
                edgeflow::Buffer::copy_from(descriptor->input->data, parsed.byte_count);
            executor = [session, parsed, input_copy](
                           const edgeflow::scheduler::Task&,
                           std::shared_ptr<edgeflow::Buffer>* out_output,
                           std::string* err) -> ef_status_t {
                return session->execute(parsed, *input_copy, out_output, err);
            };
            cancel_supported = false; // ExecuTorch adapter does not advertise cooperative cancel
        } else if (descriptor->input != nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT,
                                        "input must be NULL for a metadata/no-op task");
        }

        edgeflow::scheduler::TaskInput input;
        input.request_id = request_id;
        input.task_class = static_cast<edgeflow::scheduler::TaskClass>(descriptor->task_class);
        input.priority = descriptor->priority;
        input.deadline_offset_ns = descriptor->deadline_offset_ns;
        input.service_estimate_ns = descriptor->service_estimate_ns;
        input.estimate_confidence = descriptor->estimate_confidence;
        input.resource_bytes = descriptor->resource_bytes;
        input.mode = static_cast<edgeflow::scheduler::PolicyMode>(descriptor->policy_mode);
        input.flags = 0;
        if ((descriptor->flags & EF_SCHEDULER_TASK_FLAG_DEADLINE_ABSOLUTE) != 0) {
            input.flags = EF_SCHEDULER_TASK_FLAG_DEADLINE_ABSOLUTE;
        }

        std::shared_ptr<edgeflow::scheduler::Task> task;
        ef_scheduler_decision_t decision;
        std::string error;
        const ef_status_t status = object->submit(
            input, std::move(executor), cancel_supported, &task, &decision, &error);
        if (out_decision != nullptr) *out_decision = decision;
        if (status != EF_OK) return return_status(status, error);
        ef_scheduler_task_t* handle = edgeflow::scheduler::register_task(std::move(task));
        if (handle == nullptr) {
            return edgeflow::error::set(EF_INTERNAL_ERROR, "Task registration failed");
        }
        *out_task = handle;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_scheduler_cancel(ef_scheduler_task_t* task) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (task == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Task handle is null");
        }
        auto object = edgeflow::scheduler::acquire_task(task);
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released task handle");
        }
        auto scheduler = object->scheduler.lock();
        if (!scheduler) {
            return edgeflow::error::set(EF_INVALID_STATE, "Scheduler is no longer available");
        }
        std::string error;
        const ef_status_t status = scheduler->cancel_task(object, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_scheduler_task_wait(
    ef_scheduler_task_t* task,
    uint64_t timeout_ns,
    ef_scheduler_task_status_t* out_status) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (task == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Task handle is null");
        }
        const ef_status_t struct_status =
            valid_struct(out_status, sizeof(ef_scheduler_task_status_t),
                         EF_SCHEDULER_TASK_STATUS_VERSION, EF_SCHEDULER_TASK_STATUS_VERSION,
                         "Task status output is invalid");
        if (struct_status != EF_OK) return struct_status;
        auto object = edgeflow::scheduler::acquire_task(task);
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released task handle");
        }
        auto scheduler = object->scheduler.lock();
        if (!scheduler) {
            return edgeflow::error::set(EF_INVALID_STATE, "Scheduler is no longer available");
        }
        std::string error;
        const ef_status_t status = scheduler->wait_task(object, timeout_ns, out_status, &error);
        if (status != EF_OK && status != EF_TIMEOUT) return return_status(status, error);
        return status;
    });
}

extern "C" EF_API ef_status_t ef_scheduler_task_status(
    const ef_scheduler_task_t* task,
    ef_scheduler_task_status_t* out_status) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (task == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Task handle is null");
        }
        const ef_status_t struct_status =
            valid_struct(out_status, sizeof(ef_scheduler_task_status_t),
                         EF_SCHEDULER_TASK_STATUS_VERSION, EF_SCHEDULER_TASK_STATUS_VERSION,
                         "Task status output is invalid");
        if (struct_status != EF_OK) return struct_status;
        auto object = edgeflow::scheduler::acquire_task(const_cast<ef_scheduler_task_t*>(task));
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released task handle");
        }
        auto scheduler = object->scheduler.lock();
        if (!scheduler) {
            return edgeflow::error::set(EF_INVALID_STATE, "Scheduler is no longer available");
        }
        std::string error;
        const ef_status_t status = scheduler->task_status(object, out_status, &error);
        return return_status(status, error);
    });
}

extern "C" EF_API ef_status_t ef_scheduler_task_take_output(
    ef_scheduler_task_t* task,
    ef_buf_t** out_buf) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (out_buf == nullptr) {
            return edgeflow::error::set(EF_INVALID_ARGUMENT, "Output buffer pointer is null");
        }
        *out_buf = nullptr;
        if (task == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Task handle is null");
        }
        auto object = edgeflow::scheduler::acquire_task(task);
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released task handle");
        }
        auto scheduler = object->scheduler.lock();
        if (!scheduler) {
            return edgeflow::error::set(EF_INVALID_STATE, "Scheduler is no longer available");
        }
        std::shared_ptr<edgeflow::Buffer> output;
        std::string error;
        const ef_status_t status = scheduler->take_output(object, &output, &error);
        if (status != EF_OK) return return_status(status, error);
        ef_buf_t* handle = edgeflow::api::register_buffer(std::move(output));
        if (handle == nullptr) {
            return edgeflow::error::set(EF_INTERNAL_ERROR, "Output buffer registration failed");
        }
        *out_buf = handle;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_scheduler_task_release(ef_scheduler_task_t* task) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (task == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Task handle is null");
        }
        auto object = edgeflow::scheduler::take_task(task);
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released task handle");
        }
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_scheduler_get_stats(
    const ef_scheduler_t* scheduler,
    ef_scheduler_stats_t* out_stats) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        if (scheduler == nullptr) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Scheduler handle is null");
        }
        const ef_status_t struct_status =
            valid_struct(out_stats, sizeof(ef_scheduler_stats_t), EF_SCHEDULER_STATS_VERSION,
                         EF_SCHEDULER_STATS_VERSION, "Scheduler stats output is invalid");
        if (struct_status != EF_OK) return struct_status;
        auto object =
            edgeflow::scheduler::acquire_scheduler(const_cast<ef_scheduler_t*>(scheduler));
        if (!object) {
            return edgeflow::error::set(EF_INVALID_HANDLE, "Invalid or released scheduler handle");
        }
        std::string error;
        const ef_status_t status = object->stats(out_stats, &error);
        return return_status(status, error);
    });
}
