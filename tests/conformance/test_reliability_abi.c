/* M9 conformance — public C11 ABI only (core/include/edgeflow/*.h).
 *
 * Covers failure taxonomy/classification/cleanup owners/privacy, bounded retry
 * decisions, scoped circuit-breaker transitions, explicit approved fallback
 * ladder + recovery dwell, adaptive hysteresis/unknown-signal conservatism,
 * deterministic replay, M8/M3-derived candidate facts, and privacy-safe M7
 * telemetry publication of attempts/breaker transitions/quarantine reasons.
 */
#include <edgeflow/edgeflow.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                          \
    do {                                                                          \
        if (!(condition)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                             \
        }                                                                         \
    } while (0)

#define PASS_CASE(name) printf("M9_CASE %s PASS\n", name)

static void err_init(ef_reliability_error_t* e) {
    memset(e, 0, sizeof *e);
    e->struct_size = sizeof *e;
    e->struct_version = EF_RELIABILITY_ERROR_VERSION;
}

static uint64_t fnv_append(uint64_t hash, const void* data, size_t size) {
    const unsigned char* bytes = (const unsigned char*)data;
    for (size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

static void failure_ctx(ef_failure_context_t* c, uint32_t op, uint32_t idem, uint32_t side) {
    memset(c, 0, sizeof *c);
    c->struct_size = sizeof *c;
    c->struct_version = EF_FAILURE_CONTEXT_VERSION;
    c->operation = op;
    c->idempotency = idem;
    c->side_effects_possible = side;
    c->stable_code = 17;
    c->native_code = 9;
    snprintf(c->native_category, sizeof c->native_category, "%s", "adapter");
}

static void retry_policy_init(ef_retry_policy_t* p, uint32_t max_attempts) {
    memset(p, 0, sizeof *p);
    p->struct_size = sizeof *p;
    p->struct_version = EF_RETRY_POLICY_VERSION;
    p->policy_version = 1;
    p->max_attempts = max_attempts;
    p->total_time_budget_ns = 500;
    p->initial_backoff_ns = 50;
    p->max_backoff_ns = 150;
    p->jitter_policy = 1;
}

static void retry_state_init(ef_retry_state_t* s, uint32_t attempts, uint64_t elapsed) {
    memset(s, 0, sizeof *s);
    s->struct_size = sizeof *s;
    s->struct_version = EF_RETRY_STATE_VERSION;
    s->attempts_done = attempts;
    s->policy_version = 1;
    s->elapsed_ns = elapsed;
}

static void make_candidate(ef_fallback_candidate_t* c, const char* step_id, uint32_t kind,
                           uint32_t compat, uint32_t semantic, uint32_t quality) {
    memset(c, 0, sizeof *c);
    c->struct_size = sizeof *c;
    c->struct_version = EF_FALLBACK_CANDIDATE_VERSION;
    snprintf(c->step_id, sizeof c->step_id, "%s", step_id);
    c->step_kind = kind;
    snprintf(c->model_id, sizeof c->model_id, "%s", "tinycnn");
    c->model_version = 1;
    snprintf(c->variant, sizeof c->variant, "%s", "fp32");
    for (int i = 0; i < EF_MODEL_DIGEST_HEX; ++i) c->manifest_digest[i] = 'a';
    c->manifest_digest[EF_MODEL_DIGEST_HEX] = '\0';
    snprintf(c->runtime_id, sizeof c->runtime_id, "%s", "executorch");
    snprintf(c->backend, sizeof c->backend, "%s", "cpu");
    snprintf(c->precision, sizeof c->precision, "%s", "fp32");
    c->compatible = compat;
    c->trusted = 1;
    c->contract_matches = 1;
    c->available = 1;
    c->semantic_change = semantic;
    c->quality_rank = quality;
}

static void fallback_policy_init(ef_fallback_policy_t* p, uint32_t allow_fb, uint32_t allow_sem) {
    memset(p, 0, sizeof *p);
    p->struct_size = sizeof *p;
    p->struct_version = EF_FALLBACK_POLICY_VERSION;
    p->policy_version = 1;
    p->allow_fallback = allow_fb;
    p->allow_semantic_change = allow_sem;
    p->allow_quality_reduction = allow_sem;
    p->min_quality_rank = 50;
    p->recovery_dwell_ns = 400;
}

static ef_adaptive_signal_t signal_make(uint32_t value, uint32_t source, uint32_t conf,
                                        uint32_t freshness, uint64_t age) {
    ef_adaptive_signal_t s;
    s.value = value;
    s.source = source;
    s.confidence = conf;
    s.freshness = freshness;
    s.age_ns = age;
    return s;
}

static void adaptive_policy_init(ef_adaptive_policy_t* p) {
    memset(p, 0, sizeof *p);
    p->struct_size = sizeof *p;
    p->struct_version = EF_ADAPTIVE_POLICY_VERSION;
    p->policy_version = 1;
    p->max_background_concurrency = 4;
    p->reduced_background_concurrency = 2;
    p->allow_defer_best_effort = 1;
    p->min_signal_confidence = 80;
    p->signal_max_age_ns = 500;
    p->serious_dwell_ns = 100;
    p->critical_dwell_ns = 100;
    p->recovery_dwell_ns = 100;
}

static void adaptive_state_init(ef_adaptive_state_t* s) {
    memset(s, 0, sizeof *s);
    s->struct_size = sizeof *s;
    s->struct_version = EF_ADAPTIVE_STATE_VERSION;
    s->policy_version = 1;
}

static void snapshot_make(ef_adaptive_snapshot_t* s, uint64_t now, uint32_t thermal,
                          uint32_t latency, uint32_t pressure, uint32_t memory) {
    memset(s, 0, sizeof *s);
    s->struct_size = sizeof *s;
    s->struct_version = EF_ADAPTIVE_SNAPSHOT_VERSION;
    s->timestamp_monotonic_ns = now;
    s->workload_class = 2;
    s->window_ns = 1000;
    s->thermal = signal_make(thermal, EF_ADAPTIVE_SOURCE_PLATFORM, 90,
                             EF_ADAPTIVE_FRESHNESS_FRESH, 10);
    s->queue_latency = signal_make(latency, EF_ADAPTIVE_SOURCE_PLATFORM, 90,
                                   EF_ADAPTIVE_FRESHNESS_FRESH, 10);
    s->admission_pressure = signal_make(pressure, EF_ADAPTIVE_SOURCE_PLATFORM, 90,
                                        EF_ADAPTIVE_FRESHNESS_FRESH, 10);
    s->memory_pressure = signal_make(memory, EF_ADAPTIVE_SOURCE_PLATFORM, 90,
                                     EF_ADAPTIVE_FRESHNESS_FRESH, 10);
}

int main(void) {
    ef_reliability_error_t err;
    err_init(&err);

    /* 1. Failure taxonomy, cleanup owners, privacy, retries across boundaries. */
    {
        ef_failure_context_t c;
        ef_failure_info_t info;
        failure_ctx(&c, EF_OPERATION_BOUNDARY_EXECUTE, EF_IDEMPOTENCY_IDEMPOTENT, 0);
        CHECK(ef_failure_classify(EF_TIMEOUT, &c, &info, &err) == EF_OK);
        CHECK(info.failure_class == EF_FAILURE_CLASS_TIMEOUT && info.retryable == 1 &&
              info.cleanup_owner == EF_RECOVERY_OWNER_M4_SESSION &&
              info.recovery_hint == EF_RECOVERY_HINT_SAFE_RETRY);
        CHECK(ef_failure_classify(EF_INVALID_ARGUMENT, &c, &info, &err) == EF_OK &&
              info.failure_class == EF_FAILURE_CLASS_PERMANENT && info.retryable == 0);
        CHECK(ef_failure_classify(EF_CANCELLED, &c, &info, &err) == EF_OK &&
              info.failure_class == EF_FAILURE_CLASS_CANCELLATION && info.retryable == 0);
        failure_ctx(&c, EF_OPERATION_BOUNDARY_RESOLVE_MODEL, EF_IDEMPOTENCY_IDEMPOTENT, 0);
        c.flags = EF_FAILURE_CTX_FLAG_UNKNOWN_CAPABILITY;
        CHECK(ef_failure_classify(EF_NOT_SUPPORTED, &c, &info, &err) == EF_OK &&
              info.failure_class == EF_FAILURE_CLASS_CAPABILITY_UNKNOWN &&
              info.retryable == 0 && info.recovery_hint == EF_RECOVERY_HINT_PROBE_CAPABILITY);
        failure_ctx(&c, EF_OPERATION_BOUNDARY_MODEL_IMPORT, EF_IDEMPOTENCY_NON_RETRYABLE, 1);
        snprintf(c.native_category, sizeof c.native_category, "%s", "/tmp/private/user.png");
        CHECK(ef_failure_classify(EF_RUNTIME_ERROR, &c, &info, &err) == EF_OK);
        CHECK(info.safe_native_category[0] == '\0' && (info.flags & 1u) != 0 &&
              info.retryable == 0 && info.cleanup_owner == EF_RECOVERY_OWNER_M1_MODEL);
        CHECK(strstr(info.safe_native_category, "private") == NULL);
        CHECK(ef_failure_classify((ef_status_t)123, &c, &info, &err) == EF_OK &&
              info.failure_class == EF_FAILURE_CLASS_UNKNOWN && info.retryable == 0);
        failure_ctx(&c, EF_OPERATION_BOUNDARY_EXECUTE, EF_IDEMPOTENCY_IDEMPOTENT, 0);
        c.flags = EF_FAILURE_CTX_FLAG_FATAL_INVARIANT;
        CHECK(ef_failure_classify(EF_INTERNAL_ERROR, &c, &info, &err) == EF_OK &&
              info.failure_class == EF_FAILURE_CLASS_FATAL_INVARIANT &&
              info.user_action == EF_USER_ACTION_SURFACE_FATAL);

        ef_retry_policy_t rp;
        retry_policy_init(&rp, 3);
        failure_ctx(&c, EF_OPERATION_BOUNDARY_EXECUTE, EF_IDEMPOTENCY_IDEMPOTENT, 0);
        CHECK(ef_failure_classify(EF_TIMEOUT, &c, &info, &err) == EF_OK);
        ef_retry_state_t rs;
        retry_state_init(&rs, 1, 0);
        ef_retry_decision_t rd;
        CHECK(ef_retry_decide(&rp, &info, &rs, &rd, &err) == EF_OK);
        CHECK(rd.action == EF_RETRY_ACTION_RETRY_AFTER && rd.next_attempt == 2 &&
              rd.backoff_ns == 50 && rd.retry_at_offset_ns == 50);
        retry_state_init(&rs, 3, 100);
        CHECK(ef_retry_decide(&rp, &info, &rs, &rd, &err) == EF_OK &&
              rd.action == EF_RETRY_ACTION_STOP_ATTEMPT_BUDGET);
        retry_state_init(&rs, 1, 480);
        CHECK(ef_retry_decide(&rp, &info, &rs, &rd, &err) == EF_OK &&
              rd.action == EF_RETRY_ACTION_STOP_DEADLINE);
        retry_state_init(&rs, 1, 0);
        rs.cancelled = 1;
        CHECK(ef_retry_decide(&rp, &info, &rs, &rd, &err) == EF_OK &&
              rd.action == EF_RETRY_ACTION_STOP_CANCELLED);
        retry_state_init(&rs, 1, 0);
        rs.breaker_open = 1;
        CHECK(ef_retry_decide(&rp, &info, &rs, &rd, &err) == EF_OK &&
              rd.action == EF_RETRY_ACTION_STOP_BREAKER_OPEN);
        retry_state_init(&rs, 1, 0);
        rs.policy_version = 2;
        CHECK(ef_retry_decide(&rp, &info, &rs, &rd, &err) == EF_OK &&
              rd.action == EF_RETRY_ACTION_STOP_POLICY && (rd.flags & 2u) != 0);
        failure_ctx(&c, EF_OPERATION_BOUNDARY_OUTPUT_TRANSFER, EF_IDEMPOTENCY_NON_RETRYABLE, 1);
        CHECK(ef_failure_classify(EF_TIMEOUT, &c, &info, &err) == EF_OK);
        retry_state_init(&rs, 1, 0);
        CHECK(ef_retry_decide(&rp, &info, &rs, &rd, &err) == EF_OK &&
              rd.action == EF_RETRY_ACTION_STOP_NON_IDEMPOTENT);
        failure_ctx(&c, EF_OPERATION_BOUNDARY_OUTPUT_TRANSFER, EF_IDEMPOTENCY_COMPENSATABLE, 1);
        CHECK(ef_failure_classify(EF_TIMEOUT, &c, &info, &err) == EF_OK);
        CHECK(ef_retry_decide(&rp, &info, &rs, &rd, &err) == EF_OK &&
              rd.action == EF_RETRY_ACTION_NO_RETRY && rd.reason == EF_RETRY_REASON_COMPENSATION_REQUIRED);
        rp.allow_compensatable_retry = 1;
        CHECK(ef_retry_decide(&rp, &info, &rs, &rd, &err) == EF_OK &&
              rd.action == EF_RETRY_ACTION_RETRY_AFTER && (rd.flags & 1u) != 0);
        retry_policy_init(&rp, 0);
        CHECK(ef_retry_decide(&rp, &info, &rs, &rd, &err) == EF_INVALID_ARGUMENT);

        // Fault boundary owner matrix (injected status at each boundary).
        for (uint32_t op = EF_OPERATION_BOUNDARY_MODEL_IMPORT;
             op <= EF_OPERATION_BOUNDARY_CLEANUP; ++op) {
            failure_ctx(&c, op, EF_IDEMPOTENCY_IDEMPOTENT, 0);
            CHECK(ef_failure_classify(EF_RUNTIME_ERROR, &c, &info, &err) == EF_OK);
            CHECK(info.cleanup_owner >= EF_RECOVERY_OWNER_M1_MODEL &&
                  info.cleanup_owner <= EF_RECOVERY_OWNER_M8_CONTRACT_PREDICTOR);
        }
    }
    PASS_CASE("reliability_taxonomy_retry_and_boundaries");

    /* 2. Breaker, explicit fallback ladder + recovery, adaptive hysteresis,
     * M8/M3-derived candidate facts, deterministic replay. */
    {
        ef_reliability_engine_config_t config;
        memset(&config, 0, sizeof config);
        config.struct_size = sizeof config;
        config.struct_version = EF_RELIABILITY_ENGINE_CONFIG_VERSION;
        config.policy_version = 1;
        config.failure_threshold = 2;
        config.failure_window_ns = 0;
        config.cooldown_ns = 500;
        config.half_open_probe_limit = 1;
        config.half_open_successes_required = 1;
        config.max_scopes = 4;
        ef_reliability_engine_t* engine = NULL;
        CHECK(ef_reliability_engine_create(&config, &engine, &err) == EF_OK && engine != NULL);
        ef_breaker_decision_t allow;
        ef_breaker_record_t rec;
        CHECK(ef_reliability_engine_allow(engine, "tinycnn:executorch:cpu", 10, &allow, &err) ==
              EF_OK && allow.allowed == 1 && allow.state == EF_BREAKER_STATE_CLOSED);
        CHECK(ef_reliability_engine_record(engine, "tinycnn:executorch:cpu",
                                           EF_BREAKER_OUTCOME_FAILURE_TRANSIENT, 20, &rec, &err) ==
              EF_OK && rec.failure_count == 1 && rec.state == EF_BREAKER_STATE_CLOSED);
        CHECK(ef_reliability_engine_record(engine, "tinycnn:executorch:cpu",
                                           EF_BREAKER_OUTCOME_CANCELLED, 30, &rec, &err) == EF_OK &&
              rec.failure_count == 1 && rec.reason == EF_BREAKER_REASON_OUTCOME_IGNORED);
        CHECK(ef_reliability_engine_record(engine, "tinycnn:executorch:cpu",
                                           EF_BREAKER_OUTCOME_FAILURE_TRANSIENT, 40, &rec, &err) ==
              EF_OK && rec.state == EF_BREAKER_STATE_OPEN && rec.transitioned == 1);
        CHECK(ef_reliability_engine_allow(engine, "tinycnn:executorch:cpu", 50, &allow, &err) ==
              EF_OK && allow.allowed == 0 && allow.reason == EF_BREAKER_REASON_OPEN_BLOCKED &&
              allow.next_allowed_ns == 540);
        // Scope isolation (other model/runtime key unaffected).
        CHECK(ef_reliability_engine_allow(engine, "other:executorch:cpu", 50, &allow, &err) ==
              EF_OK && allow.allowed == 1);
        CHECK(ef_reliability_engine_allow(engine, "tinycnn:executorch:cpu", 540, &allow, &err) ==
              EF_OK && allow.allowed == 1 && allow.probe == 1 && allow.transitioned == 1 &&
              allow.state == EF_BREAKER_STATE_HALF_OPEN);
        CHECK(ef_reliability_engine_record(engine, "tinycnn:executorch:cpu",
                                           EF_BREAKER_OUTCOME_SUCCESS, 541, &rec, &err) == EF_OK &&
              rec.state == EF_BREAKER_STATE_CLOSED && rec.transitioned == 1);

        // Candidate compatibility/trust/contract facts are supplied by M1/M3/M8 owners.
        ef_fallback_policy_t fp;
        fallback_policy_init(&fp, 1, 0);
        ef_fallback_candidate_t ladder[2];
        make_candidate(&ladder[0], "gpu-fp32", EF_FALLBACK_STEP_PREFERRED,
                       EF_FALLBACK_COMPAT_INCOMPATIBLE, 0, 100);
        make_candidate(&ladder[1], "cpu-fp32", EF_FALLBACK_STEP_CPU_BACKEND,
                       EF_FALLBACK_COMPAT_COMPATIBLE, 0, 100);
        ladder[1].contract_matches = 1;
        ef_fallback_context_t fctx;
        memset(&fctx, 0, sizeof fctx);
        fctx.struct_size = sizeof fctx;
        fctx.struct_version = EF_FALLBACK_CONTEXT_VERSION;
        fctx.trigger = EF_FALLBACK_TRIGGER_UNSUPPORTED;
        fctx.trigger_status = EF_NOT_SUPPORTED;
        fctx.trigger_failure_class = EF_FAILURE_CLASS_CAPABILITY_UNKNOWN;
        ef_fallback_decision_t fd;
        CHECK(ef_fallback_decide(&fp, ladder, 2, &fctx, &fd, &err) == EF_OK);
        CHECK(fd.selected == 1 && fd.selected_index == 1 &&
              strcmp(fd.step_id, "cpu-fp32") == 0 && fd.semantic_change == 0 &&
              (fd.flags & 1u) != 0 && fd.trigger_status == EF_NOT_SUPPORTED);
        CHECK(fd.rejected_count == 1 && fd.rejected_reasons[0] == EF_FALLBACK_REASON_INCOMPATIBLE);
        // Unknown capability candidate rejected, no optimistic fallback.
        make_candidate(&ladder[0], "gpu-fp32", EF_FALLBACK_STEP_PREFERRED,
                       EF_FALLBACK_COMPAT_UNKNOWN, 0, 100);
        make_candidate(&ladder[1], "cpu-int8", EF_FALLBACK_STEP_LOWER_PRECISION,
                       EF_FALLBACK_COMPAT_COMPATIBLE, 1, 70);
        CHECK(ef_fallback_decide(&fp, ladder, 2, &fctx, &fd, &err) == EF_OK);
        CHECK(fd.selected == 0 && fd.rejected_count == 2 &&
              fd.rejected_reasons[0] == EF_FALLBACK_REASON_UNKNOWN_CAPABILITY &&
              fd.rejected_reasons[1] == EF_FALLBACK_REASON_FORBIDDEN_DOWNGRADE);
        fallback_policy_init(&fp, 1, 1);
        CHECK(ef_fallback_decide(&fp, ladder, 2, &fctx, &fd, &err) == EF_OK &&
              fd.selected == 1 && fd.selected_index == 1 && fd.semantic_change == 1 &&
              (fd.flags & 3u) == 3u);
        ef_fallback_recovery_decision_t frd;
        CHECK(ef_fallback_recovery_decide(&fp, 1, 1, 1000, 1200, &frd, &err) == EF_OK &&
              frd.restore_preferred == 0 && frd.reason == EF_FALLBACK_RECOVERY_DWELL_PENDING &&
              frd.dwell_remaining_ns == 200);
        CHECK(ef_fallback_recovery_decide(&fp, 1, 1, 1000, 1400, &frd, &err) == EF_OK &&
              frd.restore_preferred == 1 && frd.reason == EF_FALLBACK_RECOVERY_RESTORED);

        // Adaptive policy sequence + deterministic replay.
        ef_adaptive_policy_t ap;
        adaptive_policy_init(&ap);
        ef_adaptive_state_t as;
        adaptive_state_init(&as);
        ef_adaptive_snapshot_t snap;
        ef_adaptive_decision_t ad;
        uint64_t hash_a = 1469598103934665603ull;
        uint64_t hash_b = 1469598103934665603ull;
        uint32_t decisions = 0;
        for (int run = 0; run < 2; ++run) {
            uint64_t h = 1469598103934665603ull;
            adaptive_state_init(&as);
            snapshot_make(&snap, 1000, EF_ADAPTIVE_THERMAL_SERIOUS, EF_ADAPTIVE_LATENCY_LOW,
                          EF_ADAPTIVE_PRESSURE_LOW, EF_ADAPTIVE_MEMORY_NOMINAL);
            CHECK(ef_adaptive_evaluate(&ap, &snap, &as, &ad, &err) == EF_OK &&
                  ad.action == EF_ADAPTIVE_ACTION_DWELL_PENDING);
            h = fnv_append(h, &ad, sizeof ad);
            as = ad.next_state;
            snapshot_make(&snap, 1050, EF_ADAPTIVE_THERMAL_NOMINAL, EF_ADAPTIVE_LATENCY_LOW,
                          EF_ADAPTIVE_PRESSURE_LOW, EF_ADAPTIVE_MEMORY_NOMINAL);
            CHECK(ef_adaptive_evaluate(&ap, &snap, &as, &ad, &err) == EF_OK &&
                  ad.action == EF_ADAPTIVE_ACTION_NONE);
            h = fnv_append(h, &ad, sizeof ad);
            as = ad.next_state;
            snapshot_make(&snap, 1100, EF_ADAPTIVE_THERMAL_SERIOUS, EF_ADAPTIVE_LATENCY_LOW,
                          EF_ADAPTIVE_PRESSURE_LOW, EF_ADAPTIVE_MEMORY_NOMINAL);
            CHECK(ef_adaptive_evaluate(&ap, &snap, &as, &ad, &err) == EF_OK &&
                  ad.action == EF_ADAPTIVE_ACTION_DWELL_PENDING);
            h = fnv_append(h, &ad, sizeof ad);
            as = ad.next_state;
            snapshot_make(&snap, 1200, EF_ADAPTIVE_THERMAL_SERIOUS, EF_ADAPTIVE_LATENCY_LOW,
                          EF_ADAPTIVE_PRESSURE_LOW, EF_ADAPTIVE_MEMORY_NOMINAL);
            CHECK(ef_adaptive_evaluate(&ap, &snap, &as, &ad, &err) == EF_OK &&
                  ad.action == EF_ADAPTIVE_ACTION_PROPOSE_DOWNSHIFT && ad.proposed_level == 1 &&
                  ad.background_concurrency == 2);
            h = fnv_append(h, &ad, sizeof ad);
            as = ad.next_state;
            // Unknown signal blocks upshift while degraded.
            snapshot_make(&snap, 1300, EF_ADAPTIVE_THERMAL_NOMINAL, EF_ADAPTIVE_LATENCY_LOW,
                          EF_ADAPTIVE_PRESSURE_LOW, EF_ADAPTIVE_MEMORY_NOMINAL);
            snap.thermal = signal_make(EF_ADAPTIVE_THERMAL_UNKNOWN, EF_ADAPTIVE_SOURCE_UNKNOWN,
                                       0, EF_ADAPTIVE_FRESHNESS_UNKNOWN, 10);
            CHECK(ef_adaptive_evaluate(&ap, &snap, &as, &ad, &err) == EF_OK &&
                  ad.action == EF_ADAPTIVE_ACTION_HOLD &&
                  ad.reason == EF_ADAPTIVE_REASON_UNKNOWN_BLOCKS_UPSHIFT &&
                  ad.proposed_level == 1);
            h = fnv_append(h, &ad, sizeof ad);
            as = ad.next_state;
            // Cool dwell then gradual upshift.
            snapshot_make(&snap, 1400, EF_ADAPTIVE_THERMAL_NOMINAL, EF_ADAPTIVE_LATENCY_LOW,
                          EF_ADAPTIVE_PRESSURE_LOW, EF_ADAPTIVE_MEMORY_NOMINAL);
            CHECK(ef_adaptive_evaluate(&ap, &snap, &as, &ad, &err) == EF_OK &&
                  ad.action == EF_ADAPTIVE_ACTION_DWELL_PENDING);
            h = fnv_append(h, &ad, sizeof ad);
            as = ad.next_state;
            snapshot_make(&snap, 1500, EF_ADAPTIVE_THERMAL_NOMINAL, EF_ADAPTIVE_LATENCY_LOW,
                          EF_ADAPTIVE_PRESSURE_LOW, EF_ADAPTIVE_MEMORY_NOMINAL);
            CHECK(ef_adaptive_evaluate(&ap, &snap, &as, &ad, &err) == EF_OK &&
                  ad.action == EF_ADAPTIVE_ACTION_PROPOSE_UPSHIFT && ad.proposed_level == 0 &&
                  ad.background_concurrency == 4);
            h = fnv_append(h, &ad, sizeof ad);
            decisions += 7;
            // Conflicting fresh signals choose conservative severity.
            adaptive_state_init(&as);
            snapshot_make(&snap, 2000, EF_ADAPTIVE_THERMAL_NOMINAL, EF_ADAPTIVE_LATENCY_LOW,
                          EF_ADAPTIVE_PRESSURE_LOW, EF_ADAPTIVE_MEMORY_CRITICAL);
            CHECK(ef_adaptive_evaluate(&ap, &snap, &as, &ad, &err) == EF_OK &&
                  ad.action == EF_ADAPTIVE_ACTION_DWELL_PENDING &&
                  (ad.flags & EF_ADAPTIVE_FLAG_SIGNAL_CONFLICT) != 0);
            h = fnv_append(h, &ad, sizeof ad);
            as = ad.next_state;
            snapshot_make(&snap, 2100, EF_ADAPTIVE_THERMAL_NOMINAL, EF_ADAPTIVE_LATENCY_LOW,
                          EF_ADAPTIVE_PRESSURE_LOW, EF_ADAPTIVE_MEMORY_CRITICAL);
            CHECK(ef_adaptive_evaluate(&ap, &snap, &as, &ad, &err) == EF_OK &&
                  ad.action == EF_ADAPTIVE_ACTION_PROPOSE_DOWNSHIFT && ad.proposed_level == 1 &&
                  ad.reason == EF_ADAPTIVE_REASON_SIGNAL_CONFLICT);
            h = fnv_append(h, &ad, sizeof ad);
            decisions += 2;
            if (run == 0) hash_a = h;
            else hash_b = h;
        }
        CHECK(hash_a == hash_b);
        printf("M9_METRIC adaptive_decisions %u\n", decisions / 2);
        printf("M9_METRIC replay_hash %016llx\n", (unsigned long long)hash_a);
        ef_reliability_engine_destroy(engine);
    }
    PASS_CASE("breaker_fallback_adaptive_hysteresis_replay");

    /* 3. M7 bounded telemetry publication of attempts/transitions/quarantine. */
    {
        ef_reliability_attempt_event_t event;
        memset(&event, 0, sizeof event);
        event.struct_size = sizeof event;
        event.struct_version = EF_RELIABILITY_ATTEMPT_EVENT_VERSION;
        event.kind = 1;
        event.action = EF_RETRY_ACTION_RETRY_AFTER;
        event.reason = EF_RETRY_REASON_DEADLINE;
        event.failure_class = EF_FAILURE_CLASS_TIMEOUT;
        event.attempts_done = 1;
        event.status = EF_TIMEOUT;
        event.run_id = 101;
        event.trace_id = 101;
        event.span_id = 202;
        event.parent_span_id = 303;
        event.node_id = 1;
        event.task_id = 404;
        event.session_id = 505;
        event.duration_ns = 1500;
        for (int i = 0; i < EF_MODEL_DIGEST_HEX; ++i) event.model_digest[i] = 'a';
        event.model_digest[EF_MODEL_DIGEST_HEX] = '\0';
        snprintf(event.runtime_id, sizeof event.runtime_id, "%s", "executorch");
        snprintf(event.runtime_build, sizeof event.runtime_build, "%s", "debug");
        // Disabled telemetry default: publish succeeds with no stored events.
        CHECK(ef_reliability_publish_attempt(&event, &err) == EF_OK);

        ef_telemetry_config_t tcfg;
        memset(&tcfg, 0, sizeof tcfg);
        tcfg.struct_size = sizeof tcfg;
        tcfg.struct_version = EF_TELEMETRY_CONFIG_VERSION;
        tcfg.enabled = 1;
        tcfg.capacity = 64;
        tcfg.export_batch_max = 8;
        tcfg.sampling_divisor = 1;
        ef_telemetry_t* telemetry = NULL;
        ef_contract_error_t terr;
        memset(&terr, 0, sizeof terr);
        terr.struct_size = sizeof terr;
        terr.struct_version = EF_CONTRACT_ERROR_VERSION;
        terr.port_index = -1;
        CHECK(ef_telemetry_configure(&tcfg, &telemetry) == EF_OK && telemetry != NULL);
        CHECK(ef_reliability_publish_attempt(&event, &err) == EF_OK);
        event.kind = 3; // quarantine reason publication
        event.reason = EF_TELEMETRY_REASON_SESSION_QUARANTINED;
        event.failure_class = EF_FAILURE_CLASS_LIFECYCLE;
        event.status = EF_BUSY;
        CHECK(ef_reliability_publish_attempt(&event, &err) == EF_OK);
        // Privacy probes: raw path token/non-hex digest rejected, nothing stored.
        ef_reliability_attempt_event_t bad = event;
        snprintf(bad.runtime_id, sizeof bad.runtime_id, "%s", "/tmp/model.pte");
        err_init(&err);
        CHECK(ef_reliability_publish_attempt(&bad, &err) == EF_INVALID_ARGUMENT &&
              err.code == EF_RELIABILITY_ERR_PRIVACY);
        bad = event;
        memset(bad.model_digest, 'G', EF_MODEL_DIGEST_HEX);
        bad.model_digest[EF_MODEL_DIGEST_HEX] = '\0';
        CHECK(ef_reliability_publish_attempt(&bad, &err) == EF_INVALID_ARGUMENT &&
              err.code == EF_RELIABILITY_ERR_PRIVACY);
        ef_telemetry_query_t query;
        memset(&query, 0, sizeof query);
        query.struct_size = sizeof query;
        query.struct_version = EF_TELEMETRY_QUERY_VERSION;
        query.event_code = EF_TELEMETRY_EVENT_ERROR;
        ef_telemetry_event_t events[16];
        ef_telemetry_snapshot_info_t info;
        memset(&info, 0, sizeof info);
        info.struct_size = sizeof info;
        info.struct_version = EF_TELEMETRY_SNAPSHOT_INFO_VERSION;
        CHECK(ef_telemetry_snapshot(telemetry, &query, events, 16, &info) == EF_OK);
        CHECK(info.total_matched == 2 && info.returned == 2);
        int saw_attempt = 0, saw_quarantine = 0;
        for (uint32_t i = 0; i < info.returned; ++i) {
            CHECK(events[i].event_code == EF_TELEMETRY_EVENT_ERROR);
            CHECK(events[i].run_id == 101 && events[i].span_id == 202 &&
                  events[i].task_id == 404 && events[i].session_id == 505);
            if (events[i].reason_code == EF_TELEMETRY_REASON_DEADLINE_EXPIRED) saw_attempt = 1;
            if (events[i].reason_code == EF_TELEMETRY_REASON_SESSION_QUARANTINED) saw_quarantine = 1;
            CHECK(strstr(events[i].runtime_id, "/tmp") == NULL);
        }
        CHECK(saw_attempt && saw_quarantine);
        printf("M9_METRIC telemetry_error_events %u\n", info.total_matched);
        ef_telemetry_destroy(telemetry);
    }
    PASS_CASE("telemetry_attempt_publish_and_privacy");

    printf("M9 ABI OK: failure taxonomy, bounded retries/breakers, approved fallback, adaptive hysteresis, deterministic replay and telemetry publication passed\n");
    return 0;
}
