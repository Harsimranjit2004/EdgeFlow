#!/usr/bin/env python3
"""M14-A01/A02/A03/A04 — public surface, C ABI audit, and cross-language parity gate.

Checks that:
  * bindings/contract/public-surface.v2.json covers every public C export exactly
    once, with M0-M10 milestone ownership and 151/151 inventory parity;
  * C status enum names/values 0..19 match the canonical status table;
  * TypeScript, Kotlin and Swift bindings declare the same SDK version, status
    codes, sdkInfo and capability-report rows (no M11-M13 domains, no claims that
    gated M1-M10 language APIs are callable);
  * facade method families map to shipped C exports and tests exist.
"""
from __future__ import annotations
import json, re, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SURFACE = ROOT / "bindings/contract/public-surface.v2.json"
TS = ROOT / "bindings/react-native/src/types.ts"
TS_INDEX = ROOT / "bindings/react-native/src/index.ts"
KT = ROOT / "bindings/android/edgeflow/src/main/java/dev/edgeflow/android/EdgeFlow.kt"
SWIFT = ROOT / "bindings/ios/Sources/EdgeFlow/EdgeFlow.swift"
INVENTORY = ROOT / "docs/mobile/abi-inventory.txt"
STATUS_H = ROOT / "core/include/edgeflow/ef_status.h"

fails: list[str] = []

def check(cond: bool, msg: str) -> None:
    if not cond:
        fails.append(msg)

def canonical_rows(text: str, regex: str) -> list[tuple[str, str, str]]:
    return [(m.group(1), m.group(2), m.group(3)) for m in re.finditer(regex, text)]

