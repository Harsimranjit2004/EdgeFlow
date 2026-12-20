# W5 A01 — Resource Categories and Accounting

**State:** `done`

Define what EdgeFlow counts, how shared bytes are deduplicated, and keep exact, estimated and unknown
amounts apart in one ledger.

## Vocabulary (ADR-0009 D3–D6)

- `Amount{kind: Exact|Estimated|Unknown, bytes}` — units are accounting bytes; `Unknown` carries a
  conservative byte bound (zero rejected); kinds are never merged silently.
- `ResourceCategory`: `SharedWeights`, `SessionPrivateState`, `RuntimeOverhead`,
  `WorkingSetReservation`, `EdgeflowBuffer`, `Unobservable`.
- `ResourceEntry`: `id`, `identity`, category, amount, `sharing_key`, `pinned`, `last_used_tick`,
  `owner`, `resource_class`.
- `ResourceLedger::register_resource` / `release_resource` return `""` or `"<field>: <reason>"`.
- Shared weights: same `sharing_key` counted once (reference counted across registrations); the last
  release frees the bytes; a missing key is counted per registration (no assumed sharing).
- `AccountingSnapshot`: per-category exact/estimated/unknown totals, `committed`, `pending`,
  `unknown_bytes`, `active_resources`.

## Acceptance criteria

- [x] First allocation and invalid registrations (empty id/owner, zero/unknown-zero amount, duplicate id)
- [x] Same sharing key counted once across sessions; distinct versions counted separately
- [x] Missing sharing key counted conservatively per registration
- [x] Exact/estimated/unknown kept distinct; unknown accelerator memory counted, not zero
- [x] Release once; duplicate/unknown release rejected without changing accounting
- [x] Pin flag and LRU tick visible; deterministic `describe`

## Evidence

`EdgeFlowResourceAccountingTest`:
`Resource accounting test passed: categories, tri-state amounts, shared-weight dedupe, exactly-once release, snapshots`

**Next:** A02 — Effective Budget and Safety Headroom
