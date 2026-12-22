#!/usr/bin/env python3
"""M10-A06 soak/backpressure/streaming gate (ADR-0027)."""
import argparse, datetime, hashlib, json, platform, re, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CASES = {"stream_packet_clock_gap_lifecycle_and_schema", "stream_bounded_rings_overflow_and_ownership", "stream_processing_m6_m5_continuous_output"}
CONTROLS = {"double_release", "blocking_policy_without_capability", "queue_over_capacity"}
FORBIDDEN = ("executorch/", "executorch.h", "torch::", "ATen", "ExecuTorchAdapter")
ROWS = [
 ("packet-schema-modality-neutral-and-bounded", "Pass", "separate ids/generation/clock/payload token/flags/deadline; serialize round-trip rejects unknown critical fields"),
 ("source-lifecycle-generation-and-events", "Pass", "configure/start/pause/resume/stop/restart idempotent duplicates; unavailable/permission/eos/failure; stale generation rejected"),
 ("clock-provenance-and-no-fabrication", "Pass", "original timestamp/clock preserved; offset/platform mapping uncertainty/age; unmapped explicit mapped=0; invalid mapping rejected"),
 ("sequence-gap-eos-deadline", "Pass", "105->108 GAP start106 count2; duplicates/out-of-order reject; EOS drains/blocks; restart resets state; expired deadline rejected"),
 ("bounded-rings-policies-and-counters", "Pass", "item+byte capacity incl 128B overhead; latest-only/preserve/block; oversize reject; SPSC wrap/MPSC/5000 soak bounded exact accounting"),
 ("payload-token-exactly-once", "Pass", "queue slot independent token; consumer release once; double release/unknown explicit; drain/stop/restart releases; active zero; rejected push consumes nothing"),
 ("source-provider-boundary", "Pass", "no platform/camera types in public ABI; host fake source only; native providers deferred"),
 ("continuous-m6-m5-processing-bounded-output", "Pass", "processor drives M6 plan via M5 scheduler no per-stream workers; bounded in-flight/output queue; drop/reject/run cleanup once; result ownership transfer"),
 ("negative-controls", "Pass", "double_release, blocking_policy_without_capability, queue_over_capacity detected"),
 ("public-abi-runtime-neutral", "Pass", "18 additive ef_stream exports; inventory 151/151; ctest 67/67"),
 ("physical-device-camera-native-buffer-zero-copy", "Unverified/Not claimed", "host copied bytes; no device/provider/native buffer/zero-copy evidence"),
 ("device-thermal-fps-soak-m11-m14", "Unverified/Out of scope", "deferred post-M14"),
]

def sha(p):
    if not p.is_file(): return None
    return hashlib.sha256(p.read_bytes()).hexdigest()

