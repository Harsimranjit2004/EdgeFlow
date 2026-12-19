# MODULE 03 — MODEL CONTRACTS AND DATA MANAGEMENT: DESIGN

All content is **PROPOSED** unless attributed. Format decision (JSON + RFC 8785 canonical form) is
justified in `ANALYSIS.md` §"Format trade-offs".

---

## 1. Contract document

One contract per `(model_id, version, variant)`; it is referenced by digest from the Module 01 manifest
(`artifacts[role="contract"]`). It is *not* embedded in the weights file: contracts must be signable,
diffable and readable before any weights are downloaded.

Top-level:

```
{
  "contract_version": 1,          // document format version (integer)
  "semver": "1.2.0",              // author-facing contract version; compatibility is NOT derived from it
  "source_format": "onnx",        // provenance of the imported schema
  "source_format_version": "opset 17",
  "model": {"id": ..., "version": ..., "variant": ...},
  "methods": { "<name>": MethodSpec, ... },
  "assets": [ AssetBinding, ... ],
  "extensions": { "<vendor>": {...} }   // opaque, never interpreted
}
```

`MethodSpec` = `{inputs: ParamSpec[], outputs: ParamSpec[], constraints: Constraint[], attrs: {...}}`.

`ParamSpec` = tensor (`{"kind":"tensor","name","index","dtype":DType,"rank","dims":[Dim...],"optional":bool}`)
or scalar (`{"kind":"scalar","name","dtype":DType,"optional":bool}`).

`Dim` = one of
- `{"kind":"const","value":224}`
- `{"kind":"range","min":1,"max":512,"step":1}` (`step` optional, default 1)
- `{"kind":"enum","values":[1,8,16]}`
- `{"kind":"symbol","id":"L"}` — equals any other dim with the same `id` **and** whose domain is `any`/`symbol`
- `{"kind":"any"}` — unconstrained, unrelated to any other dim (ONNX's "neither dim_value nor dim_param",
  `onnx_ir.txt:474`)

`DType` = `{"code":"float"|"int"|"uint"|"bfloat"|"bool", "bits":32, "lanes":1}` — the DLPack encoding
(`dlpack.txt`), plus optional `"quant": {"scheme":"affine"|"per_channel"|"per_tensor", "scale":0.0078125,
"zero_point":128, "axis":null}`.

`Constraint` = `{"op":"eq"|"linear", "lhs":DimRef, "rhs":DimRef|DimRef, "a":int, "b":int}` where `DimRef` =
`{"param":"input"|"output", "index":0, "dim":1}` (the ExecuTorch `constraint.equality/linear` vocabulary,
`rnex_skill_schema.txt:44-60`).

`AssetBinding` = `{"role":"tokenizer"|"label_map"|"preprocess","digest":"sha256:…","format":"sentencepiece",
"format_version":"1","binds_to":{"method":"forward","param":"input_ids"},"unverified_binding":false}`.

### 1.1 JSON Schema

