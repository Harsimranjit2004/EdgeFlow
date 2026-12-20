#!/usr/bin/env python3
"""W7-A05 — mobile conformance contract guard.

The same lifecycle, error and handle contract cases (docs/mobile/conformance-cases.md)
must be exercised by the Kotlin, Swift and TypeScript facade suites. This check fails
when a case's test is missing from any suite, so the three facades cannot drift apart
silently. It runs on the host (no mobile toolchain needed).
"""
from __future__ import annotations

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

KOTLIN = "bindings/android/edgeflow/src/test/java/dev/edgeflow/android/EdgeFlowFacadeTest.kt"
SWIFT = "bindings/ios/Tests/EdgeFlowTests/EdgeFlowFacadeTests.swift"
TYPESCRIPT = "bindings/react-native/test/edgeflow.test.ts"


def marker_kotlin(name: str) -> str:
    return f"fun {name}("


def marker_swift(name: str) -> str:
    return f"func {name}("


def marker_typescript(name: str) -> str:
    return f'test("{name}"'


# case id, subject, Kotlin test name, Swift test name, TypeScript test name
CASES: list[tuple[str, str, str, str, str]] = [
    ("C01", "engine create and idempotent close releases once",
     "engineCloseIsIdempotentAndReleasesOnce",
     "testEngineCloseIsIdempotentAndReleasesOnce",
     "engine close is idempotent and releases once"),
    ("C02", "closed engine rejects locally without a native call",
     "closedEngineRejectsLocallyWithoutCallingNative",
     "testClosedEngineRejectsLocallyWithoutCallingNative",
     "closed engine rejects locally without calling native"),
    ("C03", "engine create failure maps code, status name and message",
     "engineCreateFailureCarriesCodeNameAndMessage",
     "testEngineCreateFailureCarriesCodeNameAndMessage",
     "engine create rejection maps code, statusName and message"),
    ("C04", "load/missing-module precheck before any native call",
     "loadErrorIsReportedBeforeAnyNativeCall",
     "testLoadErrorIsReportedBeforeAnyNativeCall",
     "missing native module reports loadError and rejects before any native call"),
    ("C05", "predictor spec parsed into values",
     "predictorSpecIsParsedIntoValues",
     "testPredictorSpecIsParsedIntoValues",
     "predictor spec is parsed into plain values"),
    ("C06", "predictor spec failure maps status",
     "predictorSpecFailureMapsStatus",
     "testPredictorSpecFailureMapsStatus",
     "predictor spec rejection maps status and message"),
    ("C07", "predict copies the output before release",
     "predictCopiesOutputIntoKotlinArray",
     "testPredictCopiesOutputIntoSeparateArray",
     "predict resolves with a copied Float32Array output"),
    ("C08", "predict failure maps status code and copied message",
     "predictFailureMapsStatusCodeAndCopiedMessage",
     "testPredictFailureMapsStatusCodeAndCopiedMessage",
     "predict rejection maps status code and message"),
    ("C09", "closed predictor rejects locally without a native call",
     "closedPredictorRejectsLocallyWithoutCallingNative",
     "testClosedPredictorRejectsLocallyWithoutCallingNative",
     "closed predictor rejects locally without calling native"),
    ("C10", "warm maps success and failure",
     "warmMapsSuccessAndFailure",
     "testWarmMapsSuccessAndFailure",
     "warm maps success and rejection"),
    ("C11", "submit/wait/result releases the run exactly once",
     "submitWaitResultReleasesRunExactlyOnce",
     "testSubmitWaitResultReleasesRunExactlyOnce",
     "submit, wait, result and close release the run exactly once"),
    ("C12", "run poll states and cancel mapping",
     "runPollStateAndCancelMapping",
     "testRunPollStateAndCancelMapping",
     "run poll states and cancel map cleanly"),
    ("C13", "run wait timeout is a failure, not a state",
     "runWaitTimeoutIsAFailureNotAState",
     "testRunWaitTimeoutIsAFailureNotAState",
     "run wait timeout is a rejection, not a state"),
    ("C14", "predictViaRun submit/wait/result/release pipeline",
     "predictViaRunUsesSubmitWaitResultAndReleasesRun",
     "testPredictViaRunUsesSubmitWaitResultAndReleasesRun",
     "predictViaRun uses submit, wait, result and releases the run"),
    ("C15", "worker/callback dispatch keeps blocking work off the UI/JS thread",
     "predictAsyncRunsOffCallerThreadAndDeliversOnCallbackExecutor",
     "testPredictAsyncRunsOnWorkQueueAndDeliversOnCallbackQueue",
     "predict is asynchronous and does not block the JS thread"),
    ("C16", "async predictor failure is delivered to the caller",
     "createPredictorAsyncDeliversNativeFailure",
     "testCreatePredictorAsyncDeliversNativeFailure",
     "createPredictor rejection delivers not_found with native message"),
]


def main() -> int:
    kotlin_text = (ROOT / KOTLIN).read_text(encoding="utf-8")
    swift_text = (ROOT / SWIFT).read_text(encoding="utf-8")
    typescript_text = (ROOT / TYPESCRIPT).read_text(encoding="utf-8")

    missing: list[str] = []
    for case_id, subject, kotlin, swift, typescript in CASES:
        if marker_kotlin(kotlin) not in kotlin_text:
            missing.append(f"{case_id} {subject}: Kotlin test '{kotlin}' not found in {KOTLIN}")
        if marker_swift(swift) not in swift_text:
            missing.append(f"{case_id} {subject}: Swift test '{swift}' not found in {SWIFT}")
        if marker_typescript(typescript) not in typescript_text:
            missing.append(
                f"{case_id} {subject}: TypeScript test '{typescript}' not found in {TYPESCRIPT}"
            )

    if missing:
        print("mobile conformance contract is incomplete:", file=sys.stderr)
        for line in missing:
            print(f"  - {line}", file=sys.stderr)
        return 1

    print(
        f"Mobile conformance contract OK: {len(CASES)} cases present in Kotlin, Swift and TypeScript suites"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
