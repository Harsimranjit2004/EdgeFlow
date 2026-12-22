# M10 Streaming Release Gate Report

**Gate:** M10 — Streaming (host/core + additive public C ABI slice) · **Policy:** ADR-0027
**Evidence:** `docs/evidence/m10/stream-gate.json`, `docs/evidence/m10/m10-conformance.log` · **Matrix:** `docs/m10/stream-gate-matrix.md`
**Date:** 2026-12-22 · **Owner:** Harsimranjit Singh · **Branch:** `main` (merged from `m10-streaming`)

## Outcome
**Host arm64 gate: PASS.** C11 conformance **3/3 cases PASS** (packet/clock/GAP/EOS/schema, bounded rings/overflow/ownership, continuous processing through real M6 plan + M5 scheduler); unit pass with **3/3 negative controls DETECTED** (double_release, blocking_policy_without_capability, queue_over_capacity); 5000-op host soak bounded with exact drops; host `ctest` **67/67**; public ABI **151/151** (M10 +18 additive exports); headers runtime-neutral; privacy scan pass. **Unverified:** physical Android/iOS camera/source adapters, provider/version suitability (VisionCamera v5 candidate not adopted), permissions, native buffer (CVPixelBuffer/AHardwareBuffer/IOSurface) retain/dispose, zero-copy mapping/copy cost, device FPS/thermal/pressure soak, background/rotation threaded callbacks. **Not claimed/out of scope:** zero-copy, M11 reference workload, M14 facade/npm SDK.

## Permitted statements (bounded)
- Packet schema v1 is modality-neutral/versioned/bounded with separate identities, generations, source timestamp/clock, mapping provenance/uncertainty (never fabricated; unmapped explicit), payload descriptor bytes, EdgeFlow-owned token, M8 contract digest metadata, GAP/EOS/DISCONTINUITY/deadline flags; canonical serialize/deserialize round-trips and rejects unknown critical fields.
- Source lifecycle commands/events are deterministic with idempotent duplicates, generation invalidation of stale callbacks, explicit permission/unavailable/EOS/failure states, deadline rejection, and per-generation sequence/EOS reset.
- Bounded edge rings enforce item+byte limits (128 B slot overhead); latest-only drops oldest with exact drop/GAP accounting; preserve rejects new; blocking requires producer capability and is refused otherwise; oversize rejected; SPSC wraparound/MPSC threads/5000-op soak keep occupancy within bounds and exact ownership/drop invariants.
- Payload tokens are independent of queue slots; consumer release exactly once; double release explicit; drops/drain/stop/restart release tokens; rejected push consumes no caller bytes; active token count reaches zero; producer callbacks under nonblock policies never wait for inference.
- Continuous processor drives an M6 compiled plan through M5 global scheduler without per-stream workers, bounded in-flight/outputs, counted output drops/rejections and one-release cleanup, stale sequence/generation discard, result ownership transfer, and source sequence/timestamp metadata.
- Host ctest 67/67 and ABI 151/151; three negative controls detected.

## Not permitted
"Android/iOS camera streaming verified", "zero-copy", "physical device thermal/pressure/FPS validated", "native buffer retain/release verified", "M14 camera provider support".

## Remaining risks
Host fake source/consumer only; payload bytes copied; no synchronizer join/drift implementation (metadata exposed for M6/M11); blocking policy uses short slices with no public timeout; native provider/platform integration and device soak deferred post-M14.
