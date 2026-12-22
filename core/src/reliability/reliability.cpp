#include "reliability/reliability.h"

#include "telemetry/telemetry_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <set>

namespace edgeflow::reliability {

namespace {

void copy_token(char* dest, size_t capacity, const char* src) {
    if (capacity == 0) return;
    std::snprintf(dest, capacity, "%s", src == nullptr ? "" : src);
}

bool in_range(uint32_t value, uint32_t lo, uint32_t hi) { return value >= lo && value <= hi; }

bool valid_status(ef_status_t status) { return status >= EF_OK && status <= EF_BUSY; }

uint32_t cleanup_owner_for(uint32_t operation) {
    switch (operation) {
        case EF_OPERATION_BOUNDARY_MODEL_IMPORT:
        case EF_OPERATION_BOUNDARY_APP_LIFECYCLE:
            return EF_RECOVERY_OWNER_M1_MODEL;
        case EF_OPERATION_BOUNDARY_MODEL_VERIFY:
            return EF_RECOVERY_OWNER_M2_TRUST;
        case EF_OPERATION_BOUNDARY_RESOLVE_MODEL:
            return EF_RECOVERY_OWNER_M3_RUNTIME;
        case EF_OPERATION_BOUNDARY_RESOLVE_PREDICTOR:
            return EF_RECOVERY_OWNER_M8_CONTRACT_PREDICTOR;
        case EF_OPERATION_BOUNDARY_SESSION_LOAD:
        case EF_OPERATION_BOUNDARY_RESOURCE_RESERVE:
        case EF_OPERATION_BOUNDARY_EXECUTE:
        case EF_OPERATION_BOUNDARY_OUTPUT_TRANSFER:
        case EF_OPERATION_BOUNDARY_CLEANUP:
            return EF_RECOVERY_OWNER_M4_SESSION;
        case EF_OPERATION_BOUNDARY_QUEUE_ADMISSION:
            return EF_RECOVERY_OWNER_M5_SCHEDULER;
        case EF_OPERATION_BOUNDARY_GRAPH_NODE:
        case EF_OPERATION_BOUNDARY_GRAPH_MERGE:
            return EF_RECOVERY_OWNER_M6_PIPELINE;
        case EF_OPERATION_BOUNDARY_EXPORT:
            return EF_RECOVERY_OWNER_M7_TELEMETRY;
        default:
            return EF_RECOVERY_OWNER_UNKNOWN;
    }
}

uint32_t telemetry_reason_for_class(uint32_t failure_class, uint32_t fallback_reason) {
    switch (failure_class) {
        case EF_FAILURE_CLASS_CANCELLATION: return EF_TELEMETRY_REASON_CANCELLED;
        case EF_FAILURE_CLASS_TIMEOUT: return EF_TELEMETRY_REASON_DEADLINE_EXPIRED;
        case EF_FAILURE_CLASS_RESOURCE: return EF_TELEMETRY_REASON_RESOURCE_UNAVAILABLE;
        case EF_FAILURE_CLASS_TRANSIENT: return EF_TELEMETRY_REASON_QUEUE_FULL;
        case EF_FAILURE_CLASS_POLICY: return EF_TELEMETRY_REASON_ADMISSION_REJECTED;
        case EF_FAILURE_CLASS_PERMANENT: return EF_TELEMETRY_REASON_INTERNAL_ERROR;
        case EF_FAILURE_CLASS_RUNTIME: return EF_TELEMETRY_REASON_INTERNAL_ERROR;
        case EF_FAILURE_CLASS_TRUST: return EF_TELEMETRY_REASON_INTERNAL_ERROR;
        case EF_FAILURE_CLASS_GRAPH: return EF_TELEMETRY_REASON_UPSTREAM_FAILED;
        case EF_FAILURE_CLASS_LIFECYCLE: return EF_TELEMETRY_REASON_INTERNAL_ERROR;
        case EF_FAILURE_CLASS_CAPABILITY_UNKNOWN: return EF_TELEMETRY_REASON_ESTIMATE_UNKNOWN;
        case EF_FAILURE_CLASS_FATAL_INVARIANT: return EF_TELEMETRY_REASON_INTERNAL_ERROR;
        case EF_FAILURE_CLASS_UNKNOWN: return EF_TELEMETRY_REASON_UNKNOWN;
        default: return fallback_reason;
    }
}

uint32_t map_status_class(ef_status_t status, uint32_t flags) {
    if ((flags & EF_FAILURE_CTX_FLAG_FATAL_INVARIANT) != 0) return EF_FAILURE_CLASS_FATAL_INVARIANT;
    if ((flags & EF_FAILURE_CTX_FLAG_UNKNOWN_CAPABILITY) != 0) return EF_FAILURE_CLASS_CAPABILITY_UNKNOWN;
    if ((flags & EF_FAILURE_CTX_FLAG_POLICY_DENIED) != 0) return EF_FAILURE_CLASS_POLICY;
    if ((flags & EF_FAILURE_CTX_FLAG_QUARANTINE_CONFLICT) != 0) return EF_FAILURE_CLASS_LIFECYCLE;
    switch (status) {
        case EF_INVALID_ARGUMENT:
        case EF_NOT_FOUND:
        case EF_PINNED:
        case EF_CONFLICT:
            return EF_FAILURE_CLASS_PERMANENT;
        case EF_NOT_SUPPORTED:
            return EF_FAILURE_CLASS_PERMANENT;
        case EF_INVALID_STATE:
        case EF_INVALID_HANDLE:
            return EF_FAILURE_CLASS_LIFECYCLE;
        case EF_RESOURCE_EXHAUSTED:
        case EF_QUOTA:
        case EF_OUT_OF_MEMORY:
            return EF_FAILURE_CLASS_RESOURCE;
        case EF_CANCELLED:
            return EF_FAILURE_CLASS_CANCELLATION;
        case EF_TIMEOUT:
            return EF_FAILURE_CLASS_TIMEOUT;
        case EF_RUNTIME_ERROR:
            return EF_FAILURE_CLASS_RUNTIME;
        case EF_INTERNAL_ERROR:
        case EF_BUSY:
            return status == EF_BUSY ? EF_FAILURE_CLASS_TRANSIENT : EF_FAILURE_CLASS_PERMANENT;
        case EF_STALE:
            return EF_FAILURE_CLASS_PERMANENT;
        case EF_INTEGRITY:
        case EF_UNTRUSTED:
        case EF_ARCHIVE_REJECTED:
            return EF_FAILURE_CLASS_TRUST;
        default:
            return EF_FAILURE_CLASS_UNKNOWN;
    }
}

bool class_retryable_potential(uint32_t failure_class) {
    switch (failure_class) {
        case EF_FAILURE_CLASS_TRANSIENT:
        case EF_FAILURE_CLASS_TIMEOUT:
        case EF_FAILURE_CLASS_RESOURCE:
        case EF_FAILURE_CLASS_RUNTIME:
            return true;
        default:
            return false;
    }
}

void fill_failure_cause(const ef_failure_context_t* context, ef_failure_info_t* out) {
    out->safe_native_code = context != nullptr ? context->native_code : 0;
    out->safe_native_category[0] = '\0';
    if (context != nullptr && context->native_category[0] != '\0') {
        if (valid_token(context->native_category, 32)) {
            copy_token(out->safe_native_category, sizeof out->safe_native_category,
                       context->native_category);
        } else {
            out->flags |= 1u; /* unsafe native category pruned, never echoed */
        }
    }
}

uint64_t compute_backoff(const ef_retry_policy_t& policy, uint32_t attempts_done) {
    if (policy.initial_backoff_ns == 0) return 0;
    uint64_t backoff = policy.initial_backoff_ns;
    const uint32_t shifts = attempts_done > 1 ? attempts_done - 1 : 0;
    for (uint32_t i = 0; i < shifts && backoff < policy.max_backoff_ns; ++i) {
        if (backoff > policy.max_backoff_ns / 2) {
            backoff = policy.max_backoff_ns;
            break;
        }
        backoff *= 2;
    }
    if (backoff > policy.max_backoff_ns) backoff = policy.max_backoff_ns;
    return backoff;
}

bool validate_retry_policy(const ef_retry_policy_t* policy, ef_reliability_error_t* error) {
    if (policy == nullptr || policy->struct_size != sizeof(*policy) ||
        policy->struct_version != EF_RETRY_POLICY_VERSION) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_STRUCT, "policy",
                    "retry policy struct size/version invalid") == EF_OK;
    }
    if (policy->flags != 0 || policy->policy_version == 0 ||
        !in_range(policy->max_attempts, 1, EF_RELIABILITY_MAX_ATTEMPTS) ||
        policy->jitter_policy != 1 || policy->allow_compensatable_retry > 1 ||
        policy->max_backoff_ns < policy->initial_backoff_ns ||
        policy->max_backoff_ns > (1ull << 40)) {
        fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_POLICY, "policy",
             "retry policy fields are invalid or out of bounds");
        return false;
    }
    return true;
}