```json
{
  "$schema": "https://json-schema.org/draft/2020-12/schema",
  "$id": "https://edgeflow.dev/schema/model-contract/v1.json",
  "type": "object",
  "additionalProperties": false,
  "required": ["contract_version", "semver", "model", "methods"],
  "properties": {
    "contract_version": {"type": "integer", "const": 1},
    "semver": {"type": "string", "pattern": "^[0-9]+\\.[0-9]+\\.[0-9]+$"},
    "source_format": {"enum": ["onnx", "coreml", "litert", "executorch", "manual", "unknown"]},
    "source_format_version": {"type": "string", "maxLength": 64},
    "model": {
      "type": "object", "required": ["id", "version", "variant"],
      "properties": {
        "id": {"type": "string"}, "version": {"type": "integer", "minimum": 1},
        "variant": {"type": "string"}
      }
    },
    "methods": {
      "type": "object", "minProperties": 1,
      "additionalProperties": {
        "type": "object", "additionalProperties": false,
        "required": ["inputs", "outputs"],
        "properties": {
          "inputs": {"type": "array", "items": {"$ref": "#/$defs/param"}},
          "outputs": {"type": "array", "items": {"$ref": "#/$defs/param"}},
          "constraints": {"type": "array", "items": {"$ref": "#/$defs/constraint"}}
        }
      }
    },
    "assets": {"type": "array", "items": {"$ref": "#/$defs/asset"}},
    "extensions": {"type": "object"}
  },
  "$defs": {
    "dim": {
      "oneOf": [
        {"type": "object", "additionalProperties": false, "required": ["kind", "value"],
         "properties": {"kind": {"const": "const"}, "value": {"type": "integer", "minimum": 0}}},
        {"type": "object", "additionalProperties": false, "required": ["kind", "min", "max"],
         "properties": {"kind": {"const": "range"}, "min": {"type": "integer", "minimum": 0},
                        "max": {"type": "integer", "minimum": 1}, "step": {"type": "integer", "minimum": 1}}},
        {"type": "object", "additionalProperties": false, "required": ["kind", "values"],
         "properties": {"kind": {"const": "enum"}, "values": {"type": "array", "minItems": 1,
                        "items": {"type": "integer", "minimum": 0}, "uniqueItems": true}}},
        {"type": "object", "additionalProperties": false, "required": ["kind", "id"],
         "properties": {"kind": {"const": "symbol"}, "id": {"type": "string", "pattern": "^[A-Za-z][A-Za-z0-9_]{0,15}$"}}},
        {"type": "object", "additionalProperties": false, "required": ["kind"],
         "properties": {"kind": {"const": "any"}}}
      ]
    },
    "dtype": {
      "type": "object", "additionalProperties": false,
      "required": ["code", "bits"],
      "properties": {
        "code": {"enum": ["float", "int", "uint", "bfloat", "bool"]},
        "bits": {"enum": [1, 8, 16, 32, 64]},
        "lanes": {"type": "integer", "minimum": 1, "default": 1},
        "quant": {
          "type": "object", "additionalProperties": false,
          "required": ["scheme", "scale", "zero_point"],
          "properties": {
            "scheme": {"enum": ["affine", "per_tensor", "per_channel"]},
            "scale": {"type": "number", "exclusiveMinimum": 0},
            "zero_point": {"type": "integer"},
            "axis": {"type": ["integer", "null"]}
          }
        }
      }
    },
    "param": {
      "oneOf": [
        {"type": "object", "additionalProperties": false, "required": ["kind", "name", "index", "dtype", "dims"],
         "properties": {
           "kind": {"const": "tensor"}, "name": {"type": "string", "minLength": 1, "maxLength": 128},
           "index": {"type": "integer", "minimum": 0}, "dtype": {"$ref": "#/$defs/dtype"},
           "dims": {"type": "array", "maxItems": 8, "items": {"$ref": "#/$defs/dim"}},
           "layout": {"enum": ["contiguous", "nchw", "nhwc", "strided"]},
           "optional": {"type": "boolean", "default": false}
         }},
        {"type": "object", "additionalProperties": false, "required": ["kind", "name", "index", "dtype"],
         "properties": {
           "kind": {"const": "scalar"}, "name": {"type": "string", "minLength": 1},
           "index": {"type": "integer", "minimum": 0}, "dtype": {"$ref": "#/$defs/dtype"},
           "optional": {"type": "boolean", "default": false}
         }}
      ]
    },
    "dimref": {
      "type": "object", "additionalProperties": false, "required": ["param", "index", "dim"],
      "properties": {"param": {"enum": ["input", "output"]},
                     "index": {"type": "integer", "minimum": 0},
                     "dim": {"type": "integer", "minimum": 0}}
    },
    "constraint": {
      "type": "object", "additionalProperties": false, "required": ["op", "lhs"],
      "properties": {
        "op": {"enum": ["eq", "linear"]},
        "lhs": {"$ref": "#/$defs/dimref"},
        "rhs": {"$ref": "#/$defs/dimref"},
        "a": {"type": "integer"}, "b": {"type": "integer"},
        "enforced_by": {"type": "array", "items": {"enum": ["edgeflow", "runtime"]}}
      }
    },
    "asset": {
      "type": "object", "additionalProperties": false,
      "required": ["role", "digest", "format"],
      "properties": {
        "role": {"enum": ["tokenizer", "label_map", "preprocess", "vocab"]},
        "digest": {"type": "string", "pattern": "^(sha256|sha512):[0-9a-f]{64,128}$"},
        "format": {"type": "string", "maxLength": 64},
        "format_version": {"type": "string", "maxLength": 16},
        "binds_to": {"type": "object", "additionalProperties": false,
                     "properties": {"method": {"type": "string"}, "param": {"type": "string"}}},
        "unverified_binding": {"type": "boolean", "default": false}
      }
    }
  }
}
```

