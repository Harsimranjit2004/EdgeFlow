#include <edgeflow/edgeflow.h>

#include "error/error.h"
#include "error/exception_boundary.h"
#include "reliability/reliability.h"

#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct ef_reliability_engine {
    unsigned char reserved;
};

namespace {

using edgeflow::reliability::Engine;

class EngineStore final {
public:
    ef_reliability_engine_t* add(std::shared_ptr<Engine> engine) {
        if (!engine) return nullptr;
        auto token = std::make_unique<ef_reliability_engine>(ef_reliability_engine{0});
        ef_reliability_engine_t* key = token.get();
        std::lock_guard<std::mutex> lock(mutex_);
        engines_.emplace(key, std::move(engine));
        retired_.push_back(std::move(token));
        return key;
    }
    std::shared_ptr<Engine> get(const ef_reliability_engine_t* key) const {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = engines_.find(const_cast<ef_reliability_engine_t*>(key));
        return it == engines_.end() ? nullptr : it->second;
    }
    std::shared_ptr<Engine> take(ef_reliability_engine_t* key) {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = engines_.find(key);
        if (it == engines_.end()) return nullptr;
        auto engine = std::move(it->second);
        engines_.erase(it);
        return engine;
    }

private:
    mutable std::mutex mutex_;
    std::unordered_map<ef_reliability_engine_t*, std::shared_ptr<Engine>> engines_;
    std::vector<std::unique_ptr<ef_reliability_engine>> retired_;
};

EngineStore& store() {
    static EngineStore instance;
    return instance;
}

ef_status_t finish(ef_status_t status, const ef_reliability_error_t& error) {
    if (status != EF_OK) {
        edgeflow::error::set(status,
                             error.message[0] != '\0' ? error.message : "reliability operation failed");
    }
    return status;
}

}  // namespace

extern "C" EF_API ef_status_t ef_failure_classify(const ef_status_t status,
                                                  const ef_failure_context_t* context,
                                                  ef_failure_info_t* out_info,
                                                  ef_reliability_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_reliability_error_t error;
        edgeflow::reliability::clear_error(&error);
        const ef_status_t result =
            edgeflow::reliability::classify_failure(status, context, out_info, &error);
        if (out_error != nullptr) *out_error = error;
        return finish(result, error);
    });
}

extern "C" EF_API ef_status_t ef_retry_decide(const ef_retry_policy_t* policy,
                                              const ef_failure_info_t* failure,
                                              const ef_retry_state_t* state,
                                              ef_retry_decision_t* out_decision,
                                              ef_reliability_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_reliability_error_t error;
        edgeflow::reliability::clear_error(&error);
        const ef_status_t result =
            edgeflow::reliability::decide_retry(policy, failure, state, out_decision, &error);
        if (out_error != nullptr) *out_error = error;
        return finish(result, error);
    });
}

