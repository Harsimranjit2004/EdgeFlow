#include "scheduler/scheduler_tokens.h"

#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

struct ef_scheduler {
    unsigned char reserved;
};
struct ef_scheduler_task {
    unsigned char reserved;
};

namespace edgeflow::scheduler {
namespace {

class TokenStore final {
public:
    ef_scheduler_t* add_scheduler(std::shared_ptr<Scheduler> scheduler) {
        if (!scheduler) return nullptr;
        auto token = std::make_unique<ef_scheduler>(ef_scheduler{0});
        ef_scheduler_t* key = token.get();
        std::lock_guard<std::mutex> lock(mutex_);
        retire_schedulers_.reserve(retire_schedulers_.size() + 1);
        const auto inserted = schedulers_.emplace(key, std::move(scheduler));
        if (!inserted.second) return nullptr;
        retire_schedulers_.push_back(std::move(token));
        return key;
    }
    std::shared_ptr<Scheduler> get_scheduler(ef_scheduler_t* key) {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = schedulers_.find(key);
        return found == schedulers_.end() ? nullptr : found->second;
    }
    std::shared_ptr<Scheduler> remove_scheduler(ef_scheduler_t* key) {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = schedulers_.find(key);
        if (found == schedulers_.end()) return nullptr;
        auto object = std::move(found->second);
        schedulers_.erase(found);
        return object;
    }
    ef_scheduler_task_t* add_task(std::shared_ptr<Task> task) {
        if (!task) return nullptr;
        auto token = std::make_unique<ef_scheduler_task>(ef_scheduler_task{0});
        ef_scheduler_task_t* key = token.get();
        std::lock_guard<std::mutex> lock(mutex_);
        retire_tasks_.reserve(retire_tasks_.size() + 1);
        const auto inserted = tasks_.emplace(key, std::move(task));
        if (!inserted.second) return nullptr;
        retire_tasks_.push_back(std::move(token));
        return key;
    }
    std::shared_ptr<Task> get_task(ef_scheduler_task_t* key) {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = tasks_.find(key);
        return found == tasks_.end() ? nullptr : found->second;
    }
    std::shared_ptr<Task> remove_task(ef_scheduler_task_t* key) {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = tasks_.find(key);
        if (found == tasks_.end()) return nullptr;
        auto object = std::move(found->second);
        tasks_.erase(found);
        return object;
    }

private:
    std::mutex mutex_;
    std::unordered_map<ef_scheduler_t*, std::shared_ptr<Scheduler>> schedulers_;
    std::unordered_map<ef_scheduler_task_t*, std::shared_ptr<Task>> tasks_;
    std::vector<std::unique_ptr<ef_scheduler>> retire_schedulers_;
    std::vector<std::unique_ptr<ef_scheduler_task>> retire_tasks_;
};

TokenStore& store() {
    static TokenStore instance;
    return instance;
}

}  // namespace

ef_scheduler_t* register_scheduler(std::shared_ptr<Scheduler> scheduler) {
    return store().add_scheduler(std::move(scheduler));
}
std::shared_ptr<Scheduler> acquire_scheduler(ef_scheduler_t* handle) {
    return store().get_scheduler(handle);
}
std::shared_ptr<Scheduler> take_scheduler(ef_scheduler_t* handle) {
    return store().remove_scheduler(handle);
}
ef_scheduler_task_t* register_task(std::shared_ptr<Task> task) {
    return store().add_task(std::move(task));
}
std::shared_ptr<Task> acquire_task(ef_scheduler_task_t* handle) {
    return store().get_task(handle);
}
std::shared_ptr<Task> take_task(ef_scheduler_task_t* handle) {
    return store().remove_task(handle);
}

}  // namespace edgeflow::scheduler