### 1.2 Valid example (`examples/contract.example.json`)

```json
{
  "contract_version": 1,
  "semver": "1.2.0",
  "source_format": "executorch",
  "source_format_version": "get_model_schema/1",
  "model": {"id": "com.acme.face.embed", "version": 7, "variant": "android.arm64-v8a.qnn.int8"},
  "methods": {
    "forward": {
      "inputs": [
        {"kind": "tensor", "name": "pixels", "index": 0,
         "dtype": {"code": "float", "bits": 32},
         "dims": [{"kind": "const", "value": 1},
                  {"kind": "const", "value": 3},
                  {"kind": "range", "min": 224, "max": 1024, "step": 32},
                  {"kind": "range", "min": 224, "max": 1024, "step": 32}],
         "layout": "nchw"},
        {"kind": "tensor", "name": "attention_mask", "index": 1,
         "dtype": {"code": "int", "bits": 64},
         "dims": [{"kind": "const", "value": 1}, {"kind": "symbol", "id": "L"}]}
      ],
      "outputs": [
        {"kind": "tensor", "name": "embedding", "index": 0,
         "dtype": {"code": "float", "bits": 32},
         "dims": [{"kind": "const", "value": 1}, {"kind": "const", "value": 512}]},
        {"kind": "tensor", "name": "tokens", "index": 1,
         "dtype": {"code": "int", "bits": 64},
         "dims": [{"kind": "const", "value": 1}, {"kind": "symbol", "id": "L"}]}
      ],
      "constraints": [
        {"op": "eq", "lhs": {"param": "input", "index": 1, "dim": 1},
         "rhs": {"param": "output", "index": 1, "dim": 1}, "enforced_by": ["edgeflow"]}
      ]
    }
  },
  "assets": [
    {"role": "tokenizer", "digest": "sha256:00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff",
     "format": "sentencepiece", "format_version": "1",
     "binds_to": {"method": "forward", "param": "attention_mask"}, "unverified_binding": false}
  ],
  "extensions": {"com.acme": {"training_dataset": "internal-v3"}}
}
```

---

## 2. Validation rules

Validation is layered so each layer is independently testable. The JSON Schema below encodes **L1 only**;
L2–L4 are semantic rules that must be enforced by validator code (they are not expressible in JSON
Schema, and a schema that tried would be unreadable).

**L1 — Structural.** JSON Schema above. Rejects unknown keys, malformed digests, invalid dimension
encodings, and out-of-range enum values.

**L2 — Domain consistency (static).**
- R1 `range.min ≤ range.max`; `step ≥ 1`; `(max-min) % step == 0`.
- R2 `enum.values` non-empty, ascending, unique.
- R3 A `symbol` may appear on dims of *different* params only if the constraint graph connects them; a
  lone symbol with no constraint is legal but reported as `weak_binding` (warning).
- R4 Outputs may be symbolic; an output dim symbol that also appears as an input symbol implies equality
  by construction (ONNX `dim_param` semantics, `onnx_ir.txt:474`).
- R5 `layout` is only meaningful for rank 4 tensors in v1; anything else is a schema error.
- R6 `quant` requires `bits ∈ {4,8}` and integer `code` (float quantisation is `bfloat`/`float16`, not
  affine).
- R7 names unique within a method (input and output namespaces are separate); `index` dense from 0 in
  each namespace.

**L3 — Constraint satisfiability (static).** Build the constraint graph over `DimRef` nodes; edges are
`eq` (equality) or `linear` (`lhs = a*rhs + b`). Reject cycles with inconsistent `a` (i.e. `a ≠ ±1` around
a loop), and reject any `eq` edge joining two `const` dims with different values. Do **not** attempt
general solving: the allowed forms are equality and single-term linear, which is enough for the observed
cases (`rnex_skill_schema.txt:44-60`).

**L4 — Instance validation (runtime values).** Given `{method, tensors}`, check per rule:

| # | Rule | Error |
|---|---|---|
| V1 | method exists | `E_UNKNOWN_METHOD` |
| V2 | input count matches (optional params may be omitted from the tail only) | `E_ARITY` |
| V3 | `dtype.code/bits` equal (with `int8 ↔ uint8` **not** silently accepted) | `E_DTYPE` |
| V4 | `rank == len(dims)` | `E_RANK` |
| V5 | for each dim: `const` ⇒ equal; `range` ⇒ `min ≤ v ≤ max` and `(v-min) % step == 0`; `enum` ⇒ member; `any` ⇒ no check | `E_DIM` (+ index) |
| V6 | symbol bindings consistent: one runtime value per symbol across all params | `E_SYMBOL_CONFLICT` |
| V7 | constraints hold on runtime values (`eq`, `linear`) | `E_CONSTRAINT` |
| V8 | buffer length ≥ `numel × bytes_per_element` (guards the truncated-buffer crash class) | `E_SHORT_BUFFER` |
| V9 | no NaN in integer tensors (defensive, catches float→int confusion) | `E_DTYPE` |

All errors carry `{code, method, param, dim_index, expected, actual}` — a validator that says only
"invalid input" is not acceptable.

---

## 3. Compatibility lattice (DC04)

Verdicts: `COMPATIBLE`, `COMPATIBLE_WITH_WARNING`, `INCOMPATIBLE`. Direction is always
**provider (model) must satisfy consumer (pipeline/app) requirement**.

| Consumer requires | Provider offers | Verdict | Why |
|---|---|---|---|
| `const c` | `const c` | COMPATIBLE | identical |
| `const c` | `const d ≠ c` | INCOMPATIBLE | — |
| `range [a,b]` | `range [c,d]` with `c ≥ a, d ≤ b, step divides` | COMPATIBLE | provider narrower |
| `range [a,b]` | `range [c,d]` overlapping but wider | INCOMPATIBLE | consumer may send a size the model rejects |
| `range [a,b]` | `const c ∈ [a,b]` | COMPATIBLE_WITH_WARNING | provider fixed; consumer must pin c |
| `enum E` | `enum F`, `F ⊆ E` | COMPATIBLE | subset |
| `enum E` | `const c ∈ E` | COMPATIBLE_WITH_WARNING | as above |
| `any` | anything | COMPATIBLE | — |
| anything | `any` | INCOMPATIBLE | provider cannot promise |
| `symbol L` (consumer) | `symbol L` (provider) | COMPATIBLE | same id |
| `symbol L` | `range`/`const` | COMPATIBLE_WITH_WARNING | provider is more specific but unbound to the consumer's other params |
| dtype equal | — | COMPATIBLE | — |
| `float32` | `float16` | COMPATIBLE_WITH_WARNING (precision) | lossy cast required |
| `int64` | `int32` | INCOMPATIBLE unless values provably fit | overflow |
| names differ, indices equal | — | COMPATIBLE_WITH_WARNING | rename; binding by index |
| names differ, indices differ | — | INCOMPATIBLE | risk of silent swap |
| provider has extra outputs | — | COMPATIBLE | ignored |
| provider lacks a required output | — | INCOMPATIBLE | — |
| constraints: provider's ⊆ consumer's | — | COMPATIBLE | provider stricter is fine |
| constraints: provider's ⊃ consumer's | — | INCOMPATIBLE | consumer could violate provider's rule |

Method-level verdict = worst verdict over all params/constraints. This table is the normative artefact;
the prototype spec requires a test per row.

---

## 4. Dependency graph resolution (MM12 interaction)

Input: a root requirement `(model_id, version, variant)` and a catalogue of manifests as edges
`requires[]` and `conflicts[]`.

```
resolve(root):
  graph = {}                     # node -> {version, edges}
  queue = [root]; seen = {}
  while queue:
     n = queue.pop()
     if n in seen: continue
     seen.add(n)
     m = manifest(n)             # must be present locally or in the synced catalogue
     if not m: fail E_NOT_FOUND(n)
     for r in m.requires:
         if not accepts(m, r): fail E_CONSTRAINT(n, r)      # e.g. role mismatch
         graph[n].requires.add(r); queue.push(r)
     for c in m.conflicts:
         if c in seen: fail E_CONFLICT(n, c)
  order = topo_sort(graph)       # Kahn; cycle -> E_CYCLE with the cycle path
  for node in order: verify(node)  # digest, signature, compat predicate (Module 01 MM14)
  return order                     # install in this order
```

