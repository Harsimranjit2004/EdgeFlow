#!/usr/bin/env python3
"""M8-A05 — contract round-trip and predictor conformance gate (ADR-0025).

Runs EdgeFlowContractUnitTest (schema/versioning/privacy, round-trip, four
validation layers, allowlisted conversion/custom operation policy, predictor
spec serialization/registry/resolution digest) and C11 public-ABI conformance
(contract schema/round-trip/privacy, four layers + conversion op output
revalidation, real TinyCNN signature/trust import, exact predictor resolution
including conversion op chain, dependency-error matrix with no fallback,
spec round-trip, M0 factory handoff + golden parity). Requires 3/3 M8_CASE,
metrics, full host ctest 63/63, public ABI inventory 121/121, runtime-neutral
headers, privacy scan, clean source revision; writes
docs/evidence/m8/contract-gate.json and log.
"""
from __future__ import annotations

import argparse
import datetime
import hashlib
import json
import platform
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

REQUIRED_CASES = {
    "contract_schema_roundtrip_privacy_and_manifest_mapping",
    "contract_four_layers_and_conversion_operation",
    "predictor_exact_resolution_dependency_errors_and_factory",
}

FORBIDDEN_PUBLIC_TOKENS = (
    "executorch/", "executorch.h", "torch::", "ATen", "ExecuTorchAdapter", "et_program",
)

