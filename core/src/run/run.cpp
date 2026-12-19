#include "run.h"

#include <utility>

namespace edgeflow {

bool Run::is_terminal(State state) noexcept {
    switch (state) {
        case State::Completed:
        case State::Failed:
        case State::Cancelled:
            return true;
        case State::Queued:
        case State::Running:
            return false;
    }
    return true;
}

HandleType Run::type() const noexcept {
    return HandleType::Run;
}

Run::State Run::state() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

bool Run::mark_running() {
    bool notify = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ != State::Queued) return false;
        if (cancel_requested_) {
            // Cancellation won the race before the worker claimed the task. The
            // predictor must not be invoked.
            state_ = State::Cancelled;
            notify = true;
        } else {
            state_ = State::Running;
        }
    }
    if (notify) condition_.notify_all();
    return true;
}

bool Run::complete(std::shared_ptr<Buffer> output) {
    if (!output) return false;

    bool notify = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ != State::Running) return false;
        if (cancel_requested_) {
            // A cancellation observed before the result is published wins; the
            // output is discarded so no caller can observe a cancelled success.
            state_ = State::Cancelled;
            output_.reset();
            notify = true;
        } else {
            output_ = std::move(output);
            state_ = State::Completed;
            notify = true;
        }
    }
    if (notify) condition_.notify_all();
    return true;
}

bool Run::fail(std::exception_ptr failure) {
    bool notify = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (is_terminal(state_)) return false;
        failure_ = std::move(failure);
        state_ = State::Failed;
        notify = true;
    }
    if (notify) condition_.notify_all();
    return true;
}

bool Run::request_cancel() {
    bool notify = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (is_terminal(state_)) {
            return state_ == State::Cancelled;
        }
        cancel_requested_ = true;
        if (state_ == State::Queued) {
            state_ = State::Cancelled;
            notify = true;
        }
        // Running: the worker resolves the cancellation once execute() returns.
    }
    if (notify) condition_.notify_all();
    return true;
}

bool Run::wait_for(std::chrono::milliseconds timeout) const {
    std::unique_lock<std::mutex> lock(mutex_);
    // Predicate form: a spurious notification must not be mistaken for completion,
    // and a zero timeout degrades to an immediate poll.
    return condition_.wait_for(lock, timeout, [this] { return is_terminal(state_); });
}

std::shared_ptr<Buffer> Run::result() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ != State::Completed) return nullptr;
    return output_;
}

std::exception_ptr Run::failure() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return failure_;
}

}  // namespace edgeflow