bool validate_fallback_policy(const ef_fallback_policy_t* policy, ef_reliability_error_t* error) {
    if (policy == nullptr || policy->struct_size != sizeof(*policy) ||
        policy->struct_version != EF_FALLBACK_POLICY_VERSION) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_STRUCT, "policy",
                    "fallback policy struct size/version invalid") == EF_OK;
    }
    const uint32_t all_steps = (1u << EF_FALLBACK_STEP_ALTERNATIVE_MODEL) - 1u;
    if (policy->flags != 0 || policy->policy_version == 0 || policy->allow_fallback > 1 ||
        policy->allow_semantic_change > 1 || policy->allow_quality_reduction > 1 ||
        (policy->allowed_step_mask & ~all_steps) != 0 || policy->min_quality_rank > 100 ||
        policy->recovery_dwell_ns == 0 || policy->recovery_dwell_ns > (1ull << 40)) {
        fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_POLICY, "policy",
             "fallback policy fields are invalid or out of bounds");
        return false;
    }
    return true;
}

}  // namespace

void clear_error(ef_reliability_error_t* error) {
    if (error == nullptr) return;
    std::memset(error, 0, sizeof *error);
    error->struct_size = sizeof *error;
    error->struct_version = EF_RELIABILITY_ERROR_VERSION;
}

ef_status_t fail(ef_reliability_error_t* error, ef_status_t status, uint32_t code,
                 const char* field, const char* message) {
    if (error != nullptr) {
        clear_error(error);
        error->status = status;
        error->code = code;
        if (field != nullptr) copy_token(error->field, sizeof error->field, field);
        if (message != nullptr) copy_token(error->message, sizeof error->message, message);
    }
    return status;
}

bool valid_token(const char* text, size_t max_len) {
    if (text == nullptr) return false;
    const size_t len = std::strlen(text);
    if (len == 0 || len > max_len) return false;
    for (size_t i = 0; i < len; ++i) {
        const char c = text[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' ||
                        c == ':' || c == '+';
        if (!ok) return false;
    }
    return true;
}

bool valid_digest(const char* text) {
    if (text == nullptr || std::strlen(text) != EF_MODEL_DIGEST_HEX) return false;
    for (size_t i = 0; i < EF_MODEL_DIGEST_HEX; ++i) {
        const char c = text[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

ef_status_t classify_failure(ef_status_t status, const ef_failure_context_t* context,
                             ef_failure_info_t* out, ef_reliability_error_t* error) {
    clear_error(error);
    if (out == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_STRUCT, "info",
                    "failure info output is null");
    }
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_FAILURE_INFO_VERSION;
    if (status == EF_OK) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_ENUM, "status",
                    "failure status must be an error code");
    }
    ef_failure_context_t default_context{};
    if (context == nullptr) {
        default_context.struct_size = sizeof default_context;
        default_context.struct_version = EF_FAILURE_CONTEXT_VERSION;
        context = &default_context;
    }
    if (context->struct_size != sizeof(*context) ||
        context->struct_version != EF_FAILURE_CONTEXT_VERSION) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_STRUCT, "context",
                    "failure context struct size/version invalid");
    }
    if (!in_range(context->operation, EF_OPERATION_BOUNDARY_UNKNOWN,
                  EF_OPERATION_BOUNDARY_CLEANUP) ||
        !in_range(context->idempotency, EF_IDEMPOTENCY_UNKNOWN,
                  EF_IDEMPOTENCY_NON_RETRYABLE) ||
        context->side_effects_possible > 1 ||
        (context->flags & ~EF_FAILURE_CTX_FLAG_ALLOW_MASK) != 0) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_ENUM, "context",
                    "failure context fields are invalid");
    }
    out->status = status;
    out->stable_code = context->stable_code;
    out->idempotency = context->idempotency;
    out->operation = context->operation;
    out->side_effects_possible = context->side_effects_possible;
    out->cleanup_owner = cleanup_owner_for(context->operation);
    out->failure_class = map_status_class(status, context->flags);
    fill_failure_cause(context, out);
    if (out->failure_class == EF_FAILURE_CLASS_FATAL_INVARIANT) {
        out->flags |= 2u;
        out->retryable = 0;
        out->recovery_hint = EF_RECOVERY_HINT_SURFACE_TO_CALLER;
        out->user_action = EF_USER_ACTION_SURFACE_FATAL;
        out->telemetry_reason = EF_TELEMETRY_REASON_INTERNAL_ERROR;
        return EF_OK;
    }
    bool potential = class_retryable_potential(out->failure_class) &&
                     status != EF_QUOTA && status != EF_OUT_OF_MEMORY;
    out->retryable = (potential && out->idempotency == EF_IDEMPOTENCY_IDEMPOTENT) ? 1u : 0u;
    out->telemetry_reason =
        telemetry_reason_for_class(out->failure_class, EF_TELEMETRY_REASON_UNKNOWN);
    switch (out->failure_class) {
        case EF_FAILURE_CLASS_TRANSIENT:
            out->recovery_hint = EF_RECOVERY_HINT_SAFE_RETRY;
            out->user_action = EF_USER_ACTION_RETRY_LATER;
            break;
        case EF_FAILURE_CLASS_TIMEOUT:
            out->recovery_hint = EF_RECOVERY_HINT_SAFE_RETRY;
            out->user_action = EF_USER_ACTION_RETRY_LATER;
            break;
        case EF_FAILURE_CLASS_RESOURCE:
            out->recovery_hint = out->retryable ? EF_RECOVERY_HINT_SAFE_RETRY
                                                : EF_RECOVERY_HINT_FIX_CONFIGURATION;
            out->user_action = out->retryable ? EF_USER_ACTION_RETRY_LATER
                                              : EF_USER_ACTION_CONFIGURE_POLICY;
            break;
        case EF_FAILURE_CLASS_RUNTIME:
            out->recovery_hint = out->retryable ? EF_RECOVERY_HINT_SAFE_RETRY
                                                : EF_RECOVERY_HINT_QUARANTINE_SCOPE;
            out->user_action = out->retryable ? EF_USER_ACTION_RETRY_LATER
                                              : EF_USER_ACTION_CONTACT_SUPPORT;
            break;
        case EF_FAILURE_CLASS_CANCELLATION:
            out->recovery_hint = EF_RECOVERY_HINT_NONE;
            out->user_action = EF_USER_ACTION_NONE;
            break;
        case EF_FAILURE_CLASS_CAPABILITY_UNKNOWN:
            out->recovery_hint = EF_RECOVERY_HINT_PROBE_CAPABILITY;
            out->user_action = EF_USER_ACTION_UPDATE_MODEL_OR_RUNTIME;
            break;
        case EF_FAILURE_CLASS_POLICY:
            out->recovery_hint = EF_RECOVERY_HINT_FIX_CONFIGURATION;
            out->user_action = EF_USER_ACTION_CONFIGURE_POLICY;
            break;
        case EF_FAILURE_CLASS_TRUST:
            out->recovery_hint = EF_RECOVERY_HINT_FIX_CONFIGURATION;
            out->user_action = EF_USER_ACTION_UPDATE_MODEL_OR_RUNTIME;
            break;
        case EF_FAILURE_CLASS_LIFECYCLE:
            out->recovery_hint = EF_RECOVERY_HINT_RECREATE_SESSION;
            out->user_action = EF_USER_ACTION_RETRY_LATER;
            if ((context->flags & EF_FAILURE_CTX_FLAG_QUARANTINE_CONFLICT) != 0) {
                out->recovery_hint = EF_RECOVERY_HINT_QUARANTINE_SCOPE;
            }
            break;
        case EF_FAILURE_CLASS_GRAPH:
            out->recovery_hint = EF_RECOVERY_HINT_SURFACE_TO_CALLER;
            out->user_action = EF_USER_ACTION_FIX_INPUT;
            break;
        case EF_FAILURE_CLASS_PERMANENT:
        default:
            if (status == EF_NOT_FOUND || status == EF_STALE || status == EF_PINNED) {
                out->recovery_hint = EF_RECOVERY_HINT_RE_RESOLVE;
                out->user_action = EF_USER_ACTION_UPDATE_MODEL_OR_RUNTIME;
            } else if (status == EF_INVALID_ARGUMENT) {
                out->recovery_hint = EF_RECOVERY_HINT_SURFACE_TO_CALLER;
                out->user_action = EF_USER_ACTION_FIX_INPUT;
            } else {
                out->recovery_hint = EF_RECOVERY_HINT_SURFACE_TO_CALLER;
                out->user_action = EF_USER_ACTION_CONTACT_SUPPORT;
            }
            break;
    }
    if (out->idempotency == EF_IDEMPOTENCY_COMPENSATABLE) {
        out->recovery_hint = EF_RECOVERY_HINT_SURFACE_TO_CALLER;
    }
    if (out->idempotency == EF_IDEMPOTENCY_NON_RETRYABLE) out->retryable = 0;
    if (out->idempotency == EF_IDEMPOTENCY_UNKNOWN) out->retryable = 0;
    return EF_OK;
}

