#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

namespace edgeflow {

class Buffer;
class Predictor;
class Run;

// The smallest thing that can honestly call itself asynchronous: one worker, a
// bounded FIFO, and an orderly join. It is not a scheduler — no priorities, no
// admission policy, no scaling (that is M5).
//
// Ownership: a task holds shared references to the run, the predictor and the
// copied input, so the caller may release every public handle immediately. The
// run never holds a task; the task holds the run.
class ExecutionDispatcher final {
public:
    enum class SubmitResult {
        Accepted,
        Full,
        Stopping,
        Invalid
    };

    explicit ExecutionDispatcher(std::size_t capacity = 32);
    ~ExecutionDispatcher();

    ExecutionDispatcher(const ExecutionDispatcher&) = delete;
    ExecutionDispatcher& operator=(const ExecutionDispatcher&) = delete;
    ExecutionDispatcher(ExecutionDispatcher&&) = delete;
    ExecutionDispatcher& operator=(ExecutionDispatcher&&) = delete;

    SubmitResult submit(
        std::shared_ptr<Run> run,
        std::shared_ptr<Predictor> predictor,
        std::shared_ptr<Buffer> input
    );

    // Stops accepting work, drains what is queued, then joins the worker.
    // Idempotent. Never call this from the worker itself.
    void shutdown_and_join();

    [[nodiscard]] std::size_t pending() const;

private:
    struct Task {
        std::shared_ptr<Run> run;
        std::shared_ptr<Predictor> predictor;
        std::shared_ptr<Buffer> input;
    };

    void worker_loop();
    void execute(Task task);

    mutable std::mutex mutex_;
    std::condition_variable condition_;
    std::deque<Task> queue_;
    std::thread worker_;
    bool stopping_ = false;
    std::size_t capacity_;
};

}  // namespace edgeflow
