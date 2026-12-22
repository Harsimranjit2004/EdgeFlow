# M10 — Streaming (host/core slice)

**State:** done on host/core + additive public C ABI (ADR-0027; physical
Android/iOS camera/native-buffer and device soak **Unverified** — host fake
source/consumer only; no zero-copy claim). **Branch:** merged to `main`
(formerly `m10-streaming`).

| Assignment | Page | Result |
|---|---|---|
| A01 Stream Packet, Source, and Clock Contract | [A01](A01-stream-packet-source-clock.md) | Modality-neutral packet v1, generations, clock provenance/uncertainty, serialize round-trip |
| A02 Bounded Rings, Backpressure, Overflow | [A02](A02-bounded-rings-backpressure.md) | Item/byte bounds, latest-only/preserve/block policies, exact drops/GAP, token ownership |
| A03 Timestamps, GAP, EOS | [A03](A03-timestamps-gap-eos.md) | Original timing preserved, no fabrication, GAP ranges, EOS drain, restart reset |
| A04 Source Adapters, Lifecycle, Buffer Ownership | [A04](A04-source-adapters-ownership.md) | Host fake lifecycle, permission/unavailable/failure, exactly-once token release |
| A05 Stream Processing, Continuous Output | [A05](A05-stream-processing-continuous-output.md) | Bounded processor over M6 plan + M5 scheduler, bounded output queue, stale/stop cleanup |
| A06 Soak, Backpressure, Device Conformance | [A06](A06-soak-backpressure-device-gate.md) | 5000-op soak, 3 negative controls, C11 3/3, ctest 67/67, ABI 151/151 |

Additive ABI: `ef_stream.h` 18 exports. Evidence `docs/evidence/m10/`; report
`docs/m10/stream-gate-report.md` + matrix. Device providers/native buffer/zero-copy
stay Unverified/not claimed.