ef_status_t decide_retry(const ef_retry_policy_t* policy, const ef_failure_info_t* failure,
                         const ef_retry_state_t* state, ef_retry_decision_t* out,
                         ef_reliability_error_t* error) {
    clear_error(error);
    if (out == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_STRUCT, "decision",
                    "retry decision output is null");
    }
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_RETRY_DECISION_VERSION;
    if (!validate_retry_policy(policy, error)) return error != nullptr ? error->status : EF_INVALID_ARGUMENT;
    if (failure == nullptr || failure->struct_size != sizeof(*failure) ||
        failure->struct_version != EF_FAILURE_INFO_VERSION || state == nullptr ||
        state->struct_size != sizeof(*state) || state->struct_version != EF_RETRY_STATE_VERSION ||
        state->flags != 0 || state->attempts_done == 0 ||
        state->attempts_done > EF_RELIABILITY_MAX_ATTEMPTS || state->cancelled > 1 ||
        state->breaker_open > 1 ||
        !in_range(failure->failure_class, EF_FAILURE_CLASS_UNKNOWN,
                  EF_FAILURE_CLASS_FATAL_INVARIANT) ||
        !in_range(failure->idempotency, EF_IDEMPOTENCY_UNKNOWN,
                  EF_IDEMPOTENCY_NON_RETRYABLE)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_FIELD, "state",
                    "retry decision inputs are invalid");
    }
    out->cleanup_owner = failure->cleanup_owner;
    if (state->cancelled != 0) {
        out->action = EF_RETRY_ACTION_STOP_CANCELLED;
        out->reason = EF_RETRY_REASON_CANCELLED;
        return EF_OK;
    }
    if (state->breaker_open != 0) {
        out->action = EF_RETRY_ACTION_STOP_BREAKER_OPEN;
        out->reason = EF_RETRY_REASON_BREAKER_OPEN;
        return EF_OK;
    }
    if (state->policy_version != policy->policy_version) {
        out->action = EF_RETRY_ACTION_STOP_POLICY;
        out->reason = EF_RETRY_REASON_POLICY_INVALID;
        out->flags |= 2u;
        return EF_OK;
    }
    if (failure->failure_class == EF_FAILURE_CLASS_FATAL_INVARIANT) {
        out->action = EF_RETRY_ACTION_STOP_FATAL;
        out->reason = EF_RETRY_REASON_FATAL;
        return EF_OK;
    }
    if (failure->failure_class == EF_FAILURE_CLASS_UNKNOWN) {
        out->action = EF_RETRY_ACTION_STOP_UNKNOWN_FAILURE;
        out->reason = EF_RETRY_REASON_UNKNOWN_FAILURE;
        return EF_OK;
    }
    if (failure->idempotency == EF_IDEMPOTENCY_NON_RETRYABLE) {
        out->action = EF_RETRY_ACTION_STOP_NON_IDEMPOTENT;
        out->reason = EF_RETRY_REASON_NON_IDEMPOTENT;
        return EF_OK;
    }
    if (failure->idempotency == EF_IDEMPOTENCY_UNKNOWN) {
        out->action = EF_RETRY_ACTION_NO_RETRY;
        out->reason = EF_RETRY_REASON_SIDE_EFFECTS_UNCOMMITTED_UNKNOWN;
        return EF_OK;
    }
    bool compensation_required = false;
    if (failure->idempotency == EF_IDEMPOTENCY_COMPENSATABLE) {
        if (policy->allow_compensatable_retry == 0) {
            out->action = EF_RETRY_ACTION_NO_RETRY;
            out->reason = EF_RETRY_REASON_COMPENSATION_REQUIRED;
            return EF_OK;
        }
        compensation_required = true;
        out->flags |= 1u;
    } else if (failure->retryable == 0) {
        out->action = EF_RETRY_ACTION_NO_RETRY;
        out->reason = failure->failure_class == EF_FAILURE_CLASS_CANCELLATION
                          ? EF_RETRY_REASON_CANCELLED
                          : EF_RETRY_REASON_NOT_RETRYABLE_CLASS;
        return EF_OK;
    }
    if (state->attempts_done >= policy->max_attempts) {
        out->action = EF_RETRY_ACTION_STOP_ATTEMPT_BUDGET;
        out->reason = EF_RETRY_REASON_ATTEMPT_LIMIT;
        return EF_OK;
    }
    const uint64_t backoff = compute_backoff(*policy, state->attempts_done);
    if (policy->total_time_budget_ns > 0) {
        const uint64_t budget = policy->total_time_budget_ns;
        if (state->elapsed_ns >= budget || backoff > budget - state->elapsed_ns) {
            out->action = EF_RETRY_ACTION_STOP_DEADLINE;
            out->reason = EF_RETRY_REASON_DEADLINE;
            return EF_OK;
        }
    }
    if (compensation_required && failure->side_effects_possible != 0) {
        out->flags |= 1u;
    }
    out->action = EF_RETRY_ACTION_RETRY_AFTER;
    out->reason = EF_RETRY_REASON_ALLOWED;
    out->next_attempt = state->attempts_done + 1;
    out->backoff_ns = backoff;
    out->retry_at_offset_ns = state->elapsed_ns > std::numeric_limits<uint64_t>::max() - backoff
                                  ? std::numeric_limits<uint64_t>::max()
                                  : state->elapsed_ns + backoff;
    return EF_OK;
}

ef_status_t Engine::lookup_or_create_locked(const std::string& scope, ScopeState** out,
                                            ef_reliability_error_t* error) {
    auto it = scopes_.find(scope);
    if (it != scopes_.end()) {
        *out = &it->second;
        return EF_OK;
    }
    if (scopes_.size() >= config_.max_scopes) {
        return fail(error, EF_QUOTA, EF_RELIABILITY_ERR_SCOPE_LIMIT, "scope_key",
                    "circuit breaker scope limit reached");
    }
    auto inserted = scopes_.emplace(scope, ScopeState{});
    *out = &inserted.first->second;
    return EF_OK;
}