extern "C" EF_API ef_status_t ef_reliability_engine_create(
    const ef_reliability_engine_config_t* config, ef_reliability_engine_t** out_engine,
    ef_reliability_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_reliability_error_t error;
        edgeflow::reliability::clear_error(&error);
        if (out_engine == nullptr) {
            edgeflow::reliability::fail(&error, EF_INVALID_ARGUMENT,
                                        EF_RELIABILITY_ERR_INVALID_STRUCT, "engine",
                                        "reliability engine output is null");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_ARGUMENT, error);
        }
        *out_engine = nullptr;
        if (config == nullptr || config->struct_size != sizeof(*config) ||
            config->struct_version != EF_RELIABILITY_ENGINE_CONFIG_VERSION) {
            edgeflow::reliability::fail(&error, EF_INVALID_ARGUMENT,
                                        EF_RELIABILITY_ERR_INVALID_STRUCT, "config",
                                        "reliability engine config struct invalid");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_ARGUMENT, error);
        }
        if (config->flags != 0 || config->policy_version == 0 ||
            config->failure_threshold < 1 || config->failure_threshold > 16 ||
            config->failure_window_ns > (1ull << 40) || config->cooldown_ns == 0 ||
            config->cooldown_ns > (1ull << 40) ||
            config->half_open_probe_limit < 1 || config->half_open_probe_limit > 4 ||
            config->half_open_successes_required < 1 ||
            config->half_open_successes_required > 4 || config->max_scopes < 1 ||
            config->max_scopes > EF_RELIABILITY_MAX_SCOPES) {
            edgeflow::reliability::fail(&error, EF_INVALID_ARGUMENT,
                                        EF_RELIABILITY_ERR_INVALID_POLICY, "config",
                                        "reliability engine config fields out of bounds");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_ARGUMENT, error);
        }
        auto engine = std::make_shared<Engine>(*config);
        ef_reliability_engine_t* handle = store().add(engine);
        if (handle == nullptr) {
            edgeflow::reliability::fail(&error, EF_OUT_OF_MEMORY,
                                        EF_RELIABILITY_ERR_INVALID_STRUCT, "engine",
                                        "reliability engine handle allocation failed");
            if (out_error) *out_error = error;
            return finish(EF_OUT_OF_MEMORY, error);
        }
        *out_engine = handle;
        if (out_error) *out_error = error;
        return EF_OK;
    });
}

extern "C" EF_API void ef_reliability_engine_destroy(ef_reliability_engine_t* engine) {
    (void)edgeflow::error::boundary([&]() -> ef_status_t {
        if (engine != nullptr) (void)store().take(engine);
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_reliability_engine_allow(
    ef_reliability_engine_t* engine, const char* scope_key, uint64_t now_ns,
    ef_breaker_decision_t* out_decision, ef_reliability_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_reliability_error_t error;
        edgeflow::reliability::clear_error(&error);
        auto handle = store().get(engine);
        if (!handle) {
            edgeflow::reliability::fail(&error, EF_INVALID_HANDLE,
                                        EF_RELIABILITY_ERR_INVALID_SCOPE, "engine",
                                        "invalid reliability engine handle");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_HANDLE, error);
        }
        if (scope_key == nullptr) {
            edgeflow::reliability::fail(&error, EF_INVALID_ARGUMENT,
                                        EF_RELIABILITY_ERR_INVALID_SCOPE, "scope_key",
                                        "breaker scope key is null");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_ARGUMENT, error);
        }
        const ef_status_t result = handle->allow(scope_key, now_ns, out_decision, &error);
        if (out_error) *out_error = error;
        return finish(result, error);
    });
}

extern "C" EF_API ef_status_t ef_reliability_engine_record(
    ef_reliability_engine_t* engine, const char* scope_key, uint32_t outcome, uint64_t now_ns,
    ef_breaker_record_t* out_record, ef_reliability_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_reliability_error_t error;
        edgeflow::reliability::clear_error(&error);
        auto handle = store().get(engine);
        if (!handle) {
            edgeflow::reliability::fail(&error, EF_INVALID_HANDLE,
                                        EF_RELIABILITY_ERR_INVALID_SCOPE, "engine",
                                        "invalid reliability engine handle");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_HANDLE, error);
        }
        if (scope_key == nullptr) {
            edgeflow::reliability::fail(&error, EF_INVALID_ARGUMENT,
                                        EF_RELIABILITY_ERR_INVALID_SCOPE, "scope_key",
                                        "breaker scope key is null");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_ARGUMENT, error);
        }
        const ef_status_t result =
            handle->record(scope_key, outcome, now_ns, out_record, &error);
        if (out_error) *out_error = error;
        return finish(result, error);
    });
}