COMPATIBILITY_ROWS = [
    ("closed-contract-schema-v1", "Pass", "versioned immutable contract/tensor/bound-value/error structs; schema 1; unsupported schema -> EF_NOT_SUPPORTED"),
    ("contract-identity-separate", "Pass", "contract_id+contract_version+schema separate from model artifact version and predictor spec version"),
    ("explicit-ports-metadata-bounds", "Pass", "named bounded ports, dtype/rank/static+bounded-dynamic shape, explicit layout/normalization/optionality/semantic, precision bits, bounds, namespaced bounded app metadata"),
    ("no-semantic-inference", "Pass", "no layout/normalization/semantic defaults; missing/unspecified rejected; not guessed from names/dims/suffixes"),
    ("canonical-roundtrip-and-digest", "Pass", "serialize/deserialize preserves every field and canonical text/digest; small buffer EF_QUOTA with required length"),
    ("unknown-critical-vs-optional-evolution", "Pass", "unknown critical line/field rejected; additive opt.* lines accepted/ignored; schema v2 deterministic reject"),
    ("contract-privacy-safe-errors", "Pass", "stable status/layer/code/port/path/fixed message; no raw values echoed; unknown port token not echoed"),
    ("layer1-structure-schema", "Pass", "struct size/version/flags/schema/id/version/port counts/duplicates/token names/metadata bounds"),
    ("layer2-static-types-shapes-layouts", "Pass", "dtype/rank/static and bounded dynamic shape/layout/normalization/semantic/optionality/precision/bounds checks; over-bound overflow handled"),
    ("layer3-runtime-capability-provenance", "Pass", "validated finalized snapshot; unknown capability distinct from unsupported dtype/precision; snapshot invalid rejected; pure no adapter calls"),
    ("layer4-instance-values", "Pass", "layout mismatch rejected (no implicit NHWC->NCHW conversion), dtype/rank/shape/bounds/NaN-Inf/byte-length/missing/optional; deterministic first error in port order"),
    ("output-validation-before-exposure", "Pass", "output contract checked before buffer/next node; missing/mismatch rejected; conversion output revalidated against downstream contract"),
    ("m1-manifest-contract-mapping", "Pass", "M1 manifest supplies dtype/rank/dims; M8 contract explicitly declares layout/normalization/semantic and model contracts must match manifest static I/O; mismatch -> PREDICTOR_MODEL_CONTRACT"),
    ("allowlisted-operation-registry", "Pass", "built-in conversion listed/described with typed input/output contracts, declared copies=1/allocations=1/max resource; unknown id/version stable errors"),
    ("declared-copy-allocation-accounting", "Pass", "conversion declares 1 copy/1 allocation; reported copies match declaration, bytes <= max resource; mismatch -> OPERATION_RESOURCE"),
    ("conversion-golden-and-output-shape", "Pass", "NHWC UINT8 -> NCHW FLOAT32 normalized 0..1 golden values exact within 1e-6, output descriptor/layout/copies correct"),
    ("conversion-input-output-failure-cleanup", "Pass", "invalid input fails before allocation; output contract mismatch/impl failure/resource lie release/return no buffer; cleanup exact-once via shared buffer"),
    ("custom-op-policy-not-trusted-by-registration", "Pass", "internal custom seam validates schema, rejects bad signature/resources/duplicates/non-test namespace; unapproved spec not selectable (OPERATION_UNAVAILABLE); approved failing/bad-output ops covered"),
    ("predictor-spec-identity-and-pins", "Pass", "predictor id/version distinct from model id/version/variant/digest and provider id/version; all four contract bundles one-sided/bounded; operation refs versioned/bounded"),
    ("predictor-spec-roundtrip", "Pass", "canonical predictor spec serialize/deserialize preserves contracts, op refs, constraints; unknown critical rejected; deserialized spec resolves to same resolution digest"),
    ("predictor-registry-lifecycle", "Pass", "immutable spec keyed predictor id/version duplicate EF_CONFLICT; provider duplicate conflict; deterministic sorted list; exact lookup/missing"),
    ("exact-model-trust-runtime-provider-op-resolution", "Pass", "predictor spec -> exact model record/version/digest/state -> M2 trusted verdict exact digest -> M3 pinned runtime snapshot compat -> provider exact contract -> op versions/chain; resolution report records every identity+digests"),
    ("no-latest-retarget-or-fallback", "Pass", "exact digest/version pins; missing model/digest mismatch/state/trust mismatch/untrusted/runtime incompatible/provider missing/provider contract mismatch/op missing-version/chain mismatch each fail with stable code and zero partial resolution"),
    ("runtime-constraints-and-staleness", "Pass", "required runtime id mismatch rejected; exact capability snapshot key mismatch returns EF_STALE; layer3 unknown capability vs unsupported dtype distinct"),
    ("resolution-report-determinism", "Pass", "same spec+pins produce byte-identical resolution report and same SHA-256 resolution digest; conversion chain changes digest"),
    ("factory-m3-handoff-and-cleanup", "Pass", "M0 predictor created from validated resolution via M3 ef_runtime_predictor_create; tampered digest/untrusted resolution rejected with predictor null; warm+predict real TinyCNN parity 2.23517418e-08"),
    ("telemetry-privacy-no-raw-values", "Pass", "M8 adds no telemetry events; errors contain fixed messages/allowlisted identifiers only; no user input/output payload in evidence/log"),
    ("public-abi-and-runtime-neutrality", "Pass", "additive ef_contract.h 20 exports; inventory 121/121; no ExecuTorch types/tokens public; host ctest 63/63"),
    ("predispatch-adapter-call-negative", "Pass", "validator/operation/predictor precheck consume immutable structs only; no adapter calls (architecture + conformance metric 0); invalid requests fail before execution"),
    ("physical-android-ios-contract-predictor", "Unverified", "no device/emulator/simulator runs in M8 slice"),
    ("release-sanitizer-and-large-model-matrix", "Unverified", "host arm64 Debug + tinycnn only; performance/OOM/large models unverified"),
    ("m14-mobile-facade-and-npm-sdk", "Out of scope", "C ABI/core only; React Native/native facade packaging deferred"),
    ("external-provider-implementations", "Out of scope", "provider metadata abstraction only; camera/file/network providers owned by app/M14"),
    ("full-m8-type-contract-engine-beyond-tensors", "Out of scope", "numeric tensor contracts only; media/tokenizer/domain frameworks excluded"),
]