void Engine::emit_transition(const ScopeState& scope_state, uint32_t reason, uint32_t prev_state,
                             uint64_t now_ns) {
    if (!telemetry::enabled()) return;
    ef_telemetry_event_t event{};
    event.struct_size = sizeof event;
    event.struct_version = EF_TELEMETRY_EVENT_VERSION;
    event.event_code = EF_TELEMETRY_EVENT_ERROR;
    event.timestamp_monotonic_ns = now_ns;
    event.wall_clock_unix_ns = 0;
    event.status = scope_state.state == EF_BREAKER_STATE_OPEN ? EF_BUSY : EF_OK;
    event.reason_code = scope_state.state == EF_BREAKER_STATE_OPEN
                            ? EF_TELEMETRY_REASON_ADMISSION_REJECTED
                            : (scope_state.state == EF_BREAKER_STATE_HALF_OPEN
                                   ? EF_TELEMETRY_REASON_RESOURCE_UNAVAILABLE
                                   : EF_TELEMETRY_REASON_NONE);
    event.duration_ns = 0;
    event.resource_provenance = EF_TELEMETRY_PROVENANCE_UNKNOWN;
    event.backend_observed = EF_TELEMETRY_BACKEND_UNKNOWN;
    (void)reason;
    (void)prev_state;
    telemetry::record_event(event);
}

ef_status_t Engine::allow(const std::string& scope, uint64_t now_ns,
                          ef_breaker_decision_t* out, ef_reliability_error_t* error) {
    clear_error(error);
    if (out == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_STRUCT, "decision",
                    "breaker decision output is null");
    }
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_BREAKER_DECISION_VERSION;
    if (!valid_token(scope.c_str(), EF_RELIABILITY_SCOPE_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_SCOPE, "scope_key",
                    "breaker scope key is not an allowlisted token");
    }
    std::lock_guard<std::mutex> lock(mutex_);
    ScopeState* state = nullptr;
    ef_status_t status = lookup_or_create_locked(scope, &state, error);
    if (status != EF_OK) return status;
    if (state->has_last_time && now_ns < state->last_time_ns) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_TIME_INVALID, "now_ns",
                    "breaker time went backwards within scope");
    }
    state->last_time_ns = now_ns;
    state->has_last_time = true;
    const uint32_t prev_state = state->state;
    uint32_t reason = EF_BREAKER_REASON_CLOSED_ALLOW;
    uint32_t allowed = 0;
    uint32_t probe = 0;
    if (state->state == EF_BREAKER_STATE_OPEN) {
        if (now_ns >= state->cooldown_until_ns) {
            state->state = EF_BREAKER_STATE_HALF_OPEN;
            state->probe_successes = 0;
            state->probes_in_flight = 0;
            reason = EF_BREAKER_REASON_COOLDOWN_ELAPSED;
        } else {
            out->state = EF_BREAKER_STATE_OPEN;
            out->allowed = 0;
            out->transitioned = 0;
            out->reason = EF_BREAKER_REASON_OPEN_BLOCKED;
            out->failure_count = static_cast<uint32_t>(state->failure_times.size());
            out->cooldown_remaining_ns = state->cooldown_until_ns - now_ns;
            out->next_allowed_ns = state->cooldown_until_ns;
            return EF_OK;
        }
    }
    if (state->state == EF_BREAKER_STATE_HALF_OPEN) {
        if (state->probes_in_flight >= config_.half_open_probe_limit) {
            reason = EF_BREAKER_REASON_HALF_OPEN_PROBE_IN_FLIGHT;
            allowed = 0;
        } else {
            state->probes_in_flight++;
            allowed = 1;
            probe = 1;
            reason = reason == EF_BREAKER_REASON_COOLDOWN_ELAPSED
                         ? EF_BREAKER_REASON_COOLDOWN_ELAPSED
                         : EF_BREAKER_REASON_HALF_OPEN_PROBE;
        }
    } else if (state->state == EF_BREAKER_STATE_CLOSED) {
        allowed = 1;
        reason = EF_BREAKER_REASON_CLOSED_ALLOW;
    }
    const bool transitioned = prev_state != state->state;
    out->state = state->state;
    out->allowed = allowed;
    out->probe = probe;
    out->transitioned = transitioned ? 1u : 0u;
    out->reason = reason;
    out->failure_count = static_cast<uint32_t>(state->failure_times.size());
    out->cooldown_remaining_ns = 0;
    out->next_allowed_ns = 0;
    if (transitioned) emit_transition(*state, reason, prev_state, now_ns);
    return EF_OK;
}

ef_status_t Engine::record(const std::string& scope, uint32_t outcome, uint64_t now_ns,
                           ef_breaker_record_t* out, ef_reliability_error_t* error) {
    clear_error(error);
    if (out == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_STRUCT, "record",
                    "breaker record output is null");
    }
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_BREAKER_RECORD_VERSION;
    if (!valid_token(scope.c_str(), EF_RELIABILITY_SCOPE_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_SCOPE, "scope_key",
                    "breaker scope key is not an allowlisted token");
    }
    if (!in_range(outcome, EF_BREAKER_OUTCOME_SUCCESS, EF_BREAKER_OUTCOME_UNKNOWN)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_OUTCOME, "outcome",
                    "breaker outcome is invalid");
    }
    auto is_eligible_failure = [](uint32_t value) {
        return value == EF_BREAKER_OUTCOME_FAILURE_TRANSIENT ||
               value == EF_BREAKER_OUTCOME_FAILURE_PERMANENT ||
               value == EF_BREAKER_OUTCOME_TIMEOUT;
    };
    std::lock_guard<std::mutex> lock(mutex_);
    ScopeState* state = nullptr;
    ef_status_t status = lookup_or_create_locked(scope, &state, error);
    if (status != EF_OK) return status;
    if (state->has_last_time && now_ns < state->last_time_ns) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_TIME_INVALID, "now_ns",
                    "breaker time went backwards within scope");
    }
    state->last_time_ns = now_ns;
    state->has_last_time = true;
    const uint32_t prev_state = state->state;
    uint32_t reason = EF_BREAKER_REASON_OUTCOME_IGNORED;
    if (state->state == EF_BREAKER_STATE_OPEN) {
        reason = EF_BREAKER_REASON_OUTCOME_IGNORED;
    } else if (state->state == EF_BREAKER_STATE_HALF_OPEN) {
        if (state->probes_in_flight > 0) state->probes_in_flight--;
        if (outcome == EF_BREAKER_OUTCOME_SUCCESS) {
            state->probe_successes++;
            if (state->probe_successes >= config_.half_open_successes_required) {
                state->state = EF_BREAKER_STATE_CLOSED;
                state->failure_times.clear();
                state->probe_successes = 0;
                state->probes_in_flight = 0;
                state->cooldown_until_ns = 0;
                reason = EF_BREAKER_REASON_PROBE_SUCCEEDED;
            } else {
                reason = EF_BREAKER_REASON_PROBE_SUCCEEDED;
            }
        } else if (is_eligible_failure(outcome)) {
            state->state = EF_BREAKER_STATE_OPEN;
            state->opened_at_ns = now_ns;
            state->cooldown_until_ns = now_ns > std::numeric_limits<uint64_t>::max() -
                                                   config_.cooldown_ns
                                           ? std::numeric_limits<uint64_t>::max()
                                           : now_ns + config_.cooldown_ns;
            state->probe_successes = 0;
            state->probes_in_flight = 0;
            state->failure_times.clear();
            reason = EF_BREAKER_REASON_PROBE_FAILED;
        } else {
            reason = EF_BREAKER_REASON_OUTCOME_IGNORED;
        }
    } else { /* CLOSED */
        if (outcome == EF_BREAKER_OUTCOME_SUCCESS) {
            state->failure_times.clear();
            reason = EF_BREAKER_REASON_SUCCESS_RESET;
        } else if (is_eligible_failure(outcome)) {
            state->failure_times.push_back(now_ns);
            if (config_.failure_window_ns > 0) {
                while (!state->failure_times.empty() &&
                       state->failure_times.front() + config_.failure_window_ns < now_ns) {
                    state->failure_times.pop_front();
                }
            }
            if (state->failure_times.size() >= config_.failure_threshold) {
                state->state = EF_BREAKER_STATE_OPEN;
                state->opened_at_ns = now_ns;
                state->cooldown_until_ns = now_ns > std::numeric_limits<uint64_t>::max() -
                                                       config_.cooldown_ns
                                               ? std::numeric_limits<uint64_t>::max()
                                               : now_ns + config_.cooldown_ns;
                state->probe_successes = 0;
                state->probes_in_flight = 0;
                reason = EF_BREAKER_REASON_THRESHOLD_TRIPPED;
            } else {
                reason = EF_BREAKER_REASON_NONE;
            }
        } else {
            reason = EF_BREAKER_REASON_OUTCOME_IGNORED;
        }
    }
    const bool transitioned = prev_state != state->state;
    out->state = state->state;
    out->transitioned = transitioned ? 1u : 0u;
    out->reason = reason;
    out->failure_count = static_cast<uint32_t>(state->failure_times.size());
    out->probe_successes = state->probe_successes;
    out->cooldown_remaining_ns =
        state->state == EF_BREAKER_STATE_OPEN && state->cooldown_until_ns > now_ns
            ? state->cooldown_until_ns - now_ns
            : 0;
    if (transitioned) emit_transition(*state, reason, prev_state, now_ns);
    return EF_OK;
}

