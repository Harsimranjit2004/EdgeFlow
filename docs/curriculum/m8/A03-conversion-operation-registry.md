# M8-A03 — Value/Tensor Conversion and Operation Registry

**Status:** done (host/core; ADR-0025) · **Tests:** `EdgeFlowContractUnitTest`, `EdgeFlowContractAbiTest`

## Implemented
- Built-in allowlisted reference operation `layout_nhwc_to_nchw_normalize` v1: input contract `UINT8` NHWC `[1,H,W,3]` (H/W bounded 1..4096, bounds 0..255, REQUIRED) → output contract `FLOAT32` NCHW `[1,3,H,W]` bounded dynamic, normalization `0..1`, REQUIRE_FINITE/bounds 0..1; declared **copies=1**, **allocations=1**, bounded max resource.
- Numerical/conversion behavior declared: `src[(y*w+x)*3+ch] / 255.0f` to NCHW; one allocation/copy into EdgeFlow-owned `Buffer`; output descriptor/layout/dtype/rank/dims returned; no vendor/runtime tensor types in public API.
- Operation registry owns immutable typed descriptors and versioned implementation refs; list/describe API; unknown id vs unknown version stable errors; allowlisting enforced — public ABI exposes built-ins only, remote metadata can only select registered allowlisted IDs/versions and never executable code.
- Execution validates inputs (L1/L2/L4) before impl, enforces declared copy/allocation/resource accounting (actual copies == declared, bytes ≤ max resource, byte_length consistent), validates output against op output contract then optional required downstream contract before returning buffer; failures/oversized output release temporaries and leave `out_output.buffer=nullptr`; implementation failure returns stable `OPERATION_FAILED`.
- Internal custom-operation seam validates schema/signature/resources, rejects non-test namespace/duplicates/bad contracts/zero resources, stores unapproved specs (`allowlisted=false`) that are never selectable (`OPERATION_UNAVAILABLE`); registration alone never marks code trusted. Tests cover failing op cleanup, bad output, resource lie, approved good custom op.

## Evidence / acceptance
- Unit + C11: operation list/describe; golden conversion values exact within 1e-6; copies=1/bytes accounting; downstream contract mismatch rejects before exposure with null buffer; invalid input layout/dtype fails before allocation; unknown/version errors; custom policy matrix.
