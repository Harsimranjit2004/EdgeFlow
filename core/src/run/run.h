#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>

#include "buffer/buffer.h"
#include "engine/handle_types.h"

namespace edgeflow {

// One submitted prediction. Owns only per-execution state and its output; it owns
// no thread, no queue, and no reference to a predictor or engine.
//
// The states mirror ef_run_state_t exactly. There is deliberately no TimedOut
// state: this build has no per-run execution deadline, and a public value that
// can never be observed would be a false contract (ADR-0003).
class Run final : public HandleObject {
public:
    enum class State : std::uint8_t {
        Queued,
        Running,
        Completed,
        Failed,
        Cancelled
    };

    Run() = default;
    ~Run() override = default;

    Run(const Run&) = delete;
    Run& operator=(const Run&) = delete;
    Run(Run&&) = delete;
    Run& operator=(Run&&) = delete;

    [[nodiscard]]
    HandleType type() const noexcept override;

    [[nodiscard]]
    State state() const noexcept;

    // Queued -> Running. Returns false if the run was already cancelled or is no
    // longer queued; the worker must not execute in that case.
    bool mark_running();

    // Running -> Completed, or -> Cancelled when cancellation was requested
    // first. Rejects a null output and any other source state.
    bool complete(std::shared_ptr<Buffer> output);

    // Non-terminal -> Failed. The first terminal transition always wins.
    bool fail(std::exception_ptr failure);

    // Records cancellation intent. A queued run becomes Cancelled immediately; a
    // running run stays Running until the worker resolves it after execution.
    // Returns true when the request was accepted or the run was already cancelled.
    bool request_cancel();

    // True when a terminal state was reached within the timeout.
    [[nodiscard]]
    bool wait_for(std::chrono::milliseconds timeout) const;

    // Non-null only for a completed run.
    [[nodiscard]]
    std::shared_ptr<Buffer> result() const;

    [[nodiscard]]
    std::exception_ptr failure() const;

private:
    static bool is_terminal(State state) noexcept;

    mutable std::mutex mutex_;
    mutable std::condition_variable condition_;
    State state_ = State::Queued;
    bool cancel_requested_ = false;
    std::shared_ptr<Buffer> output_;
    std::exception_ptr failure_;
};

}  // namespace edgeflow
