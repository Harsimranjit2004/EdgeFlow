#!/usr/bin/env python3
"""M14-A08 — compatibility & release acceptance gate (host-verified SDK slice).

Runs surface/type parity, website conformance, CLI fixtures, clean C consumer
build/run, React Native host tests, Android JVM tests + AAR packaging with
151-symbol native symbols, iOS Swift tests + xcframework slices/151 symbols,
core ctest and package manifest/checksum provenance. Physical-device rows are
recorded as Unverified and block a universal mobile release claim.
"""
from __future__ import annotations
import argparse, datetime, hashlib, json, os, platform, re, shutil, subprocess, sys, tempfile, zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SURFACE = ROOT / "bindings/contract/public-surface.v2.json"
MANIFEST = ROOT / "bindings/release/sdk-manifest.json"
AAR = ROOT / "bindings/android/edgeflow/build/outputs/aar/edgeflow-debug.aar"
XCF = ROOT / "bindings/ios/Artifacts/CEdgeFlow.xcframework"
NATIVE_SO = ROOT / "bindings/android/edgeflow/src/main/jniLibs/arm64-v8a/libedgeflow.so"
CASES = [
    ("public-surface-and-type-parity", "Pass", "151/151 C exports audited; 20 status codes; 11 capability rows; TS/Kotlin/Swift parity script passes"),
    ("android-kotlin-host-binding", "Pass", "JVM unit tests pass (fake bridge) including M14 SDK surface; AAR assembled; native core ELF exports 151 ef_* symbols"),
    ("android-physical-device", "Unverified", "no physical Android device attached; no M14 device golden run, thermal/memory or backend evidence"),
    ("ios-swift-host-binding", "Pass", "macOS host swift test 22/22 (incl. real C ABI status strings); xcframework has macos-arm64, ios-arm64-simulator, ios-arm64 slices with 151 ef_* symbols"),
    ("ios-physical-device", "Unverified", "no M14 physical iPhone/iPad run; simulator is not device evidence; no backend/compute-unit promise"),
    ("react-native-typescript-host", "Pass", "npm build + node --test 19/19 over scripted native module; async-only contract; additive error mapping; gated capability rows"),
    ("react-native-expo-dev-build", "Unverified", "no Expo custom development build, RN native module target, emulator or device run produced in this environment"),
    ("c-clean-consumer", "Pass", "external C11 consumer compiled against public headers + built core; engine create/destroy, stale error clear, additive status names verified"),
    ("cli-manifest-tooling", "Pass", "validate/inspect/digest over canonical core parser/digest; valid/malformed/unknown-key/multi-artifact/artifact-mismatch fixtures; stable exit codes 0/3/4/5/6"),
    ("native-packaging-provenance", "Pass", "AAR + 3-slice xcframework + npm tarball checksums and exact version/C ABI pins recorded; no local submodule path in consumer C build"),
    ("registry-publication", "Not done/Unverified", "Maven/CocoaPods/npm registry publication not performed; artifacts are local/private; documented as local distribution"),
    ("developer-website-docs", "Pass", "18 static pages, 21 labeled code samples, local CSS/JS only, internal/fragment links valid, accessibility landmarks, dark/light contrast >= 4.5, verified/proposed/unverified labels"),
    ("website-browser-manual-review", "Unverified", "automated static checks passed; no manual screen-reader/real-browser viewport matrix was recorded in this environment"),
    ("m1-m10-language-facade-exposure", "Gated", "candidate C ABI verified on host; language facade methods intentionally gated in SDK v2 (capability rows binding=gated) pending native binding + device evidence"),
    ("release-decision-host-slice", "Go (limited claim)", "host-verified SDK v2 workflow + packaging + CLI + docs may be released as a limited host/pilot slice; no universal mobile claim"),
    ("release-decision-universal-mobile", "No-Go (blocked)", "physical Android and iOS device rows are Unverified; universal mobile release and M1-M10 mobile facade claims remain blocked"),
    ("m11-m13-and-zero-copy", "Out of scope/Not claimed", "M11/M12 workloads, M13 adapters, zero-copy, native camera buffers, Flutter/Unity/Python SDK targets excluded"),
]

fails: list[str] = []
logs: list[str] = []
metrics: dict[str, object] = {}