ef_status_t Engine::get(const std::string& scope, ef_breaker_info_t* out,
                        ef_reliability_error_t* error) const {
    clear_error(error);
    if (out == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_STRUCT, "info",
                    "breaker info output is null");
    }
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_BREAKER_INFO_VERSION;
    if (!valid_token(scope.c_str(), EF_RELIABILITY_SCOPE_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_SCOPE, "scope_key",
                    "breaker scope key is not an allowlisted token");
    }
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = scopes_.find(scope);
    if (it == scopes_.end()) {
        return fail(error, EF_NOT_FOUND, EF_RELIABILITY_ERR_SCOPE_NOT_FOUND, "scope_key",
                    "breaker scope has no recorded state");
    }
    const auto& state = it->second;
    out->state = state.state;
    out->failure_count = static_cast<uint32_t>(state.failure_times.size());
    out->probe_successes = state.probe_successes;
    out->probes_in_flight = state.probes_in_flight;
    out->opened_at_ns = state.opened_at_ns;
    out->cooldown_until_ns = state.cooldown_until_ns;
    out->policy_version = config_.policy_version;
    return EF_OK;
}

ef_status_t Engine::reset(const std::string& scope, uint64_t now_ns, ef_breaker_info_t* out,
                          ef_reliability_error_t* error) {
    clear_error(error);
    if (out == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_STRUCT, "info",
                    "breaker info output is null");
    }
    if (!valid_token(scope.c_str(), EF_RELIABILITY_SCOPE_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_SCOPE, "scope_key",
                    "breaker scope key is not an allowlisted token");
    }
    std::lock_guard<std::mutex> lock(mutex_);
    ScopeState* state = nullptr;
    ef_status_t status = lookup_or_create_locked(scope, &state, error);
    if (status != EF_OK) return status;
    if (state->has_last_time && now_ns < state->last_time_ns) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_TIME_INVALID, "now_ns",
                    "breaker time went backwards within scope");
    }
    state->state = EF_BREAKER_STATE_CLOSED;
    state->opened_at_ns = 0;
    state->cooldown_until_ns = 0;
    state->probe_successes = 0;
    state->probes_in_flight = 0;
    state->failure_times.clear();
    state->last_time_ns = now_ns;
    state->has_last_time = true;
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_BREAKER_INFO_VERSION;
    out->state = state->state;
    out->policy_version = config_.policy_version;
    return EF_OK;
}

