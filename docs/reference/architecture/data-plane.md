# data-plane.md — frames, tensors, buffers and copies

Status: **PROPOSED**. The copy counts in §4 are claims; each is marked with how confident it is. The
rule of this document is that **every API states its copy count**, and an unproven zero-copy path is
not promised.

Scope: the bytes that flow through execution. Metadata (manifests, contracts, config) is
`control-plane.md`; who frees what is `memory-ownership.md`; the sequence of calls is
`execution-architecture.md`.

---

## 1. The four data-plane types

| Type | Shape | Lives where | Mutable? |
|---|---|---|---|
| `ef_buf` | `{void* data; size_t len; ef_owner owner{release_fn, ctx}}` | across the ABI; the only cross-boundary buffer | yes, by its owner |
| `ef_tensor` | `{ef_buf buf; dtype; rank; dims[8]; strides[8]; layout}` | across the ABI as a descriptor over an `ef_buf` | descriptor immutable; bytes mutable |
| `ef_packet` | `{type_handle; ts:int64\|NONE; generation:uint32; BufferRef\|Value; flags{SKIP,GAP,EOS,DROPPED_UPSTREAM}}` | inside C8/C9 only, never across the ABI | no |
| `ef_stats` / `ef_event` | value objects | across the ABI by copy | no |

`ef_packet.BufferRef` is a 16-byte `{handle_kind, ptr/handle, bytes, pool_id, refcount}` — small enough
to be copied into a ring slot without allocation. `handle_kind ∈ {HEAP, AHARDWAREBUFFER, CVPIXELBUFFER,
MTLTEXTURE, GLTEXTURE, DMABUF}`.

### 1.1 Why `ef_buf` carries an owner and not just a pointer

Because the alternative is that someone guesses. Three producers exist (app, EdgeFlow pool, runtime), and
each needs a different release: `free`, return-to-pool, unregister-and-destroy. Encoding that as a
`release_fn` + `ctx` makes the rule mechanical at every boundary: *whoever allocates sets `owner`;
the consumer calls release exactly once; nobody frees a buffer they did not receive ownership of.*

---

## 2. Ownership states (DC11, adopted verbatim)

```
alloc(owned) ──borrow()──► borrowed(call-scope) ──return──► owned
     │                          │
     │                          └── retain() ──► leased(n) ──release()──► leased(n-1) ──► 0 ⇒ free
     └── move() ──► owned'   (single owner; source invalid)
```

| State | May be stored past the call? | May cross threads? | Enforced by |
|---|---|---|---|
| `owned` | yes | yes (move only) | single-owner pointer discipline |
| `borrowed` | **no** | **no** | debug builds poison on return → `E_USE_AFTER_RETURN` |
| `leased` | yes, until released | yes, if refcounts are atomic | exactly one release per retain; leak report at shutdown in debug |

**Where each state appears:**

- App → SDK inputs: `borrowed` for the duration of start-call marshalling, then either copied into
  a pool buffer or `retain()`ed as `leased` if the app declared the buffer immutable for the run.
- SDK → runtime: `borrowed` (the adapter may take its own copy; the copy count is declared per adapter).
- Runtime → SDK outputs: `owned` by the adapter until handed to C5, then `owned` by the run, then
  `owned` by the caller or copied into the caller's buffer.
- Ring buffer slots: `leased` — push transfers one reference, pop transfers it onward, drop decrements.

---

## 3. The tensor descriptor

```c
typedef struct ef_tensor_desc {
  uint32_t struct_size, struct_version;
  ef_buf   buf;
  uint8_t  code;        /* float | int | uint | bfloat | bool  (DLPack codes) */
  uint8_t  bits;        /* 1 | 8 | 16 | 32 | 64 */
  uint8_t  lanes;       /* usually 1 */
  uint8_t  layout;      /* contiguous | nchw | nhwc | strided */
  uint8_t  rank;
  int64_t  dims[8];
  int64_t  strides[8];  /* required iff layout == strided */
  struct { uint8_t scheme; float scale; int32_t zero_point; int16_t axis; } quant; /* affine only */
} ef_tensor_desc;
```

Dtype is the **DLPack** encoding (`(code, bits, lanes)`), not a runtime enum, because every runtime can
be mapped to it and it is the one encoding that already has a zero-copy exchange story. Affine
quantisation is carried explicitly because a quantised tensor without `(scale, zero_point)` is
undecodable — the single most common integration bug in mobile ML.