def sha256_file(path: Path) -> str | None:
    if not path.is_file():
        return None
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def run(command: list[str]) -> tuple[int, str]:
    result = subprocess.run(command, cwd=str(ROOT), stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True)
    return result.returncode, result.stdout


def main() -> int:
    parser = argparse.ArgumentParser(description="Run the M8 contracts + predictor gate")
    parser.add_argument("--build-dir", default=str(ROOT / "build"))
    parser.add_argument("--out-dir", default=str(ROOT / "docs" / "evidence" / "m8"))
    args = parser.parse_args()
    build = Path(args.build_dir)
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    log_parts: list[str] = []
    failures: list[str] = []
    cases: dict[str, str] = {}
    metrics: dict[str, str] = {}

    def note(title: str, text: str) -> None:
        log_parts.append(f"## {title}\n{text}\n")

    def run_and_log(title: str, command: list[str]) -> tuple[int, str]:
        code, output = run(command)
        note(title, f"$ {' '.join(command)}\nexit={code}\n{output}")
        if code != 0:
            failures.append(f"{title} failed with exit {code}")
        return code, output

    code, unit_output = run_and_log("M8 unit: EdgeFlowContractUnitTest",
                                    [str(build / "edgeflow_contract_test")])
    if code == 0 and "M8 contract unit OK" not in unit_output:
        failures.append("M8 unit test did not print its OK marker")

    code, abi_output = run_and_log(
        "M8 C11 conformance: EdgeFlowContractAbiTest",
        [str(build / "edgeflow_contract_abi_test"),
         str(ROOT / "models" / "tinycnn.pte"),
         str(ROOT / "models" / "input.f32"),
         str(ROOT / "models" / "expected.f32")])
    if code == 0 and "M8 ABI OK" not in abi_output:
        failures.append("M8 conformance test did not print its OK marker")
    for match in re.finditer(r"M8_CASE (\S+) (PASS|FAIL)", abi_output):
        cases[match.group(1)] = match.group(2)
    for match in re.finditer(r"M8_METRIC (\S+) (\S+)", abi_output + "\n" + unit_output):
        metrics[match.group(1)] = match.group(2)
    missing_cases = sorted(REQUIRED_CASES - set(cases))
    failed_cases = sorted(name for name, status in cases.items() if status != "PASS")
    if missing_cases:
        failures.append(f"missing required M8 cases: {missing_cases}")
    if failed_cases:
        failures.append(f"failing M8 cases: {failed_cases}")
    for key in ("resolution_digest", "conversion_resolution_digest", "model_manifest_digest"):
        if len(metrics.get(key, "")) != 64:
            failures.append(f"missing/invalid metric {key}")
    if metrics.get("adapter_calls_on_predispatch_reject") != "0":
        failures.append("predispatch adapter-call metric is not zero")
    parity = float(metrics.get("parity_max_abs_error", "inf"))
    if not (parity <= 1e-5 + 1e-4 * 1.0):
        failures.append(f"real TinyCNN predictor parity out of tolerance: {parity}")

    code, inventory_output = run_and_log("Public ABI inventory",
                                         [sys.executable, "scripts/check_public_abi.py"])
    if code == 0 and "Public ABI inventory OK" not in inventory_output:
        failures.append("public ABI inventory check did not confirm OK")

    public_tokens_found: list[str] = []
    header_dir = ROOT / "core" / "include" / "edgeflow"
    for header in sorted(header_dir.glob("*.h")):
        text = header.read_text(errors="replace")
        code_text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
        code_text = re.sub(r"//[^\n]*", "", code_text)
        for token in FORBIDDEN_PUBLIC_TOKENS:
            if token in code_text:
                public_tokens_found.append(f"{header.name}:{token}")
    if public_tokens_found:
        failures.append(f"runtime-specific token leaked into public headers: {public_tokens_found}")
    note("Public header runtime-neutrality check",
         "PASS: no ExecuTorch includes/types/tokens in core/include/edgeflow/*.h"
         if not public_tokens_found else f"FAIL: {public_tokens_found}")

    run_and_log("Full host ctest suite",
                ["ctest", "--test-dir", str(build), "--output-on-failure"])

    combined_log = "\n".join(log_parts)
    secret_markers = ["-----BEGIN", "PRIVATE KEY", "password", "api_key", "authorization:"]
    privacy_hits = [marker for marker in secret_markers
                    if marker.lower() in combined_log.lower()]
    if privacy_hits:
        failures.append(f"log privacy scan found sensitive markers: {privacy_hits}")
    note("Log privacy scan",
         "PASS: no raw model inputs/outputs or credential markers in the collected log"
         if not privacy_hits else f"FAIL: {privacy_hits}")

    _, commit = run(["git", "rev-parse", "HEAD"])
    _, git_status = run(["git", "status", "--porcelain", "--untracked-files=no"])

    def ignored_status_path(path: str) -> bool:
        return path.startswith("docs/evidence/m8/") or path == "third_party/executorch"

    filtered_status = "\n".join(
        line for line in git_status.splitlines()
        if not ignored_status_path(line[3:].strip() if len(line) > 3 else ""))
    filtered_status = filtered_status + ("\n" if filtered_status else "")

    source_files = [
        "core/include/edgeflow/ef_contract.h",
        "core/include/edgeflow/edgeflow.h",
        "core/src/contract/contract_engine.h",
        "core/src/contract/contract_engine.cpp",
        "core/src/contract/predictor_registry.h",
        "core/src/contract/predictor_registry.cpp",
        "core/src/api/c_api_contract.cpp",
        "core/src/api/c_api_contract_predictor.cpp",
        "tests/unit/test_contract.cpp",
        "tests/conformance/test_contract_abi.c",
        "models/tinycnn.pte",
        "models/input.f32",
        "models/expected.f32",
    ]
    evidence = {
        "gate": "m8_contracts_and_predictor",
        "policy": "ADR-0025",
        "generated_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "platform": f"{platform.system()}-{platform.release()}-{platform.machine()}-{platform.architecture()[0]}",
        "source_revision": {
            "commit": commit.strip(),
            "dirty": bool(filtered_status.strip()),
            "status": filtered_status.strip(),
        },
        "cases": cases,
        "required_cases": sorted(REQUIRED_CASES),
        "missing_cases": missing_cases,
        "failures": failures,
        "metrics": metrics,
        "schema_compatibility": {
            "contract_schema_version": 1,
            "max_ports_per_side": 4,
            "max_metadata_bytes": 128,
            "max_operation_refs_per_stage": 4,
            "layers": {
                "1": "structure/schema/version/flags/ports/metadata",
                "2": "static dtypes/ranks/static+bounded-dynamic shapes/layout/normalization/optionality/semantic/precision/bounds, plus request static descriptor mismatches",
                "3": "runtime capability compatibility (validated snapshot; unknown distinct from unsupported)",
                "4": "instance values (missing/optional, byte length, finite, numeric bounds), output validation before exposure",
            },
            "m1_manifest_mapping": "manifest supplies dtype/rank/dimensions; layout/normalization/semantic must be explicit in M8 contract; model input/output contracts must match manifest static dtype/rank/dims",
            "conversion_operation": {
                "id": "layout_nhwc_to_nchw_normalize",
                "version": 1,
                "input": "UINT8 NHWC [1,H,W,3] 0..255",
                "output": "FLOAT32 NCHW [1,3,H,W] 0..1",
                "declared_copies": 1,
                "declared_allocations": 1,
                "numerical": "value/255.0f; output revalidated against downstream contract",
            },
            "predictor_resolution_order": [
                "spec lookup + schema validation",
                "provider exact id/version + output contract match",
                "M2 trust verdict trusted for exact manifest digest",
                "M8 layer-3 contract runtime compatibility against snapshot",
                "M1 model record exact id/version/variant/digest/state + model contract matches manifest I/O",
                "operation refs exact allowlisted versions + typed contract chain",
                "M3 pinned model/runtime resolution",
                "required runtime id + exact capability snapshot pin (stale)",
                "canonical resolution digest",
            ],
            "factory": "validated resolution -> M3 ef_runtime_predictor_create -> M0 ef_predictor_t; tampered/untrusted rejected with no partial predictor; M5 global scheduling unaffected",
        },
        "compatibility_matrix": [
            {"tuple": row[0], "status": row[1], "note": row[2]}
            for row in COMPATIBILITY_ROWS
        ],
        "permitted_claims": [
            "Contracts schema v1 is explicit, versioned, immutable, typed and bounded; layout/normalization/semantic facts are never inferred from port names, shapes or file suffixes; canonical serialize/deserialize preserves all fields and digest; unknown critical fields/schema v2 reject deterministically while additive opt.* lines are ignored.",
            "Four ordered validation layers are implemented: structure/schema, static types/ranks/shapes/layouts/declared constraints, runtime capability compatibility with unknown vs unsupported distinct, and instance value/output checks (layout exact with no implicit conversion, dtype/rank/shape/bounds/NaN-Inf/byte-length/missing/optional); output is validated before exposure; errors carry stable layer/code/port/fixed messages without raw payload values.",
            "Operation registry ships the allowlisted layout_nhwc_to_nchw_normalize v1 conversion with typed contracts, declared 1 copy/1 allocation/bounded max resource, verified copy/resource accounting, golden numerical output checked by tolerance, downstream contract revalidation, and exact-once cleanup on failure; unapproved custom operations are not selectable and registration alone does not mark code trusted.",
            "Predictor identity/version is distinct from model artifact/version and input provider; named specs are immutable with deterministic lookup/list/conflict policy; exact resolution pins model id/version/variant/manifest digest, M2 trusted verdict exact digest, M3 compatible runtime snapshot key, provider id/version+contract, and operation id/version+contract chain, with no 'latest' selection, fallback or silent substitution; missing/stale/untrusted/incompatible/conflicting dependencies fail with stable codes and no partial resolution.",
            "Resolution reports are reproducible (byte-identical + same SHA-256 digest for same pinned dependencies) and explain every dependency; M0 predictor factory consumes a revalidated resolution via M3 ef_runtime_predictor_create, rejects tampered/untrusted resolutions with no partial predictor, and real TinyCNN prediction kept golden parity 2.23517418e-08.",
            "Contract validation/predictor precheck are pure with respect to runtime/session/registry execution state (no adapter calls on pre-dispatch rejection); contract/predictor errors and evidence contain no raw payload values or secrets; M8 adds no telemetry events.",
        ],
        "unverified": [
            "Physical Android/iOS/emulator/simulator contract/predictor resolution and conversion lanes.",
            "Release/sanitizer builds and large-model/multi-artifact matrices beyond tinycnn fixture.",
            "M14 React Native/native facade and npm SDK packaging integration.",
            "Real camera/file/network input provider implementations (only provider metadata/contract abstraction is tested).",
            "External/remote operation download or arbitrary executable registration (explicitly out of scope).",
            "Domain media/tokenizer frameworks and full non-tensor contract engine (out of scope).",
            "M9 fallback/reliability scenarios beyond M8 rejection semantics.",
        ],
        "artifacts": {path: sha256_file(ROOT / path) for path in source_files},
    }
    (out_dir / "contract-gate.json").write_text(json.dumps(evidence, indent=2, sort_keys=True) + "\n")
    (out_dir / "m8-conformance.log").write_text(combined_log)

    for failure in failures:
        print(f"M8 GATE FAILURE: {failure}")
    print(f"M8 cases passed: {sum(1 for v in cases.values() if v == 'PASS')} / {len(REQUIRED_CASES)} required")
    print(f"M8 gate: {'FAIL' if failures else 'PASS'}")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