ef_status_t decide_fallback(const ef_fallback_policy_t* policy,
                            const ef_fallback_candidate_t* candidates, uint32_t count,
                            const ef_fallback_context_t* context,
                            ef_fallback_decision_t* out, ef_reliability_error_t* error) {
    clear_error(error);
    if (out == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_STRUCT, "decision",
                    "fallback decision output is null");
    }
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_FALLBACK_DECISION_VERSION;
    if (!validate_fallback_policy(policy, error)) return error != nullptr ? error->status : EF_INVALID_ARGUMENT;
    if (candidates == nullptr || count == 0 || count > EF_RELIABILITY_MAX_LADDER) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_CANDIDATE_LIMIT, "candidates",
                    "fallback ladder must have 1..8 declared candidates");
    }
    if (context == nullptr || context->struct_size != sizeof(*context) ||
        context->struct_version != EF_FALLBACK_CONTEXT_VERSION || context->flags != 0 ||
        !in_range(context->trigger, EF_FALLBACK_TRIGGER_UNSUPPORTED,
                  EF_FALLBACK_TRIGGER_BREAKER_OPEN) ||
        !in_range(context->trigger_failure_class, EF_FAILURE_CLASS_UNKNOWN,
                  EF_FAILURE_CLASS_FATAL_INVARIANT)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_FIELD, "context",
                    "fallback trigger context is invalid");
    }
    std::set<std::string> step_ids;
    for (uint32_t i = 0; i < count; ++i) {
        const auto& c = candidates[i];
        if (c.struct_size != sizeof(c) || c.struct_version != EF_FALLBACK_CANDIDATE_VERSION ||
            c.flags != 0 || !valid_token(c.step_id, EF_RELIABILITY_STEP_ID_MAX) ||
            !in_range(c.step_kind, EF_FALLBACK_STEP_PREFERRED,
                      EF_FALLBACK_STEP_ALTERNATIVE_MODEL) ||
            !valid_token(c.model_id, EF_MODEL_ID_MAX) || c.model_version < 1 ||
            !valid_token(c.variant, EF_MODEL_VARIANT_MAX) ||
            !valid_digest(c.manifest_digest) ||
            !valid_token(c.runtime_id, EF_RUNTIME_ID_MAX) ||
            !valid_token(c.backend, EF_RUNTIME_BACKEND_MAX) ||
            !valid_token(c.precision, EF_RUNTIME_PRECISION_MAX + 16) ||
            c.compatible > EF_FALLBACK_COMPAT_INCOMPATIBLE ||
            c.trusted > 1 || c.contract_matches > 1 || c.available > 1 ||
            c.stale_snapshot > 1 || c.semantic_change > 1 || c.quality_rank > 100) {
            return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_CANDIDATE,
                        "candidates", "fallback candidate descriptor is invalid");
        }
        if (i == 0 && c.step_kind != EF_FALLBACK_STEP_PREFERRED) {
            return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_CANDIDATE,
                        "candidates", "first ladder candidate must be the preferred step");
        }
        if (i > 0 && c.step_kind == EF_FALLBACK_STEP_PREFERRED) {
            return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_CANDIDATE,
                        "candidates", "preferred step is only allowed at ladder index 0");
        }
        if (!step_ids.insert(c.step_id).second) {
            return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_CANDIDATE,
                        "step_id", "duplicate fallback step id");
        }
    }
    out->trigger = context->trigger;
    out->trigger_status = context->trigger_status;
    out->trigger_failure_class = context->trigger_failure_class;
    auto reject = [&](uint32_t index, uint32_t reason) {
        if (out->rejected_count < EF_RELIABILITY_MAX_LADDER) {
            out->rejected_indices[out->rejected_count] = index;
            out->rejected_reasons[out->rejected_count] = reason;
            out->rejected_count++;
        }
    };
    for (uint32_t i = 0; i < count; ++i) {
        const auto& c = candidates[i];
        uint32_t reject_reason = EF_FALLBACK_REASON_NONE;
        if (i > 0 && policy->allow_fallback == 0) {
            reject_reason = EF_FALLBACK_REASON_FALLBACK_NOT_ALLOWED;
        } else if (c.stale_snapshot != 0) {
            reject_reason = EF_FALLBACK_REASON_STALE_SNAPSHOT;
        } else if (c.trusted != 1) {
            reject_reason = EF_FALLBACK_REASON_UNTRUSTED;
        } else if (c.contract_matches != 1) {
            reject_reason = EF_FALLBACK_REASON_CONTRACT_MISMATCH;
        } else if (c.compatible == EF_FALLBACK_COMPAT_UNKNOWN) {
            reject_reason = EF_FALLBACK_REASON_UNKNOWN_CAPABILITY;
        } else if (c.compatible == EF_FALLBACK_COMPAT_INCOMPATIBLE) {
            reject_reason = EF_FALLBACK_REASON_INCOMPATIBLE;
        } else if (c.available != 1) {
            reject_reason = EF_FALLBACK_REASON_UNAVAILABLE;
        } else if (c.quality_rank < policy->min_quality_rank) {
            reject_reason = EF_FALLBACK_REASON_QUALITY_BELOW_POLICY;
        } else if (i > 0 && policy->allowed_step_mask != 0 &&
                   (policy->allowed_step_mask & (1u << c.step_kind)) == 0) {
            reject_reason = EF_FALLBACK_REASON_STEP_NOT_ALLOWED;
        } else if ((c.step_kind == EF_FALLBACK_STEP_LOWER_PRECISION ||
                    c.step_kind == EF_FALLBACK_STEP_LOWER_QUALITY ||
                    c.step_kind == EF_FALLBACK_STEP_ALTERNATIVE_MODEL) &&
                   c.semantic_change != 1) {
            reject_reason = EF_FALLBACK_REASON_SEMANTIC_FLAG_REQUIRED;
        } else if (c.semantic_change != 0 && policy->allow_semantic_change == 0) {
            reject_reason = EF_FALLBACK_REASON_FORBIDDEN_DOWNGRADE;
        } else if ((c.step_kind == EF_FALLBACK_STEP_LOWER_PRECISION ||
                    c.step_kind == EF_FALLBACK_STEP_LOWER_QUALITY) &&
                   policy->allow_quality_reduction == 0) {
            reject_reason = EF_FALLBACK_REASON_FORBIDDEN_DOWNGRADE;
        }
        if (reject_reason != EF_FALLBACK_REASON_NONE) {
            reject(i, reject_reason);
            continue;
        }
        out->selected = 1;
        out->selected_index = i;
        out->reason = i == 0 ? EF_FALLBACK_REASON_SELECTED_PREFERRED
                             : EF_FALLBACK_REASON_SELECTED_FALLBACK;
        copy_token(out->step_id, sizeof out->step_id, c.step_id);
        out->step_kind = c.step_kind;
        copy_token(out->model_id, sizeof out->model_id, c.model_id);
        out->model_version = c.model_version;
        copy_token(out->variant, sizeof out->variant, c.variant);
        copy_token(out->manifest_digest, sizeof out->manifest_digest, c.manifest_digest);
        copy_token(out->runtime_id, sizeof out->runtime_id, c.runtime_id);
        copy_token(out->backend, sizeof out->backend, c.backend);
        copy_token(out->precision, sizeof out->precision, c.precision);
        out->semantic_change = c.semantic_change;
        out->quality_rank = c.quality_rank;
        out->flags = (i > 0 ? 1u : 0u) | (c.semantic_change != 0 ? 2u : 0u);
        return EF_OK;
    }
    out->selected = 0;
    out->reason = out->rejected_count == 1 ? out->rejected_reasons[0]
                                           : EF_FALLBACK_REASON_NO_CANDIDATE;
    return EF_OK;
}

ef_status_t decide_fallback_recovery(const ef_fallback_policy_t* policy,
                                     uint32_t current_selected_index, uint32_t preferred_eligible,
                                     uint64_t eligible_since_ns, uint64_t now_ns,
                                     ef_fallback_recovery_decision_t* out,
                                     ef_reliability_error_t* error) {
    clear_error(error);
    if (out == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_STRUCT, "decision",
                    "fallback recovery decision output is null");
    }
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_FALLBACK_RECOVERY_DECISION_VERSION;
    if (!validate_fallback_policy(policy, error)) return error != nullptr ? error->status : EF_INVALID_ARGUMENT;
    if (current_selected_index >= EF_RELIABILITY_MAX_LADDER || preferred_eligible > 1) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_FIELD, "decision",
                    "fallback recovery arguments invalid");
    }
    if (current_selected_index == 0) {
        out->restore_preferred = 0;
        out->keep_current = 1;
        out->reason = EF_FALLBACK_RECOVERY_ALREADY_PREFERRED;
        return EF_OK;
    }
    if (preferred_eligible == 0) {
        out->restore_preferred = 0;
        out->keep_current = 1;
        out->reason = EF_FALLBACK_RECOVERY_PREFERRED_NOT_ELIGIBLE;
        return EF_OK;
    }
    if (now_ns < eligible_since_ns) {
        out->restore_preferred = 0;
        out->keep_current = 1;
        out->reason = EF_FALLBACK_RECOVERY_TIME_INVALID;
        return EF_OK;
    }
    const uint64_t elapsed = now_ns - eligible_since_ns;
    if (elapsed < policy->recovery_dwell_ns) {
        out->restore_preferred = 0;
        out->keep_current = 1;
        out->reason = EF_FALLBACK_RECOVERY_DWELL_PENDING;
        out->dwell_remaining_ns = policy->recovery_dwell_ns - elapsed;
        return EF_OK;
    }
    out->restore_preferred = 1;
    out->keep_current = 0;
    out->reason = EF_FALLBACK_RECOVERY_RESTORED;
    return EF_OK;
}

namespace {

bool fresh_signal(const ef_adaptive_signal_t& signal, const ef_adaptive_policy_t& policy) {
    return signal.value != 0 && signal.source != EF_ADAPTIVE_SOURCE_UNKNOWN &&
           signal.confidence >= policy.min_signal_confidence &&
           signal.freshness == EF_ADAPTIVE_FRESHNESS_FRESH &&
           signal.age_ns <= policy.signal_max_age_ns;
}

bool stale_signal(const ef_adaptive_signal_t& signal, const ef_adaptive_policy_t& policy) {
    return signal.freshness == EF_ADAPTIVE_FRESHNESS_STALE ||
           signal.age_ns > policy.signal_max_age_ns;
}

uint32_t background_for_level(const ef_adaptive_policy_t& policy, uint32_t level) {
    if (level == 0) return policy.max_background_concurrency;
    if (level == 1) return policy.reduced_background_concurrency;
    return 0;
}

}  // namespace