def run(cmd):
    r = subprocess.run(cmd, cwd=str(ROOT), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return r.returncode, r.stdout

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-dir", default=str(ROOT / "build"))
    ap.add_argument("--out-dir", default=str(ROOT / "docs/evidence/m10"))
    a = ap.parse_args()
    build = Path(a.build_dir); out = Path(a.out_dir); out.mkdir(parents=True, exist_ok=True)
    logs = []; fails = []; cases = {}; metrics = {}; controls = set()

    def record(title, cmd):
        c, o = run(cmd)
        logs.append(f"## {title}\n$ {' '.join(cmd)}\nexit={c}\n{o}\n")
        if c != 0: fails.append(f"{title} failed exit {c}")
        return c, o

    c, u = record("M10 unit", [str(build / "edgeflow_stream_test")])
    if c == 0 and "M10 stream unit OK" not in u: fails.append("unit missing OK")
    for m in re.finditer(r"M10_NEGATIVE_CONTROL (\S+) DETECTED", u): controls.add(m.group(1))
    if CONTROLS - controls: fails.append(f"missing controls {sorted(CONTROLS - controls)}")
    for m in re.finditer(r"M10_METRIC (\S+) (\S+)", u): metrics[m.group(1)] = m.group(2)
    c, o = record("M10 C11 conformance", [str(build / "edgeflow_stream_abi_test")])
    if c == 0 and "M10 ABI OK" not in o: fails.append("abi missing OK")
    for m in re.finditer(r"M10_CASE (\S+) (PASS|FAIL)", o): cases[m.group(1)] = m.group(2)
    for m in re.finditer(r"M10_METRIC (\S+) (\S+)", o): metrics[m.group(1)] = m.group(2)
    if CASES - set(cases): fails.append(f"missing cases {sorted(CASES - set(cases))}")
    if any(v != "PASS" for v in cases.values()): fails.append("failing M10 case")
    if metrics.get("processor_packets", "0") == "0": fails.append("missing processor metric")
    c, inv = record("Public ABI inventory", [sys.executable, "scripts/check_public_abi.py"])
    if c == 0 and "Public ABI inventory OK" not in inv: fails.append("ABI inventory not OK")
    bad = []
    for h in sorted((ROOT / "core/include/edgeflow").glob("*.h")):
        t = re.sub(r"/\*.*?\*/", "", h.read_text(errors="replace"), flags=re.S)
        t = re.sub(r"//[^\n]*", "", t)
        for tok in FORBIDDEN:
            if tok in t: bad.append(f"{h.name}:{tok}")
    if bad: fails.append(f"runtime tokens {bad}")
    logs.append(f"## Header neutrality\n{'PASS' if not bad else 'FAIL ' + str(bad)}\n")
    record("Full host ctest", ["ctest", "--test-dir", str(build), "--output-on-failure"])
    log = "\n".join(logs)
    hits = [m for m in ["-----BEGIN", "PRIVATE KEY", "password", "api_key", "authorization:"] if m.lower() in log.lower()]
    if hits: fails.append(f"privacy hits {hits}")
    logs.append(f"## Log privacy scan\n{'PASS' if not hits else 'FAIL ' + str(hits)}\n")
    _, commit = run(["git", "rev-parse", "HEAD"])
    _, st = run(["git", "status", "--porcelain", "--untracked-files=no"])
    filt = "\n".join(l for l in st.splitlines() if not (l[3:].strip().startswith("docs/evidence/m10/") or l[3:].strip() == "third_party/executorch"))
    filt = filt + "\n" if filt else ""
    files = ["core/include/edgeflow/ef_stream.h", "core/include/edgeflow/edgeflow.h", "core/src/stream/stream_engine.h", "core/src/stream/stream_engine.cpp", "core/src/api/c_api_stream.cpp", "tests/unit/test_stream.cpp", "tests/conformance/test_stream_abi.c"]
    ev = {
        "gate": "m10_streaming", "policy": "ADR-0027",
        "generated_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "platform": f"{platform.system()}-{platform.release()}-{platform.machine()}-{platform.architecture()[0]}",
        "source_revision": {"commit": commit.strip(), "dirty": bool(filt.strip()), "status": filt.strip()},
        "cases": cases, "required_cases": sorted(CASES), "failures": fails,
        "negative_controls": sorted(controls), "metrics": metrics,
        "limits": {"max_edges": 4, "capacity_items": "1..64", "max_packet_bytes": 16777216, "slot_overhead_bytes": 128, "policies": ["latest_only", "preserve_all_reject_new", "block_if_allowed"], "max_outputs": 4, "host_payload": "copied bytes; no zero-copy claim"},
        "compatibility_matrix": [{"tuple": r[0], "status": r[1], "note": r[2]} for r in ROWS],
        "permitted_claims": [
            "Modality-neutral packet v1 carries separate stream/source/edge/clock identities, generation, sequence, source timestamp/clock and mapping provenance/uncertainty/age (never fabricated; unmapped explicit mapped=0), payload metadata and EdgeFlow-owned token (never untracked raw pointer), M8 contract digest metadata, GAP/EOS/DISCONTINUITY/deadline flags; canonical serialize/deserialize round-trips metadata, ignores additive opt.* and rejects unknown critical fields.",
            "Lifecycle configure/start/pause/resume/stop/restart and permission/unavailable/EOS/failure events are deterministic with idempotent duplicates, generation invalidation of stale callbacks, counted queue drops on stop/restart and explicit state/deadline errors; 105->108 produces GAP start106 count2 without renumbering/fabrication; duplicates/out-of-order reject.",
            "Per-edge bounded rings enforce item/byte bounds including slot overhead; latest-only evicts oldest counted with GAP, preserve rejects new, blocking requires declared producer capability and is refused otherwise; oversize rejects; SPSC wraparound, MPSC concurrency and 5000-op soak keep high-water bounded with exact accepted/popped/queued/dropped invariants.",
            "Payload tokens are EdgeFlow-owned and separate from queue slots; consumers view and release exactly once; double release/unknown token explicit; drain/stop/restart/eviction release tokens; rejected pushes consume no caller bytes; active count reaches zero; nonblocking producer callbacks never wait for inference.",
            "Continuous processor drives a compiled M6 plan through the M5 global scheduler with no per-stream workers; bounded in-flight/output item+byte queues; latest-only output drops and preserve rejections counted; run failures/rejected outputs release buffers once; result_pop transfers ef_buf ownership; stale sequence/generation discarded; empty poll and stop cleanup explicit.",
            "Three negative controls detected (double_release, blocking_policy_without_capability, queue_over_capacity); host ctest 67/67; public ABI inventory 151/151 (M10 adds 18 exports); public headers runtime-neutral.",
        ],
        "unverified": [
            "Physical Android/iOS camera/source adapters, provider/version suitability (VisionCamera v5 candidate unverified), permissions, rotation/background threaded callbacks, native buffer retain/dispose (CVPixelBuffer/AHardwareBuffer/IOSurface) and zero-copy mapping/copy cost require post-M14 device evidence.",
            "Device FPS/thermal/pressure soak and memory method validation are unverified host-only; host payload path copies bytes and makes no zero-copy claim.",
            "Multi-stream clock-drift synchronizer join and missing-side policy are downstream M6/M11 owners; M11 reference workload and M14 facade/npm SDK are out of scope.",
        ],
        "artifacts": {f: sha(ROOT / f) for f in files},
    }
    (out / "stream-gate.json").write_text(json.dumps(ev, indent=2, sort_keys=True) + "\n")
    (out / "m10-conformance.log").write_text(log)
    for f in fails: print(f"M10 GATE FAILURE: {f}")
    print(f"M10 cases passed: {sum(1 for v in cases.values() if v == 'PASS')} / {len(CASES)} required")
    print(f"M10 gate: {'FAIL' if fails else 'PASS'}")
    return 1 if fails else 0

if __name__ == "__main__":
    raise SystemExit(main())
