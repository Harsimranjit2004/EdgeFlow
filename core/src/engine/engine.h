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

// Resolves a model name the explicit factory map does not know. Installed by an
// adapter translation unit (W3) so the core library never links a runtime
// itself; the resolver returns null when the name is not its model.
using ExecutorResolver = std::function<std::shared_ptr<ExecutionInterface>(const std::string&)>;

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

    // Process-wide fallback for names not present in the explicit map. Not part
    // of the public ABI; adapters call it from their own translation unit.
    static void set_executor_resolver(ExecutorResolver resolver);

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