ef_status_t evaluate_adaptive(const ef_adaptive_policy_t* policy,
                              const ef_adaptive_snapshot_t* snapshot,
                              const ef_adaptive_state_t* state, ef_adaptive_decision_t* out,
                              ef_reliability_error_t* error) {
    clear_error(error);
    if (out == nullptr) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_STRUCT, "decision",
                    "adaptive decision output is null");
    }
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->struct_version = EF_ADAPTIVE_DECISION_VERSION;
    if (policy == nullptr || policy->struct_size != sizeof(*policy) ||
        policy->struct_version != EF_ADAPTIVE_POLICY_VERSION) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_STRUCT, "policy",
                    "adaptive policy struct size/version invalid");
    }
    if (policy->flags != 0 || policy->policy_version == 0 ||
        !in_range(policy->max_background_concurrency, 2, 8) ||
        policy->reduced_background_concurrency == 0 ||
        policy->reduced_background_concurrency >= policy->max_background_concurrency ||
        policy->allow_defer_best_effort > 1 || policy->min_signal_confidence > 100 ||
        policy->signal_max_age_ns == 0 || policy->serious_dwell_ns == 0 ||
        policy->critical_dwell_ns == 0 || policy->recovery_dwell_ns == 0 ||
        policy->serious_dwell_ns > (1ull << 40) || policy->critical_dwell_ns > (1ull << 40) ||
        policy->recovery_dwell_ns > (1ull << 40)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_POLICY, "policy",
                    "adaptive policy fields are invalid or out of bounds");
    }
    if (snapshot == nullptr || snapshot->struct_size != sizeof(*snapshot) ||
        snapshot->struct_version != EF_ADAPTIVE_SNAPSHOT_VERSION || snapshot->flags != 0 ||
        snapshot->workload_class > 3 || snapshot->window_ns == 0 ||
        snapshot->thermal.value > EF_ADAPTIVE_THERMAL_SHUTDOWN ||
        snapshot->queue_latency.value > EF_ADAPTIVE_LATENCY_HIGH ||
        snapshot->admission_pressure.value > EF_ADAPTIVE_PRESSURE_HIGH ||
        snapshot->memory_pressure.value > EF_ADAPTIVE_MEMORY_CRITICAL) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_FIELD, "snapshot",
                    "adaptive signal snapshot is invalid");
    }
    const ef_adaptive_signal_t* signals[] = {&snapshot->thermal, &snapshot->queue_latency,
                                             &snapshot->admission_pressure,
                                             &snapshot->memory_pressure};
    for (const auto* signal : signals) {
        if (signal->source > EF_ADAPTIVE_SOURCE_DERIVED || signal->confidence > 100 ||
            signal->freshness > EF_ADAPTIVE_FRESHNESS_STALE) {
            return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_ENUM, "signals",
                        "adaptive signal provenance/freshness is invalid");
        }
    }
    if (state == nullptr || state->struct_size != sizeof(*state) ||
        state->struct_version != EF_ADAPTIVE_STATE_VERSION || state->flags != 0 ||
        state->level > 2 || state->pending_level > 2 || state->pending_since_valid > 1) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_FIELD, "state",
                    "adaptive state is invalid");
    }
    if (state->policy_version != policy->policy_version) {
        return fail(error, EF_STALE, EF_RELIABILITY_ERR_POLICY_VERSION_STALE, "state",
                    "adaptive state policy_version does not match policy");
    }
    out->policy_version = policy->policy_version;
    out->current_level = state->level;
    out->proposed_level = state->level;
    out->background_concurrency = background_for_level(*policy, state->level);
    out->defer_best_effort = state->level == 2 ? 1u : 0u;
    out->next_state = *state;
    out->next_state.struct_size = sizeof out->next_state;
    out->next_state.struct_version = EF_ADAPTIVE_STATE_VERSION;
    out->next_state.policy_version = policy->policy_version;

    auto fill_flags = [&](bool any_unknown, bool any_stale, bool conflict) {
        uint32_t flags = 0;
        if (any_unknown) flags |= EF_ADAPTIVE_FLAG_SIGNAL_UNKNOWN;
        if (any_stale) flags |= EF_ADAPTIVE_FLAG_SIGNAL_STALE;
        if (conflict) flags |= EF_ADAPTIVE_FLAG_SIGNAL_CONFLICT;
        if (flags != 0) flags |= EF_ADAPTIVE_FLAG_CONSERVATIVE_HOLD;
        out->flags = flags;
    };

    const uint64_t now = snapshot->timestamp_monotonic_ns;
    if (state->last_snapshot_ns != 0 && now < state->last_snapshot_ns) {
        fill_flags(false, false, false);
        out->flags |= EF_ADAPTIVE_FLAG_CONSERVATIVE_HOLD;
        out->action = EF_ADAPTIVE_ACTION_HOLD;
        out->reason = EF_ADAPTIVE_REASON_TIME_REGRESSION;
        out->background_concurrency = background_for_level(*policy, state->level);
        out->next_state = *state;
        return EF_OK;
    }

    bool any_unknown = false;
    bool any_stale = false;
    for (const auto* signal : signals) {
        if (!fresh_signal(*signal, *policy)) {
            if (stale_signal(*signal, *policy)) {
                any_stale = true;
            } else {
                any_unknown = true;
            }
        }
    }
    const bool thermal_fresh = fresh_signal(snapshot->thermal, *policy);
    const bool latency_fresh = fresh_signal(snapshot->queue_latency, *policy);
    const bool pressure_fresh = fresh_signal(snapshot->admission_pressure, *policy);
    const bool memory_fresh = fresh_signal(snapshot->memory_pressure, *policy);
    const bool severe = (thermal_fresh && snapshot->thermal.value >= EF_ADAPTIVE_THERMAL_CRITICAL) ||
                        (memory_fresh && snapshot->memory_pressure.value == EF_ADAPTIVE_MEMORY_CRITICAL) ||
                        (pressure_fresh && snapshot->admission_pressure.value == EF_ADAPTIVE_PRESSURE_HIGH);
    const bool high = (thermal_fresh && snapshot->thermal.value == EF_ADAPTIVE_THERMAL_SERIOUS) ||
                      (latency_fresh && snapshot->queue_latency.value >= EF_ADAPTIVE_LATENCY_ELEVATED) ||
                      (pressure_fresh && snapshot->admission_pressure.value == EF_ADAPTIVE_PRESSURE_MODERATE) ||
                      (memory_fresh && snapshot->memory_pressure.value == EF_ADAPTIVE_MEMORY_WARNING);
    const bool any_nominal = (thermal_fresh && snapshot->thermal.value == EF_ADAPTIVE_THERMAL_NOMINAL) ||
                             (latency_fresh && snapshot->queue_latency.value == EF_ADAPTIVE_LATENCY_LOW) ||
                             (pressure_fresh && snapshot->admission_pressure.value == EF_ADAPTIVE_PRESSURE_LOW) ||
                             (memory_fresh && snapshot->memory_pressure.value == EF_ADAPTIVE_MEMORY_NOMINAL);
    const bool conflict = any_nominal && (severe || high);
    uint32_t target = severe ? 2u : (high ? 1u : 0u);
    uint32_t primary_reason = EF_ADAPTIVE_REASON_NOMINAL;
    if (severe) {
        if (thermal_fresh && snapshot->thermal.value >= EF_ADAPTIVE_THERMAL_CRITICAL)
            primary_reason = EF_ADAPTIVE_REASON_THERMAL_CRITICAL;
        else if (memory_fresh && snapshot->memory_pressure.value == EF_ADAPTIVE_MEMORY_CRITICAL)
            primary_reason = EF_ADAPTIVE_REASON_MEMORY_PRESSURE;
        else
            primary_reason = EF_ADAPTIVE_REASON_HIGH_LOAD;
    } else if (high) {
        if (thermal_fresh && snapshot->thermal.value == EF_ADAPTIVE_THERMAL_SERIOUS)
            primary_reason = EF_ADAPTIVE_REASON_THERMAL_SERIOUS;
        else if (memory_fresh && snapshot->memory_pressure.value == EF_ADAPTIVE_MEMORY_WARNING)
            primary_reason = EF_ADAPTIVE_REASON_MEMORY_PRESSURE;
        else
            primary_reason = EF_ADAPTIVE_REASON_HIGH_LOAD;
    }
    if (conflict) primary_reason = EF_ADAPTIVE_REASON_SIGNAL_CONFLICT;
    if (target == 2 && policy->allow_defer_best_effort == 0) {
        target = 1;
        if (primary_reason == EF_ADAPTIVE_REASON_NOMINAL)
            primary_reason = EF_ADAPTIVE_REASON_DEFER_NOT_ALLOWED;
    }
    fill_flags(any_unknown, any_stale, conflict);
    out->next_state.last_snapshot_ns = now;
    out->next_state.sequence = state->sequence + 1;

    if (target > state->level) {
        uint32_t desired = state->level + 1;
        if (desired > target) desired = target;
        const uint64_t need = desired >= 2 ? policy->critical_dwell_ns : policy->serious_dwell_ns;
        uint64_t start = 0;
        if (!state->pending_since_valid || state->pending_level != desired) {
            start = now;
            out->next_state.pending_since_valid = 1;
            out->next_state.pending_level = desired;
            out->next_state.pending_since_ns = now;
        } else {
            start = state->pending_since_ns;
        }
        const uint64_t elapsed = now >= start ? now - start : 0;
        if (elapsed >= need) {
            out->next_state.level = desired;
            out->next_state.level_since_ns = now;
            out->next_state.pending_level = 0;
            out->next_state.pending_since_valid = 0;
            out->next_state.pending_since_ns = 0;
            out->action = EF_ADAPTIVE_ACTION_PROPOSE_DOWNSHIFT;
            out->proposed_level = desired;
            out->background_concurrency = background_for_level(*policy, desired);
            out->defer_best_effort = desired == 2 ? 1u : 0u;
            out->transitioned = 1;
            out->reason = primary_reason;
            out->dwell_remaining_ns = 0;
        } else {
            out->action = EF_ADAPTIVE_ACTION_DWELL_PENDING;
            out->reason = EF_ADAPTIVE_REASON_DWELL_PENDING;
            out->dwell_remaining_ns = need - elapsed;
            out->flags |= EF_ADAPTIVE_FLAG_CONSERVATIVE_HOLD;
        }
        return EF_OK;
    }
    if (target == state->level) {
        out->next_state.pending_level = 0;
        out->next_state.pending_since_valid = 0;
        out->next_state.pending_since_ns = 0;
        out->background_concurrency = background_for_level(*policy, state->level);
        out->defer_best_effort = state->level == 2 ? 1u : 0u;
        if (state->level > 0) {
            out->action = EF_ADAPTIVE_ACTION_HOLD;
            out->reason = EF_ADAPTIVE_REASON_STAY_DEGRADED;
        } else {
            out->action = EF_ADAPTIVE_ACTION_NONE;
            if (any_stale) out->reason = EF_ADAPTIVE_REASON_SIGNAL_STALE;
            else if (any_unknown) out->reason = EF_ADAPTIVE_REASON_SIGNAL_UNKNOWN;
            else out->reason = EF_ADAPTIVE_REASON_NOMINAL;
        }
        if (any_unknown || any_stale || conflict) out->flags |= EF_ADAPTIVE_FLAG_CONSERVATIVE_HOLD;
        return EF_OK;
    }
    /* target < state.level: recovery upshift, conservative under unknown/stale. */
    out->next_state.pending_level = 0;
    out->next_state.pending_since_valid = 0;
    out->next_state.pending_since_ns = 0;
    if (any_unknown || any_stale) {
        out->action = EF_ADAPTIVE_ACTION_HOLD;
        out->reason = EF_ADAPTIVE_REASON_UNKNOWN_BLOCKS_UPSHIFT;
        out->flags |= EF_ADAPTIVE_FLAG_CONSERVATIVE_HOLD;
        out->dwell_remaining_ns = policy->recovery_dwell_ns;
        return EF_OK;
    }
    const uint32_t desired = state->level - 1;
    uint64_t start = 0;
    if (!state->pending_since_valid || state->pending_level != desired) {
        start = now;
        out->next_state.pending_since_valid = 1;
        out->next_state.pending_level = desired;
        out->next_state.pending_since_ns = now;
    } else {
        start = state->pending_since_ns;
    }
    const uint64_t elapsed = now >= start ? now - start : 0;
    if (elapsed >= policy->recovery_dwell_ns) {
        out->next_state.level = desired;
        out->next_state.level_since_ns = now;
        out->next_state.pending_level = 0;
        out->next_state.pending_since_valid = 0;
        out->next_state.pending_since_ns = 0;
        out->action = EF_ADAPTIVE_ACTION_PROPOSE_UPSHIFT;
        out->proposed_level = desired;
        out->background_concurrency = background_for_level(*policy, desired);
        out->defer_best_effort = desired == 2 ? 1u : 0u;
        out->transitioned = 1;
        out->reason = EF_ADAPTIVE_REASON_RECOVERY_DWELL_MET;
        out->dwell_remaining_ns = 0;
    } else {
        out->action = EF_ADAPTIVE_ACTION_DWELL_PENDING;
        out->reason = EF_ADAPTIVE_REASON_RECOVERY_DWELL_PENDING;
        out->dwell_remaining_ns = policy->recovery_dwell_ns - elapsed;
    }
    return EF_OK;
}