Shape rules that the ABI enforces before any adapter sees a tensor (`C3` L4 rules V1–V9):

| # | Rule | Error |
|---|---|---|
| V3 | dtype code/bits equal — `int8 ↔ uint8` is **not** silently accepted | `E_DTYPE` |
| V4 | `rank == len(dims)` | `E_RANK` |
| V5 | `const` equal; `range` in bounds and on step; `enum` member | `E_DIM(index)` |
| V6 | symbol bindings consistent across all params | `E_SYMBOL_CONFLICT` |
| V8 | `buf.len ≥ numel × bytes_per_element` | `E_SHORT_BUFFER` |
| V9 | no NaN in integer tensors (catches float→int confusion) | `E_DTYPE` |

V8 is not defensive pedantry: a truncated buffer is the crash class that produces a native abort inside
a vendor library with no usable stack (`modules/03-model-contracts-data/DESIGN.md` §2).

---

## 4. The copy budget (the honest version)

| Path | Zero-copy? | Claim status |
|---|---|---|
| native → native, same device, DLPack-capable | **yes** | CONFIRMED by DLPack's design and RN ExecuTorch's "no copies" statement |
| app `ByteBuffer` (direct) → native, Android | sometimes | STRONGLY_INFERRED (JNI direct buffers) |
| JS `ArrayBuffer` → native, RN | **one copy** at the boundary unless the buffer is externally owned and the adapter accepts it | STRONGLY_INFERRED; RN's own model is a copy at the boundary |
| native → JS result | **usually one copy** | no published zero-copy claim for results |
| `AHardwareBuffer` / `CVPixelBuffer` → runtime | **unknown** | no primary documentation located; not promised |
| model weights `mmap` → runtime | yes where the runtime accepts external memory | per-runtime; NOT universal |
| intermediate tensor between two pipeline nodes | **zero copies when both are native and the buffer class matches**; otherwise one explicit copy | by construction (the plan reuses pooled buffers) |
| intermediate tensor to the app | **always a copy** | policy: intermediates never cross the ABI |

**The sentence that goes in the docs:** *zero copies inside native execution and at DLPack-capable
boundaries; one copy at the JS/ObjC/Kotlin/Dart boundary unless a platform-specific direct-buffer path
has been proven for that pair.* Any API that cannot state its copy count is not shipped.

---

## 5. Ring buffers (streams)

Default edge type is **SPSC** — one producer, one consumer. That is not a simplification for its own
sake: every stream edge in the designs is SPSC except explicit fan-in, and a fan-in is better expressed
as a `join` node with N SPSC inputs than as an MPMC ring (`modules/10-streaming-execution/DESIGN.md`
§10.3).

```
producer:  h = head.relaxed; if (tail - h >= cap) return FULL
           slots[tail & mask] = value            /* plain store */
           tail.store(tail+1, release)          /* publishes payload */
consumer:  t = tail.acquire; if (head == t) return EMPTY
           value = slots[head & mask]; head.store(head+1, release)
```

- `release`/`acquire` on both indices; no `seq_cst` on the fast path. A stale relaxed hint can only make
  the ring look fuller or emptier, and the following acquire load corrects it.
- **Sizing**: `next_pow2(ceil(rate_hz × max_latency_ms/1000) + 1)`, clamped by `byte_cap`. Examples from
  the design: 30 fps × 2 frames = 64 slots; 48 kHz with 192-frame bursts × 3 = 8 slots.
- **TSAN**: zero races reported on the ring in the host prototype (`PROTOTYPE_SPEC` §4). This is host
  evidence about the memory-ordering argument, not about device scheduling.
- **MPMC** (per-slot sequence counter, one CAS per op) exists only for fan-in edges and is **out of v1**.

### 5.1 Backpressure policy matrix (normative)

| Edge class | Policy | Capacity | Overflow action |
|---|---|---|---|
| camera → preprocess | `LATEST_ONLY` | 1 | drop old, count |
| camera → record | `BLOCK` | 2–3 | block producer (only when every frame matters) |
| preprocess → infer | `DROP_OLDEST` | 2 | drop oldest, mark `GAP` |
| infer → postprocess | `BLOCK` | 1–2 | block infer (same stage, bounded by deadline) |
| infer → render | `LATEST_ONLY` | 1 | drop old (stale overlay is worse than none) |
| audio capture → features | RING, never block | 4–8 bursts | drop + xrun counter |
| features → infer | `DROP_OLDEST` | 2 | drop oldest, mark `GAP` |
| infer → audio out | `LATEST_ONLY` / silence | 2 | coalesce |
| sensor → fuse | `DROP_NEWEST` / coalesce | N | keep old window |
| telemetry | `DROP_NEWEST` | 64 | lossy by design |

