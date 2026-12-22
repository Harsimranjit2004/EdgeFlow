# M5-A02 — Bounded Queues, Priority and Aging

**Status:** done (host/core; ADR-0022) · **Tests:** `EdgeFlowSchedulerUnitTest`, `EdgeFlowSchedulerAbiTest`

## Implemented
- Per-class bounded queues with configured capacities 1..1024 and bounded task descriptors only (no tensor payloads). Enqueue assigns deterministic monotonic sequence; FIFO tie-break for equal effective priority.
- Selection: strict class bands (SYSTEM > INTERACTIVE > BACKGROUND), then highest effective priority = base + priority + capped aged boost; boost = min(class_ceiling - priority, elapsed/aging_interval * boost_per_interval) with overflow-safe integer math. Class ceilings guarantee interactive is never blocked behind background.
- Saturation: per-class queue full returns `EF_QUOTA` / `QUEUE_FULL` with explicit decision and `queue_full_rejects` stats; no silent drops.
- Queued expiry: tasks whose deadline passes while queued are purged to `CANCELLED` with `result_status = EF_TIMEOUT`, reason `deadline_expired while queued`, reservation released, capacity freed and `expired_removed_total` counted before selection.
- Metrics: queued per class/total, running, max observed running, admitted/queued-outcome/completed/failed/cancelled/expired/rejected, reject breakdown, cancel counters, max/total queue wait and service — queue wait and service tracked separately.

## Evidence / acceptance
- Unit: high priority selected before lower; equal priority FIFO; queue capacity 2 saturation rejection with no capacity exceeded; long-waiting low-priority task outranks newer higher-priority same-class task after aging while effective priority stays <= class base+63; bounded workers; stats invariants.
- C11: per-class saturation config validation, queue metrics and reject counters, best-effort queue outcome; full queue behavior also covered by deterministic unit barriers.
- Explicit policy bound: within-class starvation protection via aging cap; cross-class deferral under continuous higher-class load is documented and not claimed as starvation-free.
