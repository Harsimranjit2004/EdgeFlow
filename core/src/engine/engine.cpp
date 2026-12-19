#include "engine.h"

#include "execution/execution_dispatcher.h"

#include <mutex>
#include <stdexcept>
#include <utility>

namespace edgeflow {

namespace {

// Guarded by its own mutex so registering a resolver cannot race a lookup.
std::mutex resolver_mutex;
ExecutorResolver executor_resolver;

}  // namespace

Engine::Engine(EngineConfig config)
    : config_(std::move(config)) {}

void Engine::set_executor_resolver(ExecutorResolver resolver) {
    std::lock_guard<std::mutex> lock(resolver_mutex);
    executor_resolver = std::move(resolver);
}

Engine::~Engine() {
    // Drains and joins outside every registry lock. A queued task holds a
    // shared_ptr<Predictor>, which holds this engine, so an engine with in-flight
    // work cannot reach this destructor while the worker still needs it.
    if (dispatcher_) {
        dispatcher_->shutdown_and_join();
    }
}

ExecutionDispatcher& Engine::dispatcher() {
    std::call_once(dispatcher_once_, [this] {
        dispatcher_ = std::make_unique<ExecutionDispatcher>();
    });
    return *dispatcher_;
}

HandleType Engine::type() const noexcept {
    return HandleType::Engine;
}

const EngineConfig& Engine::config() const noexcept {
    return config_;
}

void Engine::register_executor(std::string name, ExecutorFactory factory) {
    if (name.empty()) {
        throw std::invalid_argument("Executor name must not be empty");
    }
    if (!factory) {
        throw std::invalid_argument("Executor factory must be callable");
    }

    std::lock_guard<std::mutex> lock(executors_mutex_);
    executors_[std::move(name)] = std::move(factory);
}

std::shared_ptr<ExecutionInterface> Engine::create_executor(const std::string& name) const {
    if (name.empty()) return nullptr;

    ExecutorFactory factory;
    {
        std::lock_guard<std::mutex> lock(executors_mutex_);
        const auto found = executors_.find(name);
        if (found != executors_.end()) {
            factory = found->second;
        }
    }

    if (!factory) {
        // Explicit registrations always win; the built-in resolver is only a
        // fallback for a name the map does not know (a model path in M0).
        ExecutorResolver resolver;
        {
            std::lock_guard<std::mutex> lock(resolver_mutex);
            resolver = executor_resolver;
        }
        return resolver ? resolver(name) : nullptr;
    }

    // Construction happens outside the lock: a factory allocates, may throw, and
    // could re-enter the engine. Holding the registry mutex there would turn a
    // slow load into a stall for every other lookup.
    return factory();
}

}  // namespace edgeflow