def main() -> int:
    surface = json.loads(SURFACE.read_text())
    check(surface["surface"] == "edgeflow.sdk.surface.v2", "surface id")
    check(surface["sdk_version"] == "2.0.0", "surface sdk version")
    check(surface["abi_version"] == 1, "abi version")
    inv = [l.strip() for l in INVENTORY.read_text().splitlines() if l.strip() and not l.startswith("#")]
    check(len(inv) == 151 and len(set(inv)) == 151, f"inventory count {len(inv)}")
    exported = []
    for domain, info in surface["exports_by_domain"].items():
        exported.extend(info["exports"])
        check(info["exposed_in_binding"] == (info["milestone"] == "M0"),
              f"binding exposure flag {domain}")
    check(len(exported) == 151, f"surface exports {len(exported)}")
    check(len(set(exported)) == 151, "duplicate exports in surface")
    check(set(exported) == set(inv), f"surface/inventory diff {sorted(set(exported) ^ set(inv))}")
    # Header vs inventory (canonical source).
    r = subprocess.run([sys.executable, "scripts/check_public_abi.py"], cwd=str(ROOT),
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    check(r.returncode == 0 and "151 approved functions" in r.stdout,
          f"public ABI checker failed: {r.stdout.strip()}")

    status_src = STATUS_H.read_text()
    enum_map = {}
    for m in re.finditer(r"^\s*(EF_[A-Z0-9_]+)\s*=\s*(\d+)", status_src, re.M):
        enum_map[m.group(1)] = int(m.group(2))
    codes = surface["errors"]["codes"]
    check(len(codes) == 20, "expected 20 status codes")
    ts_src, ts_index, kt_src, swift_src = (p.read_text() for p in (TS, TS_INDEX, KT, SWIFT))
    check('SDK_VERSION = "2.0.0"' in ts_index, "TS SDK_VERSION")
    check('SDK_VERSION = "2.0.0"' in kt_src, "Kotlin SDK_VERSION")
    check('EDGEFLOW_SDK_VERSION = "2.0.0"' in swift_src, "Swift SDK_VERSION")
    for c in codes:
        check(enum_map.get(f"EF_{c['c_name']}") == c["code"], f"C status {c['c_name']}")
        # TS: `conflict: 12,` and name map `12: "conflict",`
        check(re.search(rf"\b{c['ts_key']}:\s*{c['code']}\b", ts_src) is not None,
              f"TS status member {c['ts_key']}={c['code']}")
        check(re.search(rf"\b{c['code']}:\s*\"{c['ts_name']}\"", ts_src) is not None,
              f"TS status name {c['code']}->{c['ts_name']}")
        check(re.search(rf"const val {c['kotlin_const']} = {c['code']}\b", kt_src) is not None,
              f"Kotlin status {c['kotlin_const']}={c['code']}")
        check(re.search(rf"static let {c['swift_const']}: Int32 = {c['code']}\b", swift_src) is not None,
              f"Swift status {c['swift_const']}={c['code']}")
    # TS statusNameFor map values for additive codes.
    for c in codes:
        if c["code"] >= 12:
            check(f'"{c["ts_name"]}"' in ts_src, f"TS additive name {c['ts_name']}")
            check(f'EdgeFlowStatus.{c["swift_const"]}' in swift_src or f'static let {c["swift_const"]}' in swift_src,
                  f"Swift additive constant {c['swift_const']}")

    canonical_rows_expected = [(r["domain"], r["milestone"], r["status"]) for r in surface["domains"]]
    ts_rows = canonical_rows(ts_index, r'domain:\s*"([^"]+)",\s*milestone:\s*"([^"]+)",\s*status:\s*"([^"]+)"')
    kt_rows = canonical_rows(kt_src, r'SdkCapability\("([^"]+)",\s*"([^"]+)",\s*"([^"]+)"')
    swift_rows = canonical_rows(swift_src, r'SdkCapability\(domain:\s*"([^"]+)",\s*milestone:\s*"([^"]+)",\s*status:\s*"([^"]+)"')
    for name, rows in (("TS", ts_rows), ("Kotlin", kt_rows), ("Swift", swift_rows)):
        check(rows == canonical_rows_expected,
              f"{name} capability rows drift: {rows} != {canonical_rows_expected}")
    check({r["milestone"] for r in surface["domains"]} == {f"M{i}" for i in range(11)},
          "domains must be M0..M10 only")
    check(not any("M11" in d or "M12" in d or "M13" in d for d in surface["exports_by_domain"]),
          "M11-M13 must not be surfaced")

    # Facade method families exist in all three language facades.
    method_tokens = {
        "abiVersion": (r"\babiVersion\b", r"\bfun abiVersion\b|\bval abiVersion\b", r"\bfunc abiVersion\b"),
        "version": (r"\bversion\b", r"\bfun version\b", r"\bfunc version\b"),
        "createEngine": (r"\bcreateEngine\b|\bEdgeFlowEngine\.create\b", r"\bfun createEngine\b|\bEdgeFlowEngine\.create\b", r"\bfunc engine\b|\bstatic func create\b"),
        "createPredictor": (r"\bcreatePredictor\b", r"\bfun createPredictor\b", r"\bfunc createPredictor\b"),
        "predict": (r"\bpredict\b", r"\bfun predict\b", r"\bfunc predict\b"),
        "submit": (r"\bsubmit\b", r"\bfun submit\b", r"\bfunc submit\b"),
        "run poll/wait/cancel": (r"\bpoll\b", r"\bfun poll\b|\bfun wait\b", r"\bfunc poll\b|\bfunc wait\b"),
        "sdkInfo": (r"\bsdkInfo\b", r"\bsdkInfo\b", r"\bsdkInfo\b"),
        "capabilityReport": (r"\bcapabilityReport\b", r"\bcapabilityReport\b", r"\bcapabilityReport\b"),
    }
    for name, (ts_re, kt_re, sw_re) in method_tokens.items():
        for lang, src, pattern in (("TS", ts_index, ts_re), ("Kotlin", kt_src, kt_re), ("Swift", swift_src, sw_re)):
            check(re.search(pattern, src) is not None, f"{lang} method family {name}")

    # Tests reference the M14 surface in all three languages.
    tests = {
        "TS": (ROOT / "bindings/react-native/test/edgeflow.test.ts", "capabilityReport"),
        "Kotlin": (ROOT / "bindings/android/edgeflow/src/test/java/dev/edgeflow/android/EdgeFlowSdkTest.kt", "capabilityReport"),
        "Swift": (ROOT / "bindings/ios/Tests/EdgeFlowTests/EdgeFlowSdkTests.swift", "capabilityReport"),
    }
    for lang, (path, token) in tests.items():
        check(path.is_file() and token in path.read_text(), f"{lang} M14 surface test")

    # Package version pins.
    pkg = json.loads((ROOT / "bindings/react-native/package.json").read_text())
    check(pkg["version"] == "2.0.0", "RN package version")
    for rel in ("bindings/android/edgeflow/build.gradle.kts", "bindings/ios/Package.swift"):
        check((ROOT / rel).is_file(), f"package file {rel}")

    # No public C++ ABI / raw pointer facade claims in canonical surface.
    text = SURFACE.read_text()
    check("No public C++ ABI" in text, "C++ ABI scope statement")
    check("raw pointers" in text, "raw pointer scope statement")
    for bad in ("M11", "M12", "M13"):
        check(bad not in " ".join(surface["nouns"]), f"surface noun {bad}")

    if fails:
        for f in fails:
            print(f"SURFACE PARITY FAILURE: {f}")
        print(f"M14 surface parity: FAIL ({len(fails)} failures)")
        return 1
    print("M14 surface parity OK: 151/151 C exports audited, 20 status codes, 11 capability rows, "
          "3 language facades parity (TS/Kotlin/Swift)")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