Rules: `BLOCK` is **illegal** on camera/audio/sensor producer edges (validated at build, not at
runtime); every stream declares `byte_cap`; `capacity_frames × max_frame_bytes` must fit the graph
budget; overflow counters are exported per edge. A silent drop is a bug.

**Measured sanity check (host, synthetic)**: at a producer:consumer ratio of ~7:1, `block` delivered
2000/2000 but blocked the producer for 3.9 s total with 38 ms stale frames; `latest_only` delivered 304
with 2.6 ms p50 freshness. The ratio is a product decision; the *mechanism* is what the prototype
validated.

---

## 6. Buffer pools

- Size classes 4 KiB → 64 MiB, ×2 steps; per-thread arenas, so allocation does not take a global lock.
- Hard cap `min(10% of budget, class cap)`; on exhaustion, allocation fails rather than borrowing from
  the budget (a pool that silently grows is a memory leak with better manners).
- Pools never `free()`; a released buffer returns to its class. Process exit is the only trim except an
  explicit `trim()` at L3+ degradation.
- **Arena vs pool**: model arenas belong to the runtime (ExecuTorch allocations are compile-time
  planned; `executorch-memory-planning` is DELEGATEd, never reimplemented). EdgeFlow pools only
  *intermediates it allocates itself* — pre/post-processing buffers, ring slots, output staging.

---

## 7. Weights on disk: mmap, not read

Weights are opened by `version_id` under a lease and `mmap`ed read-only; the mapping is owned by C1 and
released when the last lease drops (`memory-ownership.md` §4). Two rules keep this safe:

1. **Never `ftruncate` a blob.** Unlinking is safe for a holder on Linux/Android (SIGBUS comes from
   truncation, not unlink); truncation is forbidden outright.
2. **Unlink-after-close.** Eviction takes an exclusive `flock` and skips if a shared lock is held, so a
   runtime that mapped the file is never surprised.

On Android, `android:extractNativeLibs="false"`-style uncompressed packaging serves both binary size and
mmap-ability — one decision, two benefits (`package-architecture.md` §5.5).

---

## 8. The boundary with each language runtime

| Boundary | Mechanism | Copy | Failure mode to guard |
|---|---|---|---|
| Kotlin/Java | direct `ByteBuffer` ↔ `ef_buf`; `jobject` beyond the call → `NewGlobalRef` | 0 or 1 (direct buffer) | global-ref leak; table capped and reported in debug |
| Swift/ObjC++ | `NSData`/`CVPixelBuffer` retained into `ef_buf.owner`; `Data` → copy | 0 for `CVPixelBuffer`, 1 for `Data` | `NSException` crossing C++ frames — caught in the shim |
| RN/JSI | `ArrayBuffer` with external ownership; result as a typed array | 1 at the boundary | JS thread affinity: no core thread may touch `jsi::Runtime` |
| Flutter/Dart | `Pointer.asTypedList` over a core-owned buffer; FFI call blocks the isolate | 0 for reads, 1 for writes into Dart memory | calling a blocking API on the UI isolate |
| Pipeline intermediates | pooled `ef_buf`, same buffer class | 0 native→native, 1 on class change | a class transition without an explicit copy op is a validation error |

**The rule that makes all of this testable**: the prototype asserts the copy count per path. A path whose
copy count cannot be asserted is not documented as zero-copy.

---

## 9. Invariants of the data plane

1. **One owner per byte.** Every buffer has exactly one owner at any instant; ownership transfers are
   explicit (`move`, `retain`, `release`).
2. **No intermediate crosses the ABI.** If an app wants one, the adapter copies into a pooled `ef_buf` —
   a costed decision, not an accident.
3. **Generation checks drop stale work.** A packet or result whose `generation` does not match the live
   run is discarded without touching the payload; this is how cancellation and stream restarts avoid
   "zombie" outputs.
4. **Buffers never outlive their allocation domain.** A runtime-owned buffer never escapes the adapter's
   `run`; a pool buffer returns to its class; a mapped blob lives as long as its lease.
5. **Sizes are validated before pointers are trusted.** V8 runs at the ABI boundary, before any adapter.
6. **Loss is always counted.** Rings, pools, telemetry and queues all export a drop counter; a policy
   that drops silently is a bug, not an optimisation.
