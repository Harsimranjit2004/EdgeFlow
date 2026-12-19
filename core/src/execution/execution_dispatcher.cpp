#include "execution_dispatcher.h"

#include <edgeflow/ef_status.h>

#include "buffer/buffer.h"
#include "error/error.h"
#include "predictor/predictor.h"
#include "run/run.h"

#include <stdexcept>
#include <utility>

namespace edgeflow {

ExecutionDispatcher::ExecutionDispatcher(std::size_t capacity)
    : capacity_(capacity == 0 ? std::size_t{1} : capacity) {
    // Started here rather than in the initializer list so every member the worker
    // touches is already constructed.
    worker_ = std::thread(&ExecutionDispatcher::worker_loop, this);
}

ExecutionDispatcher::~ExecutionDispatcher() {
    shutdown_and_join();
}

ExecutionDispatcher::SubmitResult ExecutionDispatcher::submit(
    std::shared_ptr<Run> run,
    std::shared_ptr<Predictor> predictor,
    std::shared_ptr<Buffer> input
) {
    if (!run || !predictor || !input) return SubmitResult::Invalid;

    std::lock_guard<std::mutex> lock(mutex_);
    if (stopping_) return SubmitResult::Stopping;
    if (queue_.size() >= capacity_) return SubmitResult::Full;

    queue_.push_back(Task{
        std::move(run),
        std::move(predictor),
        std::move(input)
    });
    condition_.notify_one();
    return SubmitResult::Accepted;
}

void ExecutionDispatcher::shutdown_and_join() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    condition_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

std::size_t ExecutionDispatcher::pending() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return queue_.size();
}

void ExecutionDispatcher::worker_loop() {
    for (;;) {
        Task task;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            condition_.wait(lock, [this] { return stopping_ || !queue_.empty(); });

            if (queue_.empty()) {
                if (stopping_) return;
                continue;
            }

            task = std::move(queue_.front());
            queue_.pop_front();
        }

        // Outside the lock: inference must never hold the queue mutex, and the
        // task's captures are destroyed here rather than under it.
        execute(std::move(task));
    }
}

void ExecutionDispatcher::execute(Task task) {
    if (!task.run || !task.predictor || !task.input) return;
    if (!task.run->mark_running()) return;

    try {
        std::shared_ptr<Buffer> output;
        const ef_status_t status = task.predictor->predict(*task.input, output);
        if (status == EF_OK && output) {
            task.run->complete(std::move(output));
            return;
        }

        // Expected failure: the predictor set the thread-local message, which is
        // this worker thread's own message. Preserve it on the run.
        const char* message = error::message();
        task.run->fail(std::make_exception_ptr(std::runtime_error(
            message != nullptr && message[0] != '\0'
                ? message
                : "Prediction failed")));
    } catch (...) {
        task.run->fail(std::current_exception());
    }
}

}  // namespace edgeflow
