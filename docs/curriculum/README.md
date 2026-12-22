# EdgeFlow curriculum

The organizing contract for this repository: every engineering outcome has a milestone, every
milestone is taught and built through workshops, every workshop is broken into assignments, and every
assignment is closed by tests plus acceptance criteria.

```
EdgeFlow
└── Milestones            M0 – M14      product and engineering outcomes
    └── Workshops         W0, W1, W2 …  focused learning and implementation modules
        └── Assignments   A01, A02 …    individual programming tasks and deliverables
            └── Tests → Acceptance Criteria → Milestone Completion
```

## Status legend

| Mark | Meaning |
|---|---|
| `done` | Implemented in this repository and verified by a passing test |
| `partial` | Some code exists, acceptance criteria not all met |
| `next` | Designed, not implemented |
| `planned` | Milestone-level outcome, no workshop catalogue authored yet |

## Provenance: what is canonical and what is proposed

This distinction is deliberate and must survive edits to these pages.

| Layer | Source | Authority |
|---|---|---|
| Milestones M0–M14 | Technical Blueprint, page 30 | canonical |
| Delivery split P0 + P1 (71 features) | Implementation Plan, P1 = M1–M5 | canonical |
| W2 and assignments A01–A12 | project handoff | canonical for this repository |
| W0, W1 catalogues inside M0 | this repository | proposed learning structure |
| Workshop catalogues for M1–M14 | this repository | proposed learning structure |

Assignment numbers other than W2's are not established by the upstream documents. They are a
teaching device — a way to make a milestone executable in small, testable steps — and they are
allowed to change as long as the milestone outcome does not.

## Where the work actually lives

* `core/include/edgeflow/` — the only stable surface: the public C ABI headers.
* `core/src/` — implementation, grouped by concern (`api`, `engine`, `error`, `tensor`, `buffer`).
* `tests/unit/` — C++ unit tests, one per implementation concern.
* `tests/conformance/` — C11 tests that compile against the public headers only.
* `docs/reference/` — vendored upstream design documents (PROPOSED material, see its README).
* `graphify-out/` — the code graph built from this repository; query it before re-reading the tree.

## Working agreement

1. An assignment starts only when its acceptance criteria are written down (its page here).
2. Code lands with its test; a green test on the assignment's own target is the only evidence of `done`.
3. A milestone closes when every workshop in it is `done` **and** its exit criteria are demonstrated.
4. New public symbols require: a C header declaration, a C conformance use, a C++ unit test, and a
   line in the assignment page. No exceptions, because the C ABI is the product's stability promise.
5. The graph is the map, the source is the territory: `graphify query "…"` for structure, `read_file`
   for detail, and this directory for intent.

## Index

* [ROADMAP.md](ROADMAP.md) — all fifteen milestones, the P0/P1 delivery split, and current position.
* [milestones/](milestones/) — one page per milestone.
* [m0/README.md](m0/README.md) — M0's workshops and its exit criteria.
* [m0/w0/README.md](m0/w0/README.md) — W0 Runtime Fundamentals, A01–A06.
* [m0/w1/README.md](m0/w1/README.md) — W1 First Inference Pipeline, A01–A08.
* [m0/w2/README.md](m0/w2/README.md) — W2 Public C ABI, A01–A12.
* [m0/w3/README.md](m0/w3/README.md) — W3 Real ExecuTorch Adapter, A01–A09.
* [m0/w4/README.md](m0/w4/README.md) — W4 Compatibility Resolver, A01–A06.
* [m0/w5/README.md](m0/w5/README.md) — W5 Resource Admission Policy, A01–A06.
* [m0/w6/README.md](m0/w6/README.md) — W6 Reproducible Host CI, A01–A05.
* [m0/w7/README.md](m0/w7/README.md) — W7 Mobile Device Integration, A01–A05.
* [m0/w8/README.md](m0/w8/README.md) — W8 M0 Integration Gate, A01–A05.
* [m1/README.md](m1/README.md) — M1 Model Lifecycle (A01–A08, core + public C ABI; merged to `main`).
* [m2/README.md](m2/README.md) — M2 Trust and Integrity host/core slice (A01–A05; merged to `main`).
* [m3/README.md](m3/README.md) — M3 Runtime Adapter host/core slice (A01–A05; merged to `main`).
* [m4/README.md](m4/README.md) — M4 Sessions and Leases host/core slice (A01–A06; merged to `main`).
* [m5/README.md](m5/README.md) — M5 Scheduler and Admission host/core slice (A01–A05; merged to `main`).
* [m6/README.md](m6/README.md) — M6 Model-Call DAG host/core slice (A01–A06; merged to `main`).
* [m7/README.md](m7/README.md) — M7 Observability host/core slice (A01–A05; merged to `main`).
* [m8/README.md](m8/README.md) — M8 Contracts + Predictor host/core slice (A01–A05; merged to `main`).
* [m9/README.md](m9/README.md) — M9 Reliability and Adaptive Behavior host/core slice (A01–A05; merged to `main`).
* [m10/README.md](m10/README.md) — M10 Streaming host/core slice (A01–A06; merged to `main`).
* [m14/README.md](m14/README.md) — M14 Full SDK host-verified pilot slice (A01–A08; website `developer-website/`).
