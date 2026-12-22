# M10 Streaming Compatibility / Invariant Matrix

**Policy:** ADR-0027 · **Executed:** macOS arm64 host fixture source/consumer · **Evidence:** `docs/evidence/m10/`

| # | Requirement | Host arm64 | Android device | iOS device | Emulator/Simulator |
|---|---|---|---|---|---|
| 1 | Packet schema v1 identities/generation/flags/deadline | Pass | — | — | — |
| 2 | Serialize/deserialize round-trip; opt.*; unknown critical reject | Pass | — | — | — |
| 3 | Clock provenance/uncertainty; unmapped never fabricated | Pass | — | — | — |
| 4 | Lifecycle configure/start/pause/resume/stop/restart; duplicates idempotent | Pass | — | — | — |
| 5 | Permission/unavailable/EOS/failure/ephemeral events explicit | Pass | — | — | — |
| 6 | Generation invalidation of stale callbacks | Pass | — | — | — |
| 7 | Sequence gaps preserved (105→108 GAP 106-107); duplicates/out-of-order reject | Pass | — | — | — |
| 8 | EOS drains queued then blocks; restart resets per-generation state | Pass | — | — | — |
| 9 | Deadline expired rejected; pop expiration flag | Pass | — | — | — |
| 10 | Item+byte capacity incl slot overhead; high-water bounded | Pass | — | — | — |
| 11 | Latest-only drop oldest counted/GAP; preserve reject new; oversize reject | Pass | — | — | — |
| 12 | Blocking policy requires producer capability; refused otherwise | Pass | — | — | — |
| 13 | SPSC wraparound / MPSC thread safety / 5000-op soak | Pass | — | — | — |
| 14 | Payload token ownership exact-once; double release explicit; active count zero | Pass | — | — | — |
| 15 | Drain/stop/restart releases queued tokens; rejected push consumes nothing | Pass | — | — | — |
| 16 | Processor through M6 plan + M5 scheduler; no per-stream workers | Pass | — | — | — |
| 17 | Bounded output queue; drops/rejected/runs cleanup once | Pass | — | — | — |
| 18 | Metrics separate sequence/timestamp/bounds/throughput | Pass | — | — | — |
| 19 | Negative controls double_release/blocking_without_capability/queue_over_capacity | Pass | — | — | — |
| 20 | ABI 151/151; ctest 67/67; headers neutral | Pass | — | — | — |
| 21 | Physical camera provider/permissions/native buffer | Unverified | Unverified | Unverified | Unverified |
| 22 | Zero-copy mapping/copy cost | Not claimed | Not claimed | Not claimed | Not claimed |
| 23 | Device FPS/thermal/pressure soak; background/rotation callbacks | Unverified | Unverified | Unverified | Unverified |
| 24 | M11 reference workload / M14 facade/npm SDK | Out of scope | Out of scope | Out of scope | Out of scope |
