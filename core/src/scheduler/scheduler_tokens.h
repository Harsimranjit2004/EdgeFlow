#pragma once

#include <edgeflow/ef_scheduler.h>

#include "scheduler/scheduler.h"

#include <memory>

namespace edgeflow::scheduler {

// Opaque public handles are allocated tokens, never dereferenced objects.
ef_scheduler_t* register_scheduler(std::shared_ptr<Scheduler> scheduler);
std::shared_ptr<Scheduler> acquire_scheduler(ef_scheduler_t* handle);
std::shared_ptr<Scheduler> take_scheduler(ef_scheduler_t* handle);

ef_scheduler_task_t* register_task(std::shared_ptr<Task> task);
std::shared_ptr<Task> acquire_task(ef_scheduler_task_t* handle);
std::shared_ptr<Task> take_task(ef_scheduler_task_t* handle);

}  // namespace edgeflow::scheduler
