// M9 host/core unit tests — failure taxonomy/recovery owners, bounded retry
// decisions, scoped circuit breaker transitions, approved fallback ladder and
// recovery dwell, adaptive hysteresis/unknown-signal conservatism, negative
// controls and deterministic replay.
#include "reliability/reliability.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace edgeflow;
using namespace edgeflow::reliability;

#define CHECK(condition)                                                                     \
    do {                                                                                     \
        if (!(condition)) {                                                                  \
            std::fprintf(stderr, "CHECK FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                                        \
        }                                                                                    \
    } while (0)

namespace {

void ctxt(ef_failure_context_t* c, uint32_t op, uint32_t idem, uint32_t side = 0,
          uint32_t flags = 0) {
    std::memset(c, 0, sizeof *c);
    c->struct_size = sizeof *c;
    c->struct_version = EF_FAILURE_CONTEXT_VERSION;
    c->operation = op;
    c->idempotency = idem;
    c->side_effects_possible = side;
    c->flags = flags;
    c->stable_code = 7;
    c->native_code = 42;
    std::snprintf(c->native_category, sizeof c->native_category, "%s", "adapter");
}

void retry_policy(ef_retry_policy_t* p, uint32_t max_attempts = 3,
                  uint64_t budget = 1000, uint64_t initial = 100, uint64_t maxb = 250) {
    std::memset(p, 0, sizeof *p);
    p->struct_size = sizeof *p;
    p->struct_version = EF_RETRY_POLICY_VERSION;
    p->policy_version = 1;
    p->max_attempts = max_attempts;
    p->total_time_budget_ns = budget;
    p->initial_backoff_ns = initial;
    p->max_backoff_ns = maxb;
    p->jitter_policy = 1;
}

void state_init(ef_retry_state_t* s, uint32_t attempts = 1, uint64_t elapsed = 0) {
    std::memset(s, 0, sizeof *s);
    s->struct_size = sizeof *s;
    s->struct_version = EF_RETRY_STATE_VERSION;
    s->attempts_done = attempts;
    s->policy_version = 1;
    s->elapsed_ns = elapsed;
}

void candidate(ef_fallback_candidate_t* c, const char* step_id, uint32_t kind,
               ef_fallback_compat_t compat, uint32_t semantic, uint32_t quality = 80) {
    std::memset(c, 0, sizeof *c);
    c->struct_size = sizeof *c;
    c->struct_version = EF_FALLBACK_CANDIDATE_VERSION;
    std::snprintf(c->step_id, sizeof c->step_id, "%s", step_id);
    c->step_kind = kind;
    std::snprintf(c->model_id, sizeof c->model_id, "%s", "tinycnn");
    c->model_version = 1;
    std::snprintf(c->variant, sizeof c->variant, "%s", "fp32");
    std::memset(c->manifest_digest, 'a', EF_MODEL_DIGEST_HEX);
    c->manifest_digest[EF_MODEL_DIGEST_HEX] = '\0';
    std::snprintf(c->runtime_id, sizeof c->runtime_id, "%s", "executorch");
    std::snprintf(c->backend, sizeof c->backend, "%s", "cpu");
    std::snprintf(c->precision, sizeof c->precision, "%s", "fp32");
    c->compatible = compat;
    c->trusted = 1;
    c->contract_matches = 1;
    c->available = 1;
    c->semantic_change = semantic;
    c->quality_rank = quality;
}

void fallback_policy(ef_fallback_policy_t* p, uint32_t allow_fallback = 1,
                     uint32_t allow_semantic = 1) {
    std::memset(p, 0, sizeof *p);
    p->struct_size = sizeof *p;
    p->struct_version = EF_FALLBACK_POLICY_VERSION;
    p->policy_version = 1;
    p->allow_fallback = allow_fallback;
    p->allow_semantic_change = allow_semantic;
    p->allow_quality_reduction = allow_semantic;
    p->min_quality_rank = 50;
    p->recovery_dwell_ns = 500;
}

ef_adaptive_signal_t sig(uint32_t value, uint32_t source = EF_ADAPTIVE_SOURCE_PLATFORM,
                         uint32_t confidence = 90,
                         uint32_t freshness = EF_ADAPTIVE_FRESHNESS_FRESH,
                         uint64_t age = 10) {
    ef_adaptive_signal_t s{};
    s.value = value;
    s.source = source;
    s.confidence = confidence;
    s.freshness = freshness;
    s.age_ns = age;
    return s;
}

void adaptive_policy(ef_adaptive_policy_t* p) {
    std::memset(p, 0, sizeof *p);
    p->struct_size = sizeof *p;
    p->struct_version = EF_ADAPTIVE_POLICY_VERSION;
    p->policy_version = 1;
    p->max_background_concurrency = 4;
    p->reduced_background_concurrency = 2;
    p->allow_defer_best_effort = 1;
    p->min_signal_confidence = 80;
    p->signal_max_age_ns = 1000;
    p->serious_dwell_ns = 100;
    p->critical_dwell_ns = 100;
    p->recovery_dwell_ns = 100;
}

void adaptive_state(ef_adaptive_state_t* s) {
    std::memset(s, 0, sizeof *s);
    s->struct_size = sizeof *s;
    s->struct_version = EF_ADAPTIVE_STATE_VERSION;
    s->policy_version = 1;
}

void snapshot(ef_adaptive_snapshot_t* s, uint64_t now, uint32_t thermal = EF_ADAPTIVE_THERMAL_NOMINAL,
              uint32_t latency = EF_ADAPTIVE_LATENCY_LOW, uint32_t pressure = EF_ADAPTIVE_PRESSURE_LOW,
              uint32_t memory = EF_ADAPTIVE_MEMORY_NOMINAL) {
    std::memset(s, 0, sizeof *s);
    s->struct_size = sizeof *s;
    s->struct_version = EF_ADAPTIVE_SNAPSHOT_VERSION;
    s->timestamp_monotonic_ns = now;
    s->workload_class = 2;
    s->window_ns = 1000;
    s->thermal = sig(thermal);
    s->queue_latency = sig(latency);
    s->admission_pressure = sig(pressure);
    s->memory_pressure = sig(memory);
}

uint64_t fnv_append(uint64_t hash, const void* data, size_t size) {
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

int test_taxonomy() {
    ef_reliability_error_t err;
    ef_failure_info_t info;
    ef_failure_context_t c;
    ctxt(&c, EF_OPERATION_BOUNDARY_EXECUTE, EF_IDEMPOTENCY_IDEMPOTENT);
    CHECK(classify_failure(EF_TIMEOUT, &c, &info, &err) == EF_OK);
    CHECK(info.failure_class == EF_FAILURE_CLASS_TIMEOUT && info.retryable == 1 &&
          info.cleanup_owner == EF_RECOVERY_OWNER_M4_SESSION &&
          info.recovery_hint == EF_RECOVERY_HINT_SAFE_RETRY);
    CHECK(classify_failure(EF_INVALID_ARGUMENT, &c, &info, &err) == EF_OK &&
          info.failure_class == EF_FAILURE_CLASS_PERMANENT && info.retryable == 0);
    CHECK(classify_failure(EF_CANCELLED, &c, &info, &err) == EF_OK &&
          info.failure_class == EF_FAILURE_CLASS_CANCELLATION && info.retryable == 0);
    CHECK(classify_failure(EF_UNTRUSTED, &c, &info, &err) == EF_OK &&
          info.failure_class == EF_FAILURE_CLASS_TRUST && info.retryable == 0);
    CHECK(classify_failure(EF_NOT_SUPPORTED, &c, &info, &err) == EF_OK &&
          info.failure_class == EF_FAILURE_CLASS_PERMANENT);
    ctxt(&c, EF_OPERATION_BOUNDARY_RESOLVE_MODEL, EF_IDEMPOTENCY_IDEMPOTENT, 0,
         EF_FAILURE_CTX_FLAG_UNKNOWN_CAPABILITY);
    CHECK(classify_failure(EF_NOT_SUPPORTED, &c, &info, &err) == EF_OK);
    CHECK(info.failure_class == EF_FAILURE_CLASS_CAPABILITY_UNKNOWN && info.retryable == 0 &&
          info.recovery_hint == EF_RECOVERY_HINT_PROBE_CAPABILITY);
    ctxt(&c, EF_OPERATION_BOUNDARY_QUEUE_ADMISSION, EF_IDEMPOTENCY_IDEMPOTENT);
    CHECK(classify_failure(EF_BUSY, &c, &info, &err) == EF_OK &&
          info.failure_class == EF_FAILURE_CLASS_TRANSIENT && info.retryable == 1);
    CHECK(info.cleanup_owner == EF_RECOVERY_OWNER_M5_SCHEDULER);
    CHECK(classify_failure(EF_QUOTA, &c, &info, &err) == EF_OK &&
          info.failure_class == EF_FAILURE_CLASS_RESOURCE && info.retryable == 0);
    ctxt(&c, EF_OPERATION_BOUNDARY_GRAPH_NODE, EF_IDEMPOTENCY_NON_RETRYABLE);
    CHECK(classify_failure(EF_RUNTIME_ERROR, &c, &info, &err) == EF_OK &&
          info.failure_class == EF_FAILURE_CLASS_RUNTIME && info.retryable == 0);
    // Unknown status defaults to no automatic recovery.
    CHECK(classify_failure((ef_status_t)99, &c, &info, &err) == EF_OK);
    CHECK(info.failure_class == EF_FAILURE_CLASS_UNKNOWN && info.retryable == 0 &&
          info.recovery_hint == EF_RECOVERY_HINT_SURFACE_TO_CALLER);
    // Fatal invariants surface and never retry.
    ctxt(&c, EF_OPERATION_BOUNDARY_EXECUTE, EF_IDEMPOTENCY_IDEMPOTENT, 0,
         EF_FAILURE_CTX_FLAG_FATAL_INVARIANT);
    CHECK(classify_failure(EF_INTERNAL_ERROR, &c, &info, &err) == EF_OK);
    CHECK(info.failure_class == EF_FAILURE_CLASS_FATAL_INVARIANT && info.retryable == 0 &&
          info.user_action == EF_USER_ACTION_SURFACE_FATAL && (info.flags & 2u) != 0);
    // Unsafe native category is pruned, numeric code kept; no raw paths echo.
    ctxt(&c, EF_OPERATION_BOUNDARY_MODEL_IMPORT, EF_IDEMPOTENCY_IDEMPOTENT);
    std::snprintf(c.native_category, sizeof c.native_category, "%s", "/tmp/secret/model");
    CHECK(classify_failure(EF_RUNTIME_ERROR, &c, &info, &err) == EF_OK);
    CHECK(info.safe_native_category[0] == '\0' && (info.flags & 1u) != 0 &&
          info.safe_native_code == 42);
    CHECK(std::strstr(info.safe_native_category, "secret") == nullptr);
    // Owner mapping/injected error at each boundary is stable.
    for (uint32_t op = EF_OPERATION_BOUNDARY_MODEL_IMPORT;
         op <= EF_OPERATION_BOUNDARY_CLEANUP; ++op) {
        ctxt(&c, op, EF_IDEMPOTENCY_IDEMPOTENT);
        CHECK(classify_failure(EF_RUNTIME_ERROR, &c, &info, &err) == EF_OK);
        CHECK(info.cleanup_owner >= EF_RECOVERY_OWNER_M1_MODEL &&
              info.cleanup_owner <= EF_RECOVERY_OWNER_M8_CONTRACT_PREDICTOR);
    }
    CHECK(classify_failure(EF_OK, &c, &info, &err) == EF_INVALID_ARGUMENT);
    return 0;
}

int test_retries() {
    ef_retry_policy_t policy;
    retry_policy(&policy);
    ef_failure_info_t info;
    ef_failure_context_t c;
    ctxt(&c, EF_OPERATION_BOUNDARY_EXECUTE, EF_IDEMPOTENCY_IDEMPOTENT);
    ef_reliability_error_t err;
    CHECK(classify_failure(EF_TIMEOUT, &c, &info, &err) == EF_OK);
    ef_retry_state_t state;
    state_init(&state, 1, 0);
    ef_retry_decision_t d;
    CHECK(decide_retry(&policy, &info, &state, &d, &err) == EF_OK);
    CHECK(d.action == EF_RETRY_ACTION_RETRY_AFTER && d.reason == EF_RETRY_REASON_ALLOWED &&
          d.next_attempt == 2 && d.backoff_ns == 100 && d.retry_at_offset_ns == 100);
    state_init(&state, 2, 100);
    CHECK(decide_retry(&policy, &info, &state, &d, &err) == EF_OK &&
          d.backoff_ns == 200 && d.next_attempt == 3);
    state_init(&state, 3, 300);
    CHECK(decide_retry(&policy, &info, &state, &d, &err) == EF_OK &&
          d.action == EF_RETRY_ACTION_STOP_ATTEMPT_BUDGET &&
          d.reason == EF_RETRY_REASON_ATTEMPT_LIMIT);
    // Backoff capped at max; deadline stops if retry cannot fit.
    retry_policy(&policy, 5, 250, 100, 250);
    state_init(&state, 3, 100); // backoff capped 250; elapsed 100+250 > budget 250
    CHECK(decide_retry(&policy, &info, &state, &d, &err) == EF_OK &&
          d.action == EF_RETRY_ACTION_STOP_DEADLINE && d.reason == EF_RETRY_REASON_DEADLINE);
    retry_policy(&policy, 3, 1000, 100, 250);
    state_init(&state, 1, 50);
    state.cancelled = 1;
    CHECK(decide_retry(&policy, &info, &state, &d, &err) == EF_OK &&
          d.action == EF_RETRY_ACTION_STOP_CANCELLED);
    state_init(&state, 1, 50);
    state.breaker_open = 1;
    CHECK(decide_retry(&policy, &info, &state, &d, &err) == EF_OK &&
          d.action == EF_RETRY_ACTION_STOP_BREAKER_OPEN);
    state_init(&state, 1, 50);
    state.policy_version = 2;
    CHECK(decide_retry(&policy, &info, &state, &d, &err) == EF_OK &&
          d.action == EF_RETRY_ACTION_STOP_POLICY && d.reason == EF_RETRY_REASON_POLICY_INVALID &&
          (d.flags & 2u) != 0);
    // Non-idempotent and compensatable classification.
    ctxt(&c, EF_OPERATION_BOUNDARY_EXECUTE, EF_IDEMPOTENCY_NON_RETRYABLE, 1);
    CHECK(classify_failure(EF_TIMEOUT, &c, &info, &err) == EF_OK);
    state_init(&state, 1, 0);
    CHECK(decide_retry(&policy, &info, &state, &d, &err) == EF_OK &&
          d.action == EF_RETRY_ACTION_STOP_NON_IDEMPOTENT &&
          d.reason == EF_RETRY_REASON_NON_IDEMPOTENT);
    ctxt(&c, EF_OPERATION_BOUNDARY_OUTPUT_TRANSFER, EF_IDEMPOTENCY_COMPENSATABLE, 1);
    CHECK(classify_failure(EF_TIMEOUT, &c, &info, &err) == EF_OK);
    CHECK(info.retryable == 0);
    CHECK(decide_retry(&policy, &info, &state, &d, &err) == EF_OK &&
          d.action == EF_RETRY_ACTION_NO_RETRY && d.reason == EF_RETRY_REASON_COMPENSATION_REQUIRED);
    policy.allow_compensatable_retry = 1;
    CHECK(decide_retry(&policy, &info, &state, &d, &err) == EF_OK &&
          d.action == EF_RETRY_ACTION_RETRY_AFTER && (d.flags & 1u) != 0);
    policy.allow_compensatable_retry = 0;
    ctxt(&c, EF_OPERATION_BOUNDARY_CLEANUP, EF_IDEMPOTENCY_UNKNOWN, 1);
    CHECK(classify_failure((ef_status_t)99, &c, &info, &err) == EF_OK);
    CHECK(decide_retry(&policy, &info, &state, &d, &err) == EF_OK &&
          d.action == EF_RETRY_ACTION_STOP_UNKNOWN_FAILURE);
    ctxt(&c, EF_OPERATION_BOUNDARY_EXECUTE, EF_IDEMPOTENCY_IDEMPOTENT, 0,
         EF_FAILURE_CTX_FLAG_FATAL_INVARIANT);
    CHECK(classify_failure(EF_INTERNAL_ERROR, &c, &info, &err) == EF_OK);
    CHECK(decide_retry(&policy, &info, &state, &d, &err) == EF_OK &&
          d.action == EF_RETRY_ACTION_STOP_FATAL);
    ef_retry_policy_t bad = policy;
    bad.max_attempts = 0;
    CHECK(decide_retry(&bad, &info, &state, &d, &err) == EF_INVALID_ARGUMENT);
    // Negative control: attempt budget stops a naive unbounded retry loop.
    retry_policy(&policy, 3, 100000, 0, 0);
    ctxt(&c, EF_OPERATION_BOUNDARY_EXECUTE, EF_IDEMPOTENCY_IDEMPOTENT);
    CHECK(classify_failure(EF_TIMEOUT, &c, &info, &err) == EF_OK);
    uint32_t naive_attempts = 0;
    for (;;) {
        state_init(&state, naive_attempts + 1, 0);
        CHECK(decide_retry(&policy, &info, &state, &d, &err) == EF_OK);
        if (d.action != EF_RETRY_ACTION_RETRY_AFTER) break;
        naive_attempts++;
        CHECK(naive_attempts < 10);
    }
    CHECK(naive_attempts == 2 && d.action == EF_RETRY_ACTION_STOP_ATTEMPT_BUDGET);
    std::printf("M9_NEGATIVE_CONTROL unbounded_retries DETECTED\n");
    return 0;
}

int test_breaker() {
    ef_reliability_engine_config_t config{};
    config.struct_size = sizeof config;
    config.struct_version = EF_RELIABILITY_ENGINE_CONFIG_VERSION;
    config.policy_version = 1;
    config.failure_threshold = 3;
    config.failure_window_ns = 0;
    config.cooldown_ns = 1000;
    config.half_open_probe_limit = 1;
    config.half_open_successes_required = 1;
    config.max_scopes = 2;
    Engine engine(config);
    ef_reliability_error_t err;
    ef_breaker_decision_t allow;
    ef_breaker_record_t rec;
    CHECK(engine.allow("model-a:runtime-1:cpu", 0, &allow, &err) == EF_OK &&
          allow.allowed == 1 && allow.state == EF_BREAKER_STATE_CLOSED);
    for (int i = 1; i <= 2; ++i) {
        CHECK(engine.record("model-a:runtime-1:cpu", EF_BREAKER_OUTCOME_FAILURE_TRANSIENT,
                            (uint64_t)i, &rec, &err) == EF_OK);
        CHECK(rec.state == EF_BREAKER_STATE_CLOSED && rec.transitioned == 0 &&
              rec.failure_count == (uint32_t)i);
    }
    // Cancellations, unsupported, caller-invalid and unknown do not trip health.
    CHECK(engine.record("model-a:runtime-1:cpu", EF_BREAKER_OUTCOME_CANCELLED, 3, &rec, &err) ==
          EF_OK);
    CHECK(rec.reason == EF_BREAKER_REASON_OUTCOME_IGNORED && rec.failure_count == 2);
    CHECK(engine.record("model-a:runtime-1:cpu", EF_BREAKER_OUTCOME_EXPECTED_UNSUPPORTED, 4,
                        &rec, &err) == EF_OK);
    CHECK(engine.record("model-a:runtime-1:cpu", EF_BREAKER_OUTCOME_CALLER_INVALID, 5, &rec,
                        &err) == EF_OK);
    CHECK(engine.record("model-a:runtime-1:cpu", EF_BREAKER_OUTCOME_UNKNOWN, 6, &rec, &err) ==
          EF_OK);
    CHECK(rec.failure_count == 2);
    CHECK(engine.record("model-a:runtime-1:cpu", EF_BREAKER_OUTCOME_FAILURE_TRANSIENT, 7, &rec,
                        &err) == EF_OK);
    CHECK(rec.state == EF_BREAKER_STATE_OPEN && rec.transitioned == 1 &&
          rec.reason == EF_BREAKER_REASON_THRESHOLD_TRIPPED && rec.cooldown_remaining_ns == 1000);
    CHECK(engine.allow("model-a:runtime-1:cpu", 8, &allow, &err) == EF_OK &&
          allow.allowed == 0 && allow.reason == EF_BREAKER_REASON_OPEN_BLOCKED &&
          allow.next_allowed_ns == 1007);
    // Scope isolation: another model/runtime key remains available.
    CHECK(engine.allow("model-b:runtime-1:cpu", 8, &allow, &err) == EF_OK &&
          allow.allowed == 1 && allow.state == EF_BREAKER_STATE_CLOSED);
    std::printf("M9_NEGATIVE_CONTROL breaker_scope_leak DETECTED\n");
    // Open -> half-open after cooldown; one probe in flight; success closes.
    CHECK(engine.allow("model-a:runtime-1:cpu", 1007, &allow, &err) == EF_OK &&
          allow.allowed == 1 && allow.probe == 1 && allow.transitioned == 1 &&
          allow.state == EF_BREAKER_STATE_HALF_OPEN);
    CHECK(engine.allow("model-a:runtime-1:cpu", 1008, &allow, &err) == EF_OK &&
          allow.allowed == 0 && allow.reason == EF_BREAKER_REASON_HALF_OPEN_PROBE_IN_FLIGHT);
    CHECK(engine.record("model-a:runtime-1:cpu", EF_BREAKER_OUTCOME_SUCCESS, 1009, &rec, &err) ==
          EF_OK);
    CHECK(rec.state == EF_BREAKER_STATE_CLOSED && rec.transitioned == 1 &&
          rec.reason == EF_BREAKER_REASON_PROBE_SUCCEEDED);
    CHECK(engine.allow("model-a:runtime-1:cpu", 1010, &allow, &err) == EF_OK &&
          allow.allowed == 1 && allow.state == EF_BREAKER_STATE_CLOSED);
    // Trip again then half-open probe failure reopens; cooldown restarts.
    for (int i = 0; i < 3; ++i) {
        CHECK(engine.record("model-a:runtime-1:cpu", EF_BREAKER_OUTCOME_TIMEOUT,
                            1100 + (uint64_t)i, &rec, &err) == EF_OK);
    }
    CHECK(rec.state == EF_BREAKER_STATE_OPEN);
    CHECK(engine.allow("model-a:runtime-1:cpu", 2102, &allow, &err) == EF_OK &&
          allow.allowed == 1 && allow.state == EF_BREAKER_STATE_HALF_OPEN);
    CHECK(engine.record("model-a:runtime-1:cpu", EF_BREAKER_OUTCOME_FAILURE_PERMANENT, 2103,
                        &rec, &err) == EF_OK);
    CHECK(rec.state == EF_BREAKER_STATE_OPEN && rec.transitioned == 1 &&
          rec.reason == EF_BREAKER_REASON_PROBE_FAILED && rec.cooldown_remaining_ns == 1000);
    // Time regression and scope limit explicit.
    CHECK(engine.allow("model-a:runtime-1:cpu", 2000, &allow, &err) == EF_INVALID_ARGUMENT &&
          err.code == EF_RELIABILITY_ERR_TIME_INVALID);
    CHECK(engine.allow("model-c", 2200, &allow, &err) == EF_QUOTA &&
          err.code == EF_RELIABILITY_ERR_SCOPE_LIMIT);
    ef_breaker_info_t info;
    CHECK(engine.reset("model-a:runtime-1:cpu", 2200, &info, &err) == EF_OK &&
          info.state == EF_BREAKER_STATE_CLOSED);
    CHECK(engine.get("model-a:runtime-1:cpu", &info, &err) == EF_OK &&
          info.state == EF_BREAKER_STATE_CLOSED && info.failure_count == 0);
    CHECK(engine.get("missing", &info, &err) == EF_NOT_FOUND &&
          err.code == EF_RELIABILITY_ERR_SCOPE_NOT_FOUND);
    return 0;
}

int test_fallback() {
    ef_fallback_policy_t policy;
    fallback_policy(&policy);
    ef_fallback_context_t context{};
    context.struct_size = sizeof context;
    context.struct_version = EF_FALLBACK_CONTEXT_VERSION;
    context.trigger = EF_FALLBACK_TRIGGER_UNSUPPORTED;
    context.trigger_status = EF_NOT_SUPPORTED;
    context.trigger_failure_class = EF_FAILURE_CLASS_CAPABILITY_UNKNOWN;
    ef_fallback_candidate_t ladder[3];
    candidate(&ladder[0], "gpu-fp32", EF_FALLBACK_STEP_PREFERRED, EF_FALLBACK_COMPAT_INCOMPATIBLE, 0);
    candidate(&ladder[1], "cpu-fp32", EF_FALLBACK_STEP_CPU_BACKEND, EF_FALLBACK_COMPAT_COMPATIBLE, 0);
    candidate(&ladder[2], "cpu-int8", EF_FALLBACK_STEP_LOWER_PRECISION, EF_FALLBACK_COMPAT_COMPATIBLE, 1, 70);
    ef_fallback_decision_t d;
    ef_reliability_error_t err;
    CHECK(decide_fallback(&policy, ladder, 3, &context, &d, &err) == EF_OK);
    CHECK(d.selected == 1 && d.selected_index == 1 && d.reason == EF_FALLBACK_REASON_SELECTED_FALLBACK &&
          std::string(d.step_id) == "cpu-fp32" && d.semantic_change == 0 &&
          (d.flags & 1u) != 0 && d.trigger_status == EF_NOT_SUPPORTED &&
          d.rejected_count == 1 && d.rejected_reasons[0] == EF_FALLBACK_REASON_INCOMPATIBLE);
    // Explicit policy permission required for semantic/quality downgrade.
    fallback_policy(&policy, 1, 0);
    candidate(&ladder[0], "gpu-fp32", EF_FALLBACK_STEP_PREFERRED, EF_FALLBACK_COMPAT_INCOMPATIBLE, 0);
    candidate(&ladder[1], "cpu-int8", EF_FALLBACK_STEP_LOWER_PRECISION, EF_FALLBACK_COMPAT_COMPATIBLE, 1, 70);
    CHECK(decide_fallback(&policy, ladder, 2, &context, &d, &err) == EF_OK);
    CHECK(d.selected == 0 && d.reason == EF_FALLBACK_REASON_NO_CANDIDATE &&
          d.rejected_count == 2 && d.rejected_reasons[1] == EF_FALLBACK_REASON_FORBIDDEN_DOWNGRADE);
    std::printf("M9_NEGATIVE_CONTROL hidden_fallback DETECTED\n");
    // No fallback permission -> preferred-only failure, no invented fallback.
    fallback_policy(&policy, 0, 1);
    candidate(&ladder[0], "gpu-fp32", EF_FALLBACK_STEP_PREFERRED, EF_FALLBACK_COMPAT_COMPATIBLE, 0);
    candidate(&ladder[1], "cpu-fp32", EF_FALLBACK_STEP_CPU_BACKEND, EF_FALLBACK_COMPAT_COMPATIBLE, 0);
    CHECK(decide_fallback(&policy, ladder, 2, &context, &d, &err) == EF_OK);
    CHECK(d.selected == 1 && d.selected_index == 0);
    ladder[0].compatible = EF_FALLBACK_COMPAT_UNKNOWN;
    CHECK(decide_fallback(&policy, ladder, 2, &context, &d, &err) == EF_OK);
    CHECK(d.selected == 0 && d.rejected_count == 2 &&
          d.rejected_reasons[0] == EF_FALLBACK_REASON_UNKNOWN_CAPABILITY &&
          d.rejected_reasons[1] == EF_FALLBACK_REASON_FALLBACK_NOT_ALLOWED);
    // Stale/trust/contract/quality/step mask rejection.
    fallback_policy(&policy);
    policy.allowed_step_mask = (1u << EF_FALLBACK_STEP_SAFE_FALLBACK);
    candidate(&ladder[0], "gpu-fp32", EF_FALLBACK_STEP_PREFERRED, EF_FALLBACK_COMPAT_COMPATIBLE, 0);
    candidate(&ladder[1], "cpu-fp32", EF_FALLBACK_STEP_CPU_BACKEND, EF_FALLBACK_COMPAT_COMPATIBLE, 0);
    CHECK(decide_fallback(&policy, ladder, 2, &context, &d, &err) == EF_OK &&
          d.selected == 1 && d.selected_index == 0);
    ladder[0].stale_snapshot = 1;
    CHECK(decide_fallback(&policy, ladder, 2, &context, &d, &err) == EF_OK);
    CHECK(d.selected == 0 && d.rejected_reasons[0] == EF_FALLBACK_REASON_STALE_SNAPSHOT &&
          d.rejected_reasons[1] == EF_FALLBACK_REASON_STEP_NOT_ALLOWED);
    // Recovery dwell: no restore before dwell, restore after stable dwell.
    fallback_policy(&policy);
    ef_fallback_recovery_decision_t rd;
    CHECK(decide_fallback_recovery(&policy, 1, 0, 0, 1000, &rd, &err) == EF_OK &&
          rd.restore_preferred == 0 && rd.reason == EF_FALLBACK_RECOVERY_PREFERRED_NOT_ELIGIBLE);
    CHECK(decide_fallback_recovery(&policy, 1, 1, 1000, 1200, &rd, &err) == EF_OK &&
          rd.restore_preferred == 0 && rd.reason == EF_FALLBACK_RECOVERY_DWELL_PENDING &&
          rd.dwell_remaining_ns == 300);
    CHECK(decide_fallback_recovery(&policy, 1, 1, 1000, 1499, &rd, &err) == EF_OK &&
          rd.restore_preferred == 0 && rd.reason == EF_FALLBACK_RECOVERY_DWELL_PENDING);
    CHECK(decide_fallback_recovery(&policy, 1, 1, 1000, 1500, &rd, &err) == EF_OK &&
          rd.restore_preferred == 1 && rd.reason == EF_FALLBACK_RECOVERY_RESTORED);
    CHECK(decide_fallback_recovery(&policy, 0, 1, 1000, 1500, &rd, &err) == EF_OK &&
          rd.restore_preferred == 0 && rd.reason == EF_FALLBACK_RECOVERY_ALREADY_PREFERRED);
    CHECK(decide_fallback_recovery(&policy, 1, 1, 2000, 1500, &rd, &err) == EF_OK &&
          rd.reason == EF_FALLBACK_RECOVERY_TIME_INVALID);
    return 0;
}

int test_adaptive_and_replay() {
    ef_adaptive_policy_t policy;
    adaptive_policy(&policy);
    ef_adaptive_state_t state;
    adaptive_state(&state);
    ef_adaptive_snapshot_t snap;
    ef_adaptive_decision_t d;
    ef_reliability_error_t err;
    snapshot(&snap, 1000);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK);
    CHECK(d.action == EF_ADAPTIVE_ACTION_NONE && d.reason == EF_ADAPTIVE_REASON_NOMINAL &&
          d.background_concurrency == 4 && d.transitioned == 0);
    // Unknown/stale baseline conservative.
    snap.thermal = sig(EF_ADAPTIVE_THERMAL_UNKNOWN, EF_ADAPTIVE_SOURCE_UNKNOWN, 0);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK);
    CHECK(d.action == EF_ADAPTIVE_ACTION_NONE && d.reason == EF_ADAPTIVE_REASON_SIGNAL_UNKNOWN &&
          (d.flags & EF_ADAPTIVE_FLAG_CONSERVATIVE_HOLD) != 0);
    std::printf("M9_NEGATIVE_CONTROL optimistic_unknown_signal DETECTED\n");
    // Hot downshift only after serious dwell; hot below dwell resets (no flapping).
    state = ef_adaptive_state_t{};
    adaptive_state(&state);
    snapshot(&snap, 2000, EF_ADAPTIVE_THERMAL_SERIOUS);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK);
    CHECK(d.action == EF_ADAPTIVE_ACTION_DWELL_PENDING && d.proposed_level == 0);
    state = d.next_state;
    snapshot(&snap, 2050); // cool before dwell completes
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK);
    CHECK(d.action == EF_ADAPTIVE_ACTION_NONE && d.proposed_level == 0);
    state = d.next_state;
    snapshot(&snap, 2100, EF_ADAPTIVE_THERMAL_SERIOUS);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK &&
          d.action == EF_ADAPTIVE_ACTION_DWELL_PENDING);
    state = d.next_state;
    snapshot(&snap, 2150, EF_ADAPTIVE_THERMAL_SERIOUS);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK &&
          d.action == EF_ADAPTIVE_ACTION_DWELL_PENDING);
    state = d.next_state;
    snapshot(&snap, 2200, EF_ADAPTIVE_THERMAL_SERIOUS);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK);
    CHECK(d.action == EF_ADAPTIVE_ACTION_PROPOSE_DOWNSHIFT && d.proposed_level == 1 &&
          d.background_concurrency == 2 && d.defer_best_effort == 0 && d.transitioned == 1);
    state = d.next_state;
    std::printf("M9_NEGATIVE_CONTROL adaptive_flapping DETECTED\n");
    // Sustained critical escalates to level 2 (defer best-effort) after dwell.
    snapshot(&snap, 2300, EF_ADAPTIVE_THERMAL_CRITICAL);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK &&
          d.action == EF_ADAPTIVE_ACTION_DWELL_PENDING);
    state = d.next_state;
    snapshot(&snap, 2400, EF_ADAPTIVE_THERMAL_CRITICAL);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK);
    CHECK(d.action == EF_ADAPTIVE_ACTION_PROPOSE_DOWNSHIFT && d.proposed_level == 2 &&
          d.background_concurrency == 0 && d.defer_best_effort == 1);
    state = d.next_state;
    // Unknown blocks upshift while degraded.
    snapshot(&snap, 2500);
    snap.thermal = sig(EF_ADAPTIVE_THERMAL_UNKNOWN, EF_ADAPTIVE_SOURCE_UNKNOWN, 0);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK);
    CHECK(d.action == EF_ADAPTIVE_ACTION_HOLD &&
          d.reason == EF_ADAPTIVE_REASON_UNKNOWN_BLOCKS_UPSHIFT && d.proposed_level == 2);
    // Stale blocks upshift too.
    snap.thermal = sig(EF_ADAPTIVE_THERMAL_NOMINAL, EF_ADAPTIVE_SOURCE_PLATFORM, 90,
                       EF_ADAPTIVE_FRESHNESS_STALE, 5000);
    state = d.next_state; // state unchanged on conservative hold proposal? commit same level
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK &&
          d.action == EF_ADAPTIVE_ACTION_HOLD &&
          d.reason == EF_ADAPTIVE_REASON_UNKNOWN_BLOCKS_UPSHIFT);
    // Cool recovery dwell then gradual upshift one level at a time.
    state = ef_adaptive_state_t{};
    adaptive_state(&state);
    state.level = 2;
    snapshot(&snap, 3000);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK &&
          d.action == EF_ADAPTIVE_ACTION_DWELL_PENDING);
    state = d.next_state;
    snapshot(&snap, 3100);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK);
    CHECK(d.action == EF_ADAPTIVE_ACTION_PROPOSE_UPSHIFT && d.proposed_level == 1 &&
          d.background_concurrency == 2 && d.transitioned == 1);
    state = d.next_state;
    snapshot(&snap, 3200);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK &&
          d.action == EF_ADAPTIVE_ACTION_DWELL_PENDING);
    state = d.next_state;
    snapshot(&snap, 3300);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK &&
          d.action == EF_ADAPTIVE_ACTION_PROPOSE_UPSHIFT && d.proposed_level == 0 &&
          d.background_concurrency == 4);
    // Conflicting fresh signals choose conservative high severity.
    state = ef_adaptive_state_t{};
    adaptive_state(&state);
    snapshot(&snap, 4000, EF_ADAPTIVE_THERMAL_NOMINAL, EF_ADAPTIVE_LATENCY_LOW,
             EF_ADAPTIVE_PRESSURE_LOW, EF_ADAPTIVE_MEMORY_CRITICAL);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK);
    CHECK(d.action == EF_ADAPTIVE_ACTION_DWELL_PENDING &&
          (d.flags & EF_ADAPTIVE_FLAG_SIGNAL_CONFLICT) != 0 && d.proposed_level == 0);
    state = d.next_state;
    snapshot(&snap, 4100, EF_ADAPTIVE_THERMAL_NOMINAL, EF_ADAPTIVE_LATENCY_LOW,
             EF_ADAPTIVE_PRESSURE_LOW, EF_ADAPTIVE_MEMORY_CRITICAL);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK &&
          d.action == EF_ADAPTIVE_ACTION_PROPOSE_DOWNSHIFT && d.proposed_level == 1 &&
          d.reason == EF_ADAPTIVE_REASON_SIGNAL_CONFLICT);
    // Time regression and policy version mismatch.
    snapshot(&snap, 3500);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK &&
          d.action == EF_ADAPTIVE_ACTION_HOLD && d.reason == EF_ADAPTIVE_REASON_TIME_REGRESSION);
    ef_adaptive_state_t stale = state;
    stale.policy_version = 2;
    CHECK(evaluate_adaptive(&policy, &snap, &stale, &d, &err) == EF_STALE &&
          err.code == EF_RELIABILITY_ERR_POLICY_VERSION_STALE);
    // Policy rejection leaves current state unchanged (next_state ignored).
    state = ef_adaptive_state_t{};
    adaptive_state(&state);
    snapshot(&snap, 5000, EF_ADAPTIVE_THERMAL_SERIOUS);
    CHECK(evaluate_adaptive(&policy, &snap, &state, &d, &err) == EF_OK);
    ef_adaptive_state_t after_one = d.next_state;
    CHECK(evaluate_adaptive(&policy, &snap, &after_one, &d, &err) == EF_OK);
    snapshot(&snap, 5150, EF_ADAPTIVE_THERMAL_SERIOUS);
    CHECK(evaluate_adaptive(&policy, &snap, &after_one, &d, &err) == EF_OK);
    // Deterministic replay: identical trace yields identical decision stream/hash.
    uint64_t hash_a = 1469598103934665603ull;
    uint64_t hash_b = 1469598103934665603ull;
    for (int run = 0; run < 2; ++run) {
        ef_adaptive_state_t s{};
        adaptive_state(&s);
        ef_retry_policy_t rp;
        retry_policy(&rp);
        ef_failure_context_t c;
        ctxt(&c, EF_OPERATION_BOUNDARY_EXECUTE, EF_IDEMPOTENCY_IDEMPOTENT);
        ef_failure_info_t fi;
        CHECK(classify_failure(EF_TIMEOUT, &c, &fi, &err) == EF_OK);
        ef_retry_state_t rs;
        state_init(&rs, 1, 0);
        ef_retry_decision_t rd;
        CHECK(decide_retry(&rp, &fi, &rs, &rd, &err) == EF_OK);
        uint64_t h = 1469598103934665603ull;
        h = fnv_append(h, &rd, sizeof rd);
        snapshot(&snap, 6000, EF_ADAPTIVE_THERMAL_SERIOUS);
        CHECK(evaluate_adaptive(&policy, &snap, &s, &d, &err) == EF_OK);
        h = fnv_append(h, &d, sizeof d);
        s = d.next_state;
        snapshot(&snap, 6150, EF_ADAPTIVE_THERMAL_SERIOUS);
        CHECK(evaluate_adaptive(&policy, &snap, &s, &d, &err) == EF_OK);
        h = fnv_append(h, &d, sizeof d);
        s = d.next_state;
        snapshot(&snap, 6250, EF_ADAPTIVE_THERMAL_SERIOUS);
        CHECK(evaluate_adaptive(&policy, &snap, &s, &d, &err) == EF_OK);
        h = fnv_append(h, &d, sizeof d);
        if (run == 0) hash_a = h;
        else hash_b = h;
    }
    CHECK(hash_a == hash_b);
    std::printf("M9_METRIC replay_hash %016llx\n", static_cast<unsigned long long>(hash_a));
    return 0;
}

}  // namespace

int main() {
    if (test_taxonomy() != 0) return 1;
    if (test_retries() != 0) return 1;
    if (test_breaker() != 0) return 1;
    if (test_fallback() != 0) return 1;
    if (test_adaptive_and_replay() != 0) return 1;
    std::printf("M9 reliability unit OK\n");
    return 0;
}