extern "C" EF_API ef_status_t ef_reliability_engine_get_breaker(
    ef_reliability_engine_t* engine, const char* scope_key, ef_breaker_info_t* out_info,
    ef_reliability_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_reliability_error_t error;
        edgeflow::reliability::clear_error(&error);
        auto handle = store().get(engine);
        if (!handle) {
            edgeflow::reliability::fail(&error, EF_INVALID_HANDLE,
                                        EF_RELIABILITY_ERR_INVALID_SCOPE, "engine",
                                        "invalid reliability engine handle");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_HANDLE, error);
        }
        if (scope_key == nullptr) {
            edgeflow::reliability::fail(&error, EF_INVALID_ARGUMENT,
                                        EF_RELIABILITY_ERR_INVALID_SCOPE, "scope_key",
                                        "breaker scope key is null");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_ARGUMENT, error);
        }
        const ef_status_t result = handle->get(scope_key, out_info, &error);
        if (out_error) *out_error = error;
        return finish(result, error);
    });
}

extern "C" EF_API ef_status_t ef_reliability_engine_reset_breaker(
    ef_reliability_engine_t* engine, const char* scope_key, uint64_t now_ns,
    ef_breaker_info_t* out_info, ef_reliability_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_reliability_error_t error;
        edgeflow::reliability::clear_error(&error);
        auto handle = store().get(engine);
        if (!handle) {
            edgeflow::reliability::fail(&error, EF_INVALID_HANDLE,
                                        EF_RELIABILITY_ERR_INVALID_SCOPE, "engine",
                                        "invalid reliability engine handle");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_HANDLE, error);
        }
        if (scope_key == nullptr) {
            edgeflow::reliability::fail(&error, EF_INVALID_ARGUMENT,
                                        EF_RELIABILITY_ERR_INVALID_SCOPE, "scope_key",
                                        "breaker scope key is null");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_ARGUMENT, error);
        }
        const ef_status_t result = handle->reset(scope_key, now_ns, out_info, &error);
        if (out_error) *out_error = error;
        return finish(result, error);
    });
}

extern "C" EF_API ef_status_t ef_fallback_decide(
    const ef_fallback_policy_t* policy, const ef_fallback_candidate_t* candidates,
    uint32_t candidate_count, const ef_fallback_context_t* context,
    ef_fallback_decision_t* out_decision, ef_reliability_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_reliability_error_t error;
        edgeflow::reliability::clear_error(&error);
        const ef_status_t result = edgeflow::reliability::decide_fallback(
            policy, candidates, candidate_count, context, out_decision, &error);
        if (out_error) *out_error = error;
        return finish(result, error);
    });
}

extern "C" EF_API ef_status_t ef_fallback_recovery_decide(
    const ef_fallback_policy_t* policy, uint32_t current_selected_index,
    uint32_t preferred_eligible, uint64_t eligible_since_ns, uint64_t now_ns,
    ef_fallback_recovery_decision_t* out_decision, ef_reliability_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_reliability_error_t error;
        edgeflow::reliability::clear_error(&error);
        const ef_status_t result = edgeflow::reliability::decide_fallback_recovery(
            policy, current_selected_index, preferred_eligible, eligible_since_ns, now_ns,
            out_decision, &error);
        if (out_error) *out_error = error;
        return finish(result, error);
    });
}

extern "C" EF_API ef_status_t ef_adaptive_evaluate(
    const ef_adaptive_policy_t* policy, const ef_adaptive_snapshot_t* snapshot,
    const ef_adaptive_state_t* state, ef_adaptive_decision_t* out_decision,
    ef_reliability_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_reliability_error_t error;
        edgeflow::reliability::clear_error(&error);
        const ef_status_t result = edgeflow::reliability::evaluate_adaptive(
            policy, snapshot, state, out_decision, &error);
        if (out_error) *out_error = error;
        return finish(result, error);
    });
}

extern "C" EF_API ef_status_t ef_reliability_publish_attempt(
    const ef_reliability_attempt_event_t* event, ef_reliability_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_reliability_error_t error;
        edgeflow::reliability::clear_error(&error);
        const ef_status_t result = edgeflow::reliability::publish_attempt(event, &error);
        if (out_error) *out_error = error;
        return finish(result, error);
    });
}
