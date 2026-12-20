# W5 A02 — Effective Budget and Safety Headroom

**State:** `done`

Compute a conservative accounting budget from configured, profile and advisory signals with provenance
per input, and step it down monotonically under pressure.

## Formula (ADR-0009 D8–D9)

```
effective = min(configured, advisory − safety_reserve, profile)   // available signals only
```

| Rule | Behaviour |
|---|---|
| available signal | `bytes > 0` and non-empty `source`, else `"<name>: …"` error |
| no signal available | `budget: no usable limit signal …` — never unlimited, never zero |
| reserve | held against the advisory cap only; `reserve >= advisory` → `safety_reserve:` error; with no advisory signal the configured/profile cap is assumed to include headroom |
| snapshot | records inputs, availability flags, `effective`, `formula` text, `pressure_reductions` |
| pressure | `tighten_for_pressure(snapshot, percent 0..100)` → `effective − floor(effective·percent/100)`, never larger, invalid percent rejected |

Worked example: configured 512, advisory 480, reserve 64, profile 448 → `min(512, 416, 448) = 416`.

## Acceptance criteria

- [x] Worked example arithmetic and formula text
- [x] Each signal alone and in combination; reserve ignored without advisory
- [x] Missing/zero/sourceless signals rejected; unavailable advisory ignored (not zero/unlimited)
- [x] Reserve ≥ advisory rejected; reserve smaller than advisory subtracted correctly
- [x] Repeated pressure steps monotone non-increasing; 0% no change; 100% drops to zero; 101% rejected
- [x] Repeated computation deterministic

## Evidence

`EdgeFlowResourceBudgetTest`:
`Resource budget test passed: formula worked example, provenance, missing signals, invalid reserve, monotone pressure`

**Next:** A03 — Reservation Lifecycle and Tokens