Rules:
- **Exact pins only.** `requires` names an exact `(model_id, version)`; there are no ranges in v1. This
  removes the resolver's hard part (backtracking) at the cost of publishers having to publish consistent
  sets — a trade the mobile context justifies.
- **Cycle = error.** Models that need each other are a modelling error, not a runtime puzzle.
- **Conflicts are symmetric.** If A conflicts with B, B installing later must also see the conflict;
  the resolver re-checks at activation time, not only at install.
- **Diamond dedup.** Two parents requiring the same `(id,version)` share one node and one blob set.
- **Complexity.** O(V+E) with V = number of distinct models in a pipeline (observed range: single digits),
  so a linear algorithm is sufficient; no need for a SAT solver (explicitly DEFER, see Module 01 §8).

---

## 5. Runtime mapping (DC02 adapters)

| Contract field | ONNX | Core ML | LiteRT | ExecuTorch |
|---|---|---|---|---|
| rank/dims | `TensorShapeProto.dim` (`dim_value`/`dim_param`/neither) | `ImageFeatureType`/`MultiArray` shape; `SizeFlexibility` | tensor `shape` + `shape_signature` | `TensorSpec` dims (const/range/enum) |
| domain (range/enum) | not representable → `any`/symbol | `enumeratedSizes`, `imageSizeRange` | signature `-1` only → `any` | native |
| dtype | IR enum | `ArrayFeatureType.ArrayDataType` | `TensorType` | `DType` |
| names | `ValueInfoProto.name` | `FeatureDescription.name` | tensor `name` | param name in `get_model_schema` |
| semantics | none | image colour space / pixel format | normalization mean/std, quant zeroPoint/scale | none (pipeline-level) |
| constraints | none | none | none | `eq`, `linear` |

`source_format` in the contract records which adapter produced it; the adapter version is recorded so a
re-import can be diffed.

---

## 6. Ownership and lifetime (DC11)

```
alloc(owned) ──borrow()──> borrowed(call-scope) ──return──> owned
     │                          │
     │                          └── retain() ──> leased(n) ──release()──> leased(n-1) ──> 0 ⇒ free
     └── move() ──> owned'  (single owner; source becomes invalid)
```

Rules:
- `borrowed` must not be stored past the call; debug builds poison the buffer on return and raise
  `E_USE_AFTER_RETURN` on access.
- `leased` requires exactly one `release()` per `retain()`; leaking a lease is a bug surfaced by a
  debug-only leak report at shutdown.
- Cross-thread transfer: `owned` may move across threads; `borrowed` may not; `leased` may, provided
  refcounts are atomic.
- A runtime that copies on entry (most of them) may be handed `borrowed` and take its own `owned` copy;
  the copy count is declared by the API (`copies: 0|1|2`) per DC10.

---

## 7. Zero-copy feasibility (assessment)

| Path | Zero-copy possible? | Evidence / reasoning |
|---|---|---|
| native→native, same device, DLPack-capable | Yes | DLPack is designed for it (`dlpack.txt:30-60`); RN ExecuTorch confirms backends operate "directly on native buffers with no copies" (`rnex_models_tensors.txt:40-70`) |
| JS `ArrayBuffer` → native | Sometimes (Android JNI direct buffers; iOS no) | STRONGLY_INFERRED; RN's model is handle + typed-array transfer, i.e. a copy at the boundary |
| Native → JS result | Usually a copy | RN returns typed arrays; docs do not claim zero-copy for results |
| `AHardwareBuffer`/`CVPixelBuffer` → runtime | UNKNOWN | no primary documentation located; do not promise |
| Model weights mmap → runtime | Yes for runtimes that accept external memory; not universal | UNKNOWN per runtime; Module 02 territory |

**Conclusion.** The honest promise is: zero copies *within* native execution and at DLPack-capable
boundaries; **one** copy at the JS/ObjC/Kotlin boundary unless a platform-specific direct-buffer path is
proven. Every API states its copy count; the prototype must measure and assert it.