ef_status_t publish_attempt(const ef_reliability_attempt_event_t* event,
                            ef_reliability_error_t* error) {
    clear_error(error);
    if (event == nullptr || event->struct_size != sizeof(*event) ||
        event->struct_version != EF_RELIABILITY_ATTEMPT_EVENT_VERSION || event->flags != 0) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_STRUCT, "event",
                    "reliability attempt event struct is invalid");
    }
    if (!in_range(event->kind, 1, 3) || event->attempts_done > EF_RELIABILITY_MAX_ATTEMPTS ||
        !valid_status(event->status) ||
        !in_range(event->failure_class, EF_FAILURE_CLASS_UNKNOWN,
                  EF_FAILURE_CLASS_FATAL_INVARIANT)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_INVALID_ENUM, "event",
                    "reliability attempt event fields are invalid");
    }
    if (event->model_digest[0] != '\0' && !valid_digest(event->model_digest)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_PRIVACY, "model_digest",
                    "model digest must be empty or 64 lowercase hex");
    }
    if (event->runtime_id[0] != '\0' && !valid_token(event->runtime_id, EF_RUNTIME_ID_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_PRIVACY, "runtime_id",
                    "runtime token is not privacy-allowlisted");
    }
    if (event->runtime_build[0] != '\0' && !valid_token(event->runtime_build, EF_RUNTIME_BUILD_MAX)) {
        return fail(error, EF_INVALID_ARGUMENT, EF_RELIABILITY_ERR_PRIVACY, "runtime_build",
                    "runtime build token is not privacy-allowlisted");
    }
    if (!telemetry::enabled()) return EF_OK;
    ef_telemetry_event_t tel{};
    tel.struct_size = sizeof tel;
    tel.struct_version = EF_TELEMETRY_EVENT_VERSION;
    tel.event_code = EF_TELEMETRY_EVENT_ERROR;
    tel.flags = 0;
    tel.status = event->status;
    uint32_t reason = telemetry_reason_for_class(event->failure_class, EF_TELEMETRY_REASON_UNKNOWN);
    if (event->kind == 3) reason = EF_TELEMETRY_REASON_SESSION_QUARANTINED;
    if (event->kind == 2 && event->reason == EF_BREAKER_REASON_OPEN_BLOCKED) {
        reason = EF_TELEMETRY_REASON_ADMISSION_REJECTED;
    }
    if (event->kind == 1 && event->action == EF_RETRY_ACTION_STOP_CANCELLED) {
        reason = EF_TELEMETRY_REASON_CANCELLED;
    }
    tel.reason_code = reason;
    tel.run_id = event->run_id;
    tel.trace_id = event->trace_id;
    tel.span_id = event->span_id;
    tel.parent_span_id = event->parent_span_id;
    tel.node_id = event->node_id;
    tel.task_id = event->task_id;
    tel.session_id = event->session_id;
    tel.duration_ns = event->duration_ns;
    copy_token(tel.model_digest, sizeof tel.model_digest, event->model_digest);
    copy_token(tel.runtime_id, sizeof tel.runtime_id, event->runtime_id);
    copy_token(tel.runtime_build, sizeof tel.runtime_build, event->runtime_build);
    tel.resource_provenance = EF_TELEMETRY_PROVENANCE_UNKNOWN;
    tel.backend_observed = EF_TELEMETRY_BACKEND_UNKNOWN;
    telemetry::record_event(tel);
    return EF_OK;
}

}  // namespace edgeflow::reliability
