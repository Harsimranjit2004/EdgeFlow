#pragma once

#include "engine_config.h"
#include "handle_types.h"

#include "adapter/execution_interface.h"

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace edgeflow {

class ExecutionDispatcher;

// Builds one execution implementation. The public ABI selects an implementation
// by name only; the factory itself never crosses the boundary.
using ExecutorFactory = std::function<std::shared_ptr<ExecutionInterface>()>;

class Engine final : public HandleObject {
public:
    explicit Engine(EngineConfig config);
    // Out of line: joins the dispatcher, so it needs the complete type.
    ~Engine() override;

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    Engine(Engine&&) = delete;
    Engine& operator=(Engine&&) = delete;

    HandleType type() const noexcept override;
    const EngineConfig& config() const noexcept;

    // Internal registry behind ef_predictor_create. Not part of the public ABI:
    // no C symbol, no public header. Adapters and tests populate it; a C caller
    // only ever sees the resulting predictor handle.
    void register_executor(std::string name, ExecutorFactory factory);

    // Returns null when no factory is registered under `name`. The factory runs
    // outside the registry lock so it cannot deadlock a concurrent lookup.
    std::shared_ptr<ExecutionInterface> create_executor(const std::string& name) const;

    // Created on first use so an engine that never submits starts no thread.
    // Shut down (drained and joined) by ~Engine.
    ExecutionDispatcher& dispatcher();

private:
    const EngineConfig config_;

    mutable std::mutex executors_mutex_;
    std::unordered_map<std::string, ExecutorFactory> executors_;

    std::once_flag dispatcher_once_;
    std::unique_ptr<ExecutionDispatcher> dispatcher_;
};

}  // namespace edgeflow
