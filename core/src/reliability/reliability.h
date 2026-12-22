#pragma once

#include <edgeflow/ef_reliability.h>

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>

namespace edgeflow::reliability {

void clear_error(ef_reliability_error_t* error);
ef_status_t fail(ef_reliability_error_t* error, ef_status_t status, uint32_t code,
                 const char* field, const char* message);
bool valid_token(const char* text, size_t max_len);
bool valid_digest(const char* text);

ef_status_t classify_failure(ef_status_t status, const ef_failure_context_t* context,
                             ef_failure_info_t* out, ef_reliability_error_t* error);
ef_status_t decide_retry(const ef_retry_policy_t* policy, const ef_failure_info_t* failure,
                         const ef_retry_state_t* state, ef_retry_decision_t* out,
                         ef_reliability_error_t* error);

class Engine {
public:
    explicit Engine(const ef_reliability_engine_config_t& config) : config_(config) {}
    ef_status_t allow(const std::string& scope, uint64_t now_ns, ef_breaker_decision_t* out,
                      ef_reliability_error_t* error);
    ef_status_t record(const std::string& scope, uint32_t outcome, uint64_t now_ns,
                       ef_breaker_record_t* out, ef_reliability_error_t* error);
    ef_status_t get(const std::string& scope, ef_breaker_info_t* out,
                    ef_reliability_error_t* error) const;
    ef_status_t reset(const std::string& scope, uint64_t now_ns, ef_breaker_info_t* out,
                      ef_reliability_error_t* error);

private:
    struct ScopeState {
        uint32_t state = EF_BREAKER_STATE_CLOSED;
        uint64_t opened_at_ns = 0;
        uint64_t cooldown_until_ns = 0;
        uint64_t last_time_ns = 0;
        bool has_last_time = false;
        std::deque<uint64_t> failure_times;
        uint32_t probe_successes = 0;
        uint32_t probes_in_flight = 0;
    };

    ef_status_t lookup_or_create_locked(const std::string& scope, ScopeState** out,
                                        ef_reliability_error_t* error);
    void emit_transition(const ScopeState& scope_state, uint32_t reason, uint32_t prev_state,
                         uint64_t now_ns);

    ef_reliability_engine_config_t config_;
    mutable std::mutex mutex_;
    std::map<std::string, ScopeState> scopes_;
};

ef_status_t decide_fallback(const ef_fallback_policy_t* policy,
                            const ef_fallback_candidate_t* candidates, uint32_t count,
                            const ef_fallback_context_t* context,
                            ef_fallback_decision_t* out, ef_reliability_error_t* error);
ef_status_t decide_fallback_recovery(const ef_fallback_policy_t* policy,
                                     uint32_t current_selected_index, uint32_t preferred_eligible,
                                     uint64_t eligible_since_ns, uint64_t now_ns,
                                     ef_fallback_recovery_decision_t* out,
                                     ef_reliability_error_t* error);
ef_status_t evaluate_adaptive(const ef_adaptive_policy_t* policy,
                              const ef_adaptive_snapshot_t* snapshot,
                              const ef_adaptive_state_t* state, ef_adaptive_decision_t* out,
                              ef_reliability_error_t* error);
ef_status_t publish_attempt(const ef_reliability_attempt_event_t* event,
                            ef_reliability_error_t* error);

}  // namespace edgeflow::reliability
