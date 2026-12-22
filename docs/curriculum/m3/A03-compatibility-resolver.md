# M3-A03 — Model/Runtime Compatibility and Resolver

**Status:** done (host/core; ADR-0020) · **Tests:** `EdgeFlowRuntimeAbiTest`

## Implemented
- `ef_runtime_resolve_model(registry, model_id, version, variant,
  expected_manifest_digest?, runtime_capabilities?, trust_verdict, out)`.
  `runtime_capabilities == NULL` probes the live provider (unavailable ->
  `EF_NOT_SUPPORTED`). A valid M2 `ef_trust_verdict_report_t` is required.
- Hard eligibility evaluated first: record exists and state `INSTALLED`; trust
  verdict `TRUSTED` with matching manifest digest; optional expected digest
  matches (else `DIGEST_CHANGED`); artifact blob exists and size matches
  (`ARTIFACT_MISSING`); M1 compatibility predicate runs against a snapshot built
  from runtime capabilities; live capability staleness (`STALE_SNAPSHOT`);
  required operators when `operator_inventory_known == 0` yield
  `PROBE_NEEDED` + `OPERATOR_UNKNOWN`; listed-inventory operator gaps yield
  `OPERATOR_LISTED_UNSUPPORTED` + M1 unsupported reason. Only `COMPATIBLE` with
  zero reasons is eligible; probe-needed is not eligible for automatic selection.
- Output pins exact model/version/variant/manifest digest/artifact sha/size,
  runtime id/version/build, snapshot key, record state, verdict, M1+M3 reason
  bits and bounded detail. No fallback variant/precision/backend substitution;
  no download/install/network side effects; does not mutate registry or active
  pointers.
- Stale snapshot detection compares the supplied finalized snapshot key/identity
  with the live registered probe when available; snapshot without matching key
  is rejected as malformed (`EF_INVALID_ARGUMENT`). Missing model returns
  `EF_NOT_FOUND`.

## Evidence / acceptance
- Tests: valid exact resolution (provided snapshot and NULL live probe);
  unknown operator inventory -> `PROBE_NEEDED`/`OPERATOR_UNKNOWN` and rejected by
  predictor creation; untrusted verdict -> `TRUST_UNVERIFIED`; trust digest
  mismatch -> `TRUST_MISMATCH`; wrong expected digest -> `DIGEST_CHANGED`;
  registered-only record -> `NOT_INSTALLED`; missing blob -> `ARTIFACT_MISSING`;
  stale snapshot -> `PROBE_NEEDED`/`STALE_SNAPSHOT`; malformed arguments;
  missing model. No silent variant fallback (tinycnn vs tinycnn-op requested
  separately; incompatible requested variant never falls through).