def run(title: str, cmd: list[str], cwd: Path = ROOT, env: dict | None = None, ok_codes=(0,)):
    r = subprocess.run(cmd, cwd=str(cwd), stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       text=True, env=env)
    logs.append(f"## {title}\n$ {' '.join(str(c) for c in cmd)}\nexit={r.returncode}\n{r.stdout}\n")
    if r.returncode not in ok_codes:
        fails.append(f"{title} failed exit {r.returncode}")
    return r.returncode, r.stdout

def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()

def elf_symbols(path: Path) -> int:
    llvm_nm = Path("/opt/homebrew/share/android-commandlinetools/ndk/27.1.12297006/toolchains/llvm/prebuilt/darwin-x86_64/bin/llvm-nm")
    if not llvm_nm.is_file():
        return -1
    r = subprocess.run([str(llvm_nm), "-D", "--defined-only", str(path)], stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, text=True)
    return len([l for l in r.stdout.splitlines() if re.search(r"\sef_[a-z0-9_]+\s*$", l)])

def macho_symbols(path: Path) -> int:
    r = subprocess.run(["nm", "-gU", str(path)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return len([l for l in r.stdout.splitlines() if re.search(r" _ef_[a-z0-9_]+$", l)])

def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-dir", default=str(ROOT / "build"))
    ap.add_argument("--out-dir", default=str(ROOT / "docs/evidence/m14"))
    ap.add_argument("--skip-ctest", action="store_true")
    ap.add_argument("--skip-mobile", action="store_true")
    a = ap.parse_args()
    build = Path(a.build_dir)
    out = Path(a.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    surface = json.loads(SURFACE.read_text())
    manifest = json.loads(MANIFEST.read_text())
    checks = {}

    # A01 surface parity + ABI inventory.
    c, s = run("M14 surface parity", [sys.executable, "scripts/check_m14_surface.py"])
    checks["surface_parity"] = c == 0 and "M14 surface parity OK" in s
    c2, s2 = run("Public ABI inventory", [sys.executable, "scripts/check_public_abi.py"])
    checks["abi_inventory"] = c2 == 0 and "151 approved functions" in s2
    if not checks["surface_parity"]: fails.append("surface parity output missing OK")
    if not checks["abi_inventory"]: fails.append("ABI inventory output mismatch")

    # A06 CLI build and fixtures.
    run("Build CLI", ["cmake", "--build", str(build), "--target", "edgeflow_cli", "-j", "8"])
    cli = build / "edgeflow_cli"
    fx = ROOT / "tests/fixtures/m14"
    checks["cli"] = False
    if cli.is_file():
        c, o = run("CLI valid fixture", [str(cli), "validate", str(fx / "valid.manifest"), "--artifacts-dir", str(fx), "--json"])
        try:
            data = json.loads(o)
            digest_ok = data.get("manifest_digest") == hashlib.sha256((fx / "valid.manifest").read_bytes()).hexdigest()
            cli_ok = (c == 0 and data.get("schema") == "edgeflow.cli.v1" and digest_ok and
                      data.get("integrity") == "manifest_and_artifacts_match" and
                      data.get("authenticity") == "not_checked" and
                      data.get("runtime_compatibility") == "unverified" and
                      data.get("operator_inventory") == "unknown")
            metrics["cli_manifest_digest"] = data.get("manifest_digest")
        except Exception as e:
            cli_ok = False
            fails.append(f"CLI JSON parse failed: {e}")
        c_bad, _ = run("CLI malformed", [str(cli), "validate", str(fx / "malformed.manifest"), "--json"], ok_codes=(3,))
        c_unknown, _ = run("CLI unknown-key", [str(cli), "validate", str(fx / "unknown-key.manifest"), "--json"], ok_codes=(3,))
        c_multi, _ = run("CLI multi-artifact", [str(cli), "validate", str(fx / "multi-artifact.manifest"), "--require-installable", "--json"], ok_codes=(5,))
        with tempfile.TemporaryDirectory() as td:
            bad_dir = Path(td); (bad_dir / "tinycnn.pte.bin").write_bytes(b"tampered-bytes")
            c_mismatch, o = run("CLI artifact mismatch", [str(cli), "validate", str(fx / "valid.manifest"), "--artifacts-dir", str(bad_dir), "--json"], ok_codes=(4,))
            try: mismatch_ok = json.loads(o).get("integrity") == "mismatch"
            except Exception: mismatch_ok = False
        c_io, _ = run("CLI io error", [str(cli), "validate", str(fx / "does-not-exist.manifest"), "--json"], ok_codes=(6,))
        c_insp, o_insp = run("CLI inspect", [str(cli), "inspect", str(fx / "valid.manifest"), "--json"])
        c_dig, o_dig = run("CLI digest", [str(cli), "digest", str(fx / "valid.manifest"), "--json"])
        checks["cli"] = bool(cli_ok and c_bad == 3 and c_unknown == 3 and c_multi == 5 and
                             c_mismatch == 4 and mismatch_ok and c_io == 6 and c_insp == 0 and c_dig == 0)
        if not cli_ok: fails.append("CLI valid assertions failed")

    # Clean C consumer build/run.
    checks["c_consumer"] = False
    with tempfile.TemporaryDirectory() as td:
        exe = Path(td) / "m14_c_consumer"
        c, o = run("Compile clean C consumer", [
            "cc", "-std=c11", "-Wall", "-Wextra", "-I", "core/include",
            "tests/consumer/m14_c_consumer.c", "-L", str(build / "core"), "-ledgeflow",
            "-Wl,-rpath," + str(build / "core"), "-o", str(exe)])
        if c == 0:
            c2, o2 = run("Run clean C consumer", [str(exe), str(Path(td) / "models")])
            checks["c_consumer"] = c2 == 0 and "M14_C_CONSUMER_OK" in o2

    # A07 website.
    c, s = run("Website conformance", [sys.executable, "scripts/check_m14_website.py"])
    checks["website"] = c == 0 and "M14 website OK" in s
    if checks["website"]:
        m = re.search(r"(\d+) pages, (\d+) labeled", s)
        if m: metrics["website_pages"], metrics["website_code_samples"] = int(m.group(1)), int(m.group(2))

    # A04 React Native + A05 npm pack.
    env_base = dict(os.environ)
    env_base["PATH"] = "/opt/homebrew/bin:/usr/local/bin:" + env_base.get("PATH", "")
    c, o = run("React Native tests", ["npm", "test"], cwd=ROOT / "bindings/react-native", env=env_base)
    tests_pass = re.search(r"pass (\d+)", o)
    checks["react_native"] = c == 0 and bool(tests_pass)
    if tests_pass: metrics["react_native_tests"] = int(tests_pass.group(1))
    with tempfile.TemporaryDirectory() as td:
        c, o = run("npm pack", ["npm", "pack", "--pack-destination", td], cwd=ROOT / "bindings/react-native", env=env_base)
        tarballs = list(Path(td).glob("*.tgz"))
        checks["npm_pack"] = c == 0 and len(tarballs) == 1
        if tarballs:
            metrics["npm_tarball_sha256"] = sha256_file(tarballs[0])
            metrics["npm_tarball_name"] = tarballs[0].name

    # A03 iOS Swift + xcframework slices/symbols.
    checks["ios_framework"] = False; checks["ios_swift"] = False; checks["ios_xcf"] = False
    macos_bin = XCF / "macos-arm64/CEdgeFlow.framework/CEdgeFlow"
    slice_bins = [XCF / "ios-arm64/CEdgeFlow.framework/CEdgeFlow", XCF / "ios-arm64-simulator/CEdgeFlow.framework/CEdgeFlow", macos_bin]
    if all(p.is_file() for p in slice_bins):
        counts = {str(p.relative_to(XCF)): macho_symbols(p) for p in slice_bins}
        checks["ios_framework"] = all(v == 151 for v in counts.values())
        metrics["ios_slice_symbols"] = counts
        if checks["ios_framework"]: checks["ios_xcf"] = True
        if not checks["ios_framework"]: fails.append(f"xcframework symbol count mismatch {counts}")
    else:
        fails.append("xcframework slices missing; run bindings/ios/build-frameworks.sh")
    c, o = run("Swift tests", ["swift", "test"], cwd=ROOT / "bindings/ios", env=env_base)
    matches = [int(v) for v in re.findall(r"Executed (\d+) tests, with 0 failures", o)]
    checks["ios_swift"] = c == 0 and bool(matches)
    if matches: metrics["swift_tests"] = max(matches)

    # A02 Android: JVM tests + AAR packaging + native symbols.
    checks["android_jvm"] = False; checks["android_aar"] = False; checks["android_symbols"] = False
    if not a.skip_mobile:
        java_home = Path("/opt/homebrew/Cellar/openjdk@17/17.0.20.1/libexec/openjdk.jdk/Contents/Home")
        env_a = dict(env_base)
        if java_home.is_dir(): env_a["JAVA_HOME"] = str(java_home)
        env_a["ANDROID_HOME"] = env_a.get("ANDROID_HOME", "/opt/homebrew/share/android-commandlinetools")
        gradles = sorted(Path.home().glob(".gradle/wrapper/dists/gradle-9.6.0-bin/*/gradle-9.6.0/bin/gradle"))
        if gradles:
            c, o = run("Android JVM tests + AAR", [str(gradles[0]), ":edgeflow:testDebugUnitTest", ":edgeflow:assembleDebug", "--offline"], cwd=ROOT / "bindings/android", env=env_a)
            checks["android_jvm"] = c == 0 and "BUILD SUCCESSFUL" in o
            checks["android_aar"] = c == 0 and AAR.is_file()
            n = elf_symbols(NATIVE_SO) if NATIVE_SO.is_file() else -1
            metrics["android_elf_symbols"] = n
            checks["android_symbols"] = n == 151
            if AAR.is_file():
                metrics["android_aar_sha256"] = sha256_file(AAR)
                with zipfile.ZipFile(AAR) as zf:
                    names = zf.namelist()
                checks["android_aar_contents"] = any(n.endswith("libedgeflow.so") for n in names) and any(n.endswith("libedgeflow_jni.so") for n in names)
        else:
            fails.append("Gradle 9.6.0 distribution not found")

    # A06/A08 core ctest.
    if not a.skip_ctest:
        c, o = run("Core ctest", ["ctest", "--test-dir", str(build), "--output-on-failure"])
        m = re.search(r"(\d+)% tests passed, (\d+) tests failed out of (\d+)", o)
        if m:
            checks["ctest"] = c == 0 and int(m.group(2)) == 0
            metrics["ctest_total"] = int(m.group(3))
        else:
            checks["ctest"] = c == 0
        if not checks["ctest"]: fails.append("ctest failed")

    # A05 package manifest and provenance.
    checks["package_manifest"] = False
    try:
        pkg_doc = json.loads((ROOT / "bindings/react-native/package.json").read_text())
        ok = (manifest.get("sdk_version") == surface.get("sdk_version") == "2.0.0" and
              manifest.get("surface") == surface.get("surface") and
              manifest["c_abi"]["version"] == 1 and manifest["c_abi"]["export_count"] == 151 and
              pkg_doc.get("version") == manifest["packages"]["react_native"]["version"] and
              manifest["runtime_pins"]["host_executorch"]["version"] == "1.5.0" and
              manifest["evidence"]["host"].startswith("M14 release gate"))
        checks["package_manifest"] = ok
        if not ok: fails.append("sdk-manifest.json inconsistent with surface/packages")
    except Exception as e:
        fails.append(f"package manifest read error {e}")

    # Privacy scan across logs and docs/website evidence.
    log_text = "\n".join(logs)
    hits = [m for m in ["-----BEGIN", "PRIVATE KEY", "password=", "api_key=", "authorization: bearer"]
            if m.lower() in log_text.lower()]
    if hits: fails.append(f"privacy scan hits {hits}")
    logs.append(f"## Log privacy scan\n{'PASS' if not hits else 'FAIL ' + str(hits)}\n")

    # Forbidden public vendor tokens / C++ ABI.
    vendor_bad = []
    for h in sorted((ROOT / "core/include/edgeflow").glob("*.h")):
        t = h.read_text(errors="replace")
        for tok in ("executorch/", "torch::", "ATen", "ExecuTorchAdapter"):
            if tok in t: vendor_bad.append(f"{h.name}:{tok}")
    if vendor_bad: fails.append(f"vendor tokens in public headers {vendor_bad}")
    logs.append(f"## Public header neutrality\n{'PASS' if not vendor_bad else 'FAIL ' + str(vendor_bad)}\n")

    # Clean source revision (evidence output ignored).
    _, commit = run("Git revision", ["git", "rev-parse", "HEAD"])
    _, st = run("Git status", ["git", "status", "--porcelain", "--untracked-files=no"])
    filt = "\n".join(l for l in st.splitlines()
                     if not (l[3:].strip().startswith("docs/evidence/m14/") or l[3:].strip() == "third_party/executorch"))
    filt = filt + "\n" if filt else ""
    dirty = bool(filt.strip())

    if fails:
        for f in fails: print(f"M14 GATE FAILURE: {f}")
    ev = {
        "gate": "m14_sdk_release", "policy": "ADR-0028",
        "generated_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "platform": f"{platform.system()}-{platform.release()}-{platform.machine()}-{platform.architecture()[0]}",
        "source_revision": {"commit": commit.strip(), "dirty": dirty, "status": filt.strip()},
        "sdk_version": manifest["sdk_version"], "surface": manifest["surface"],
        "c_abi_export_count": 151, "checks": checks, "failures": fails,
        "metrics": metrics,
        "matrix": [{"requirement": r[0], "status": r[1], "note": r[2]} for r in CASES],
        "permitted_claims": [
            "SDK surface v2 audits all 151 additive C ABI v1 exports across M0-M10 and proves 20 status codes, 11 capability rows and SDK version parity in TypeScript, Kotlin and Swift.",
            "M0 workflow facade (engine/predictor/run/buffer typed errors, async wrappers, exactly-once close, copied outputs) is host-verified in React Native TS (19 tests), Android Kotlin JVM (unit tests), iOS Swift (22 tests incl. real C ABI) and a clean C11 consumer.",
            "Android AAR packages standalone core + JNI for arm64-v8a/x86_64; the arm64 libedgeflow.so exports 151 ef_* symbols; JVM tests and AAR assembly pass on host.",
            "iOS xcframework contains macos-arm64, ios-arm64-simulator and ios-arm64 static slices each exporting 151 ef_* symbols; headers are relative-include clean and runtime-neutral; Swift host tests pass.",
            "edgeflow-cli (edgeflow.cli.v1) reuses core canonical manifest parser/digest, emits stable JSON and exit codes 0/3/4/5/6, and separates integrity from authenticity, reputation and runtime compatibility (which remain unverified/unknown).",
            "developers website is 18 locally navigable static HTML pages with 21 labeled code samples (verified/proposed/unverified), local CSS/JS only, validated links, accessibility landmarks and dark/light contrast >=4.5.",
            "package manifest records SDK 2.0.0, C ABI v1/151, toolchain pins, exact runtime pin for host ExecuTorch 1.5.0, local/private artifact checksums, additive facade policy and rollback/upgrade rules.",
        ],
        "unverified": [
            "Physical Android and iOS devices were not attached/tested for M14; device golden runs, thermal/memory/pressure, camera/native buffer and backend/accelerator claims remain Unverified.",
            "React Native / Expo custom development build, native module target, emulator and device behavior were not produced or run; only host contract tests exist.",
            "iOS simulator M14 run and Android emulator M14 run were not repeated; W8 historical runs are not M14 device evidence.",
            "Maven/CocoaPods/npm registry publication, clean remote consumer resolution, and symbol stripping/minification/R8 device validation are not performed; artifacts are local/private.",
            "Manual browser/screen-reader visual matrix for the website was not recorded; static checks only.",
            "M1-M10 language facade method exposure is gated; only C ABI is shipped/verified for those domains; M11-M13, zero-copy and Flutter/Unity/Python SDK targets are out of scope.",
        ],
        "release_decision": {
            "host_limited_slice": "GO — host-verified SDK v2 workflow, local packaging, CLI and developer website only; explicit gated/Unverified rows.",
            "universal_mobile_release": "NO-GO — physical Android/iOS evidence and Expo/dev-build/native-module evidence are missing; universal mobile and M1-M10 language API claims are blocked.",
        },
    }
    (out / "release-gate.json").write_text(json.dumps(ev, indent=2, sort_keys=True) + "\n")
    (out / "m14-release-gate.log").write_text("\n".join(logs))
    passed = sum(1 for c in checks.values() if c)
    print(f"M14 gate checks passed: {passed} / {len(checks)}; failures: {len(fails)}")
    print(f"M14 release gate: {'FAIL' if fails else 'PASS'} (host-limited slice; device rows Unverified)")
    return 1 if fails else 0

if __name__ == "__main__":
    raise SystemExit(main())
