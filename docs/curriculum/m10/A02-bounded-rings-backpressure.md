# M10-A02 — Bounded Rings, Backpressure, and Overflow
**Status:** done host/core (ADR-0027) · **Tests:** `EdgeFlowStreamUnitTest`, `EdgeFlowStreamAbiTest`
- Edges ≤4; capacity items 1..64; byte capacity includes 128 B slot overhead; per-edge max packet bytes bounded; occupancy/high-water never exceed bounds.
- Policies: latest-only evicts oldest, counts dropped packets/bytes and propagates GAP on next delivered packet; preserve-all rejects new EF_QUOTA; block-if-allowed rejects configuration without `producer_may_block=1` and otherwise waits until space/state change (producer callbacks non-blocking under other policies). Oversize rejected.
- Ring uses bounded unsigned head/tail indices with separate slot/payload-token lifetimes; topology declared SPSC/MPSC; wraparound and multi-producer concurrency tested; queue drop/drain/stop/restart releases tokens; exact counters accepted/dropped/rejected/popped/gap.
