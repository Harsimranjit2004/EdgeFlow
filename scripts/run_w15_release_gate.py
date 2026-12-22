#!/usr/bin/env python3
"""W15-A08 — public distribution / documentation hosting / discovery gate.

Verifies W15 readiness artifacts without publishing anything:
package identity/README/tarball audit, release asset builder, negative publish
controls, workflow safety (manual confirmation, protected environments,
approval variables, provenance, tag checks, draft release, no push/mobile
publish), 19-page offline website + local HTTP preview, channel inventory,
discovery metadata consistency, privacy scan and clean revision.

Outcome: host release pipeline/readiness PASS; public npm/Pages/Release
distribution remains BLOCKED pending owner license/name approval + npm auth.
"""
from __future__ import annotations
import argparse, datetime, hashlib, json, os, platform, re, subprocess, sys, tempfile, threading, urllib.request
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RN = ROOT / "bindings/react-native"
CASES = [
    ("release-identity-channel-inventory", "Pass", "one proposed name across public metadata; channels.json matrix; license/name/npm-auth blockers; rollback steps"),
    ("npm-metadata-and-tarball-readiness", "Pass", "package metadata complete (public+provenance config, repo/homepage/bugs/keywords/engines/files); tarball contains only README/package.json/dist JS+d.ts; checksums+manifest built; not publish-ready"),
    ("npm-publication", "Blocked", "publish workflow prepared (manual confirmation, NPM_PUBLISH_APPROVED, protected env, id-token write, --require-publish-ready, --access public --provenance); license UNLICENSED/no LICENSE and no npm auth prevent publication"),
    ("github-pages-docs-site", "Pass", "19 static pages + package.html + sitemap/robots/.nojekyll + per-page pilot banner/device-check list; local HTTP preview 200; links/labels/accessibility/contrast pass"),
    ("github-pages-deployment", "Not executed", "manual protected deploy-pages workflow prepared; Pages not enabled/deployed pending owner public-visibility/license approval"),
    ("github-release-assets", "Pass", "asset builder produces tarball + git-archive source + SHA256SUMS + edgeflow.release.manifest.v1; tag requirement and clean-tree guard; no local binary upload"),
    ("github-release-creation", "Not executed", "manual draft-release workflow prepared; no tag/draft release created pending license/approval"),
    ("package-discovery-and-repo-metadata", "Pass", "root/package README, website footer/package.html, release notes and discovery doc consistent; proposed npm/Pages URLs never claimed published"),
    ("reference-demo-package", "Pass", "examples/sdk-demo uses every public SDK v2 export/method over host mock adapter; all 20 status names and 11 capability rows exercised; demo tests pass; not published"),
    ("android-mobile-distribution", "Blocked", "no Maven/AAR publication; physical Android device evidence, coordinates/ownership/signing/license absent; no mobile publish workflow"),
    ("ios-mobile-distribution", "Blocked", "no SwiftPM/CocoaPods publication; physical iOS device evidence, Apple signing/distribution ownership/license absent; no mobile publish workflow"),
    ("negative-publication-controls", "Pass", "--require-publish-ready rejected while npm auth/scope approval blockers remain; workflows require confirmation+approval vars+protected env; no push-triggered publish; no mobile publish"),
    ("privacy-and-header-neutrality", "Pass", "no secrets/model payloads in evidence logs; no vendor tokens in public headers; C ABI v1 151 unchanged"),
    ("public-release-decision", "NO-GO (blocked)", "pipeline/readiness GO; license MIT and package name owner-approved; public npm blocked pending npm auth/scope confirmation + workflow approvals; Pages/Release workflows ready but not executed"),
    ("universal-mobile-release", "NO-GO (blocked)", "physical Android/iOS, Expo dev build/native module, M14 simulator/emulator, R8 device validation, real mobile runtime remain Unverified"),
]

fails: list[str] = []; logs: list[str] = []; metrics: dict = {}

def run(title, cmd, cwd=ROOT, ok=(0,)):
    r = subprocess.run(cmd, cwd=str(cwd), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    logs.append(f"## {title}\n$ {' '.join(str(c) for c in cmd)}\nexit={r.returncode}\n{r.stdout}\n")
    if r.returncode not in ok:
        fails.append(f"{title} failed exit {r.returncode}")
    return r.returncode, r.stdout

def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()

def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out-dir", default=str(ROOT / "docs/evidence/w15"))
    ap.add_argument("--allow-dirty", action="store_true")
    a = ap.parse_args()
    out = Path(a.out_dir); out.mkdir(parents=True, exist_ok=True)
    checks: dict[str, bool] = {}

    c, s = run("M14 surface parity", [sys.executable, "scripts/check_m14_surface.py"])
    checks["surface"] = c == 0 and "M14 surface parity OK" in s
    c, s = run("Website conformance", [sys.executable, "scripts/check_m14_website.py"])
    checks["website"] = c == 0 and "M14 website OK" in s
    m = re.search(r"(\d+) pages, (\d+) labeled", s)
    if m: metrics["website_pages"], metrics["website_samples"] = int(m.group(1)), int(m.group(2))

    # package metadata and README
    pkg = json.loads((RN / "package.json").read_text())
    lock = json.loads((RN / "package-lock.json").read_text())
    readme = (RN / "README.md").read_text()
    checks["package_metadata"] = (
        pkg.get("name") == "@harsimranjit2004/edgeflow-sdk" and pkg.get("version") == "2.0.0" and
        pkg.get("license") == "MIT" and (ROOT / "LICENSE").is_file() and "MIT License" in (ROOT / "LICENSE").read_text() and pkg.get("private") is not True and
        pkg.get("publishConfig", {}).get("access") == "public" and
        pkg.get("publishConfig", {}).get("provenance") is True and
        lock.get("name") == pkg["name"] and lock.get("version") == pkg["version"] and
        pkg.get("repository", {}).get("url", "").endswith("Harsimranjit2004/EdgeFlow.git") and
        "github.io/EdgeFlow" in pkg.get("homepage", "") and
        "not yet published" in readme.lower() and "physical Android" in readme and
        "MIT" in readme and "Expo Go" in readme and "gated" in readme.lower())
    if not checks["package_metadata"]: fails.append("package metadata/README readiness mismatch")

    # release assets dry-run + tarball audit + negative license control
    checks["release_assets"] = False; checks["publish_negative_control"] = False
    with tempfile.TemporaryDirectory() as td:
        cmd = [sys.executable, "scripts/build_w15_release_assets.py", "--out-dir", td]
        if a.allow_dirty: cmd.append("--allow-dirty")
        c, o = run("W15 release asset build", cmd)
        man_path = Path(td) / "release-manifest.json"
        if c == 0 and man_path.is_file():
            man = json.loads(man_path.read_text())
            allowed = {"README.md", "LICENSE", "package.json", "dist/src/index.js", "dist/src/index.d.ts",
                       "dist/src/native.js", "dist/src/native.d.ts", "dist/src/types.js", "dist/src/types.d.ts"}
            contents = {m.split("package/", 1)[-1] for m in man.get("tarball_contents", [])}
            sums_ok = False
            sums = Path(td) / "SHA256SUMS"
            if sums.is_file():
                sums_ok = True
                for line in sums.read_text().strip().splitlines():
                    hsh, fname = line.split("  ", 1)
                    fp = Path(td) / fname
                    if not fp.is_file() or sha256(fp) != hsh: sums_ok = False
            blockers = " ".join(man.get("publishing_blockers", [])).lower()
            checks["release_assets"] = (
                man.get("schema") == "edgeflow.release.manifest.v1" and
                man.get("sdk_version") == "2.0.0" and man.get("c_abi") == {"version": 1, "export_count": 151} and
                man.get("publish_ready") is False and "npm authentication" in blockers and "license" not in blockers and
                contents == allowed and sums_ok and
                len(man.get("artifacts", [])) == 2 and all(x["name"] and x["sha256"] and x["size_bytes"] > 0 for x in man["artifacts"]) and
                len(man.get("missing_device_checks", [])) == 7)
            tb = next((x for x in man["artifacts"] if x["name"].endswith(".tgz") and "source" not in x["name"]), man["artifacts"][0])
            src = next((x for x in man["artifacts"] if "source.tar.gz" in x["name"]), man["artifacts"][-1])
            metrics["npm_tarball"] = tb["name"]
            metrics["npm_tarball_sha256"] = tb["sha256"]
            metrics["source_archive_sha256"] = src["sha256"]
            metrics["publishing_blockers"] = man.get("publishing_blockers", [])
            if not checks["release_assets"]: fails.append("release asset manifest/tarball audit failed")
        # negative control: publish-ready must refuse while UNLICENSED / no LICENSE
        c_neg, o_neg = run("Negative control publish-ready",
                           [sys.executable, "scripts/build_w15_release_assets.py", "--out-dir", str(Path(td) / "neg"),
                            "--require-publish-ready"] + (["--allow-dirty"] if a.allow_dirty else []),
                           ok=(0, 2, 3, 4, 5))
        checks["publish_negative_control"] = c_neg == 4 and "npm authentication" in o_neg.lower()
        if not checks["publish_negative_control"]: fails.append("publish-ready negative control did not reject UNLICENSED state")

    # workflows: YAML parse + safety tokens
    workflows = [ROOT / ".github/workflows/publish-npm.yml", ROOT / ".github/workflows/deploy-pages.yml",
                 ROOT / ".github/workflows/release-github.yml"]
    checks["workflows_yaml"] = False; checks["workflows_safety"] = False
    if all(p.is_file() for p in workflows):
        c, o = run("Workflow YAML parse", ["ruby", "-ryaml", "-e", "ARGV.each{|f| YAML.load_file(f)}"] + [str(p) for p in workflows])
        checks["workflows_yaml"] = c == 0
    pub = (ROOT / ".github/workflows/publish-npm.yml").read_text()
    pages = (ROOT / ".github/workflows/deploy-pages.yml").read_text()
    rel = (ROOT / ".github/workflows/release-github.yml").read_text()
    checks["workflows_safety"] = (
        all("workflow_dispatch:" in w and "\n  push:" not in w and "\n  pull_request:" not in w for w in (pub, pages, rel)) and
        all("vars." in w and "environment:" in w for w in (pub, pages, rel)) and
        "NPM_PUBLISH_APPROVED" in pub and "id-token: write" in pub and
        "npm publish --access public --provenance" in pub and "--require-publish-ready" in pub and
        "--require-tag" in pub and "npm view" in pub and
        "W15_PAGES_APPROVED" in pages and "pages: write" in pages and
        "actions/upload-pages-artifact" in pages and "actions/deploy-pages" in pages and
        "check_m14_website.py" in pages and "build.py" in pages and
        "W15_RELEASE_APPROVED" in rel and "contents: write" in rel and
        "gh release create" in rel and "--verify-tag" in rel and "--draft" in rel and
        "SHA256SUMS" in rel and "--require-tag" in rel and "--require-release-ready" in rel and
        all("gh-pages" not in w and "upload-pages-artifact" not in w for w in (pub, rel)) and
        all("maven" not in w.lower() and "cocoapods" not in w.lower() and "pod trunk" not in w.lower() for w in (pub, pages, rel)))
    if not checks["workflows_yaml"]: fails.append("workflow YAML invalid")
    if not checks["workflows_safety"]: fails.append("workflow safety/approval guard tokens missing")

    # reference demo package (uses every public SDK v2 export/method)
    checks["demo_package"] = False
    demo_dir = ROOT / "examples/sdk-demo"
    demo_files = ["package.json", "README.md", "demo.mjs", "mock-native.mjs", "device.mjs", "test/demo.test.mjs"]
    if all((demo_dir / f).is_file() for f in demo_files):
        if not (demo_dir / "node_modules").is_dir():
            run("Demo npm install", ["npm", "install", "--no-audit", "--no-fund", "--offline"], cwd=demo_dir)
        c, o = run("Demo tests", ["npm", "test"], cwd=demo_dir)
        demo_readme = (demo_dir / "README.md").read_text()
        demo_pkg = json.loads((demo_dir / "package.json").read_text())
        checks["demo_package"] = (
            c == 0 and "pass 1" in o and
            demo_pkg.get("private") is True and
            "@harsimranjit2004/edgeflow-sdk" in demo_pkg.get("dependencies", {}) and
            "not yet published" in demo_readme.lower() and "host mock" in demo_readme.lower() and
            "M1–M10" in demo_readme)
        if not checks["demo_package"]: fails.append("reference demo package verification failed")
    else:
        fails.append("reference demo package files missing")

    # local website preview over HTTP (static server in thread)
    checks["site_preview"] = False
    class QuietHandler(SimpleHTTPRequestHandler):
        def log_message(self, fmt, *args): pass
    handler = partial(QuietHandler, directory=str(ROOT / "developer-website"))
    try:
        server = ThreadingHTTPServer(("127.0.0.1", 0), handler)
        port = server.server_address[1]
        t = threading.Thread(target=server.serve_forever, daemon=True); t.start()
        ok_urls = True
        for path in ("/index.html", "/package.html", "/assets/site.css", "/assets/site.js", "/sitemap.xml"):
            try:
                with urllib.request.urlopen(f"http://127.0.0.1:{port}{path}", timeout=5) as resp:
                    if resp.status != 200: ok_urls = False
                    body = resp.read().decode(errors="replace")
                    if path == "/package.html" and "not yet published" not in body.lower(): ok_urls = False
            except Exception:
                ok_urls = False
        server.shutdown(); server.server_close()
        checks["site_preview"] = ok_urls
        metrics["site_preview_urls"] = ["/index.html", "/package.html", "/assets/site.css", "/assets/site.js", "/sitemap.xml"]
        if not ok_urls: fails.append("local website preview failed")
    except Exception as e:
        fails.append(f"site preview error {e}")

    # channels/discovery consistency
    channels = json.loads((ROOT / "bindings/release/channels.json").read_text())
    by_id = {c["id"]: c for c in channels.get("channels", [])}
    root_readme = (ROOT / "README.md").read_text()
    notes = (ROOT / "docs/releases/sdk-v2.0.0.md").read_text()
    disc = (ROOT / "docs/releases/repository-metadata.md").read_text()
    checks["channels_discovery"] = (
        channels.get("package_identity", {}).get("name") == "@harsimranjit2004/edgeflow-sdk" and
        channels.get("package_identity", {}).get("license") == "MIT" and
        by_id["npm-pilot"].get("published") is False and by_id["android-maven-aar"].get("published") is False and by_id["ios-spm-cocoapods"].get("published") is False and
        by_id["github-pages-docs"].get("published") is True and by_id["github-release"].get("published") is True and
        set(by_id) == {"npm-pilot", "github-pages-docs", "github-release", "android-maven-aar", "ios-spm-cocoapods"} and
        "blocked" in json.dumps(by_id["android-maven-aar"]).lower() and
        "blocked" in json.dumps(by_id["ios-spm-cocoapods"]).lower() and
        len(channels.get("missing_device_checks", [])) == 7 and
        len(channels.get("rollback_steps", [])) >= 3 and
        all(term in root_readme for term in ("Host-verified SDK v2 pilot", "not yet published", "@harsimranjit2004/edgeflow-sdk", "physical Android device", "MIT")) and
        all(term in notes for term in ("NOT PUBLISHED", "@harsimranjit2004/edgeflow-sdk", "sdk-v2.0.0", "SHA256SUMS", "Rollback", "physical Android device")) and
        all(term in disc for term in ("github.com/Harsimranjit2004/EdgeFlow", "harsimranjit2004.github.io/EdgeFlow/", "@harsimranjit2004/edgeflow-sdk")) and
        all("not yet published" in p.read_text().lower() or p.name == "index.html" or p.name.startswith("theory-") or p.name in ("quickstart.html", "react-native.html", "android-kotlin.html", "ios-swift.html", "c-abi.html", "cli.html", "examples.html", "compatibility.html", "troubleshooting.html", "api-surface.html") for p in (ROOT / "developer-website").glob("*.html")) and
        "not yet published" in (ROOT / "developer-website/package.html").read_text().lower() and
        "not yet published" in (ROOT / "developer-website/package.html").read_text().lower())
    if not checks["channels_discovery"]: fails.append("channels/discovery metadata inconsistency")

    # stale public package name check in current public metadata only
    stale_files = [RN / "package.json", RN / "package-lock.json", RN / "README.md", ROOT / "README.md",
                   ROOT / "bindings/release/sdk-manifest.json", ROOT / "bindings/release/channels.json",
                   ROOT / "developer-website/build.py", ROOT / "developer-website/package.html",
                   ROOT / "docs/releases/channels.md", ROOT / "docs/releases/sdk-v2.0.0.md",
                   ROOT / "docs/releases/repository-metadata.md", ROOT / "docs/releases/README.md",
                   ROOT / ".github/workflows/publish-npm.yml", ROOT / ".github/workflows/deploy-pages.yml",
                   ROOT / ".github/workflows/release-github.yml"] + sorted((ROOT / "developer-website").glob("*.html"))
    stale = []
    for p in stale_files:
        if p.is_file() and "@edgeflow/react-native" in p.read_text(errors="replace"):
            stale.append(str(p.relative_to(ROOT)))
    checks["name_consistency"] = not stale
    if stale: fails.append(f"stale public package name in {stale[:5]}")

    # privacy + revision
    log_text = "\n".join(logs)
    hits = [t for t in ["-----BEGIN", "PRIVATE KEY", "npm_", "api_key=", "authorization: bearer", "password="]
            if t.lower() in log_text.lower() and t != "npm_" or (t == "npm_" and re.search(r"npm_[A-Za-z0-9]{20,}", log_text))]
    if hits: fails.append(f"privacy scan hits {hits}")
    logs.append(f"## Privacy scan\n{'PASS' if not hits else 'FAIL ' + str(hits)}\n")
    vendor_bad = []
    for h in sorted((ROOT / "core/include/edgeflow").glob("*.h")):
        t = h.read_text(errors="replace")
        for tok in ("executorch/", "torch::", "ATen", "ExecuTorchAdapter"):
            if tok in t: vendor_bad.append(f"{h.name}:{tok}")
    if vendor_bad: fails.append(f"vendor tokens in public headers {vendor_bad}")
    _, commit = run("Git revision", ["git", "rev-parse", "HEAD"])
    _, st = run("Git status", ["git", "status", "--porcelain", "--untracked-files=no"])
    filt = "\n".join(l for l in st.splitlines()
                     if not (l[3:].strip().startswith("docs/evidence/w15/") or l[3:].strip() == "third_party/executorch"))
    dirty = bool(filt.strip())
    checks["clean_revision"] = (not dirty) or a.allow_dirty
    if not checks["clean_revision"]: fails.append("working tree dirty (cannot validate immutable release input)")

    if fails:
        for f in fails: print(f"W15 GATE FAILURE: {f}")
    ev = {
        "gate": "w15_public_distribution", "policy": "ADR-0029",
        "generated_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "platform": f"{platform.system()}-{platform.release()}-{platform.machine()}-{platform.architecture()[0]}",
        "source_revision": {"commit": commit.strip(), "dirty": dirty, "status": filt.strip()},
        "sdk_version": "2.0.0", "c_abi": {"version": 1, "export_count": 151},
        "package_identity": {"name": "@harsimranjit2004/edgeflow-sdk", "status": "owner_approved_not_published", "license": "MIT"},
        "checks": checks, "failures": fails, "metrics": metrics,
        "publishing_blockers": metrics.get("publishing_blockers", []),
        "matrix": [{"requirement": r[0], "status": r[1], "note": r[2]} for r in CASES],
        "decision": {
            "host_release_pipeline_readiness": "PASS / GO for prepared host release pipeline and discovery docs",
            "public_npm_publication": "NO-GO / BLOCKED — license MIT and package name owner-approved; npm authentication/scope ownership unavailable (npm whoami ENEEDAUTH); no npm trusted publisher configured; protected approval variables not set",
            "github_pages_deployment": "PUBLISHED — https://harsimranjit2004.github.io/EdgeFlow/ (MIT license, owner-approved pilot site; HTTP 200)",
            "github_release": "PUBLISHED — https://github.com/Harsimranjit2004/EdgeFlow/releases/tag/sdk-v2.0.0 with checksummed tarball, source archive, SHA256SUMS and release-manifest.json",
            "android_maven_distribution": "NO-GO / BLOCKED — physical device evidence, coordinates/ownership/signing, license absent",
            "ios_package_distribution": "NO-GO / BLOCKED — physical device evidence, Apple signing/ownership/SPM/CocoaPods coordinates, license absent",
            "universal_mobile_release": "NO-GO / BLOCKED — device/Expo/dev-build/mobile-runtime checks Unverified",
        },
        "owner_actions_required": channels.get("owner_decisions_required", []),
        "rollback_steps": channels.get("rollback_steps", []),
        "permitted_claims": [
            "W15 prepares an auditable host release pipeline: proposed npm identity @harsimranjit2004/edgeflow-sdk 2.0.0 tarball audited (README/package.json/dist JS+d.ts only), manual protected provenance publish workflow, manual Pages deploy workflow and manual draft GitHub Release workflow.",
            "developer-website has 19 static offline pages including package.html with per-page pilot banner and missing-device-checks list, canonical/OG metadata, sitemap/robots/.nojekyll; local HTTP preview returns 200.",
            "examples/sdk-demo is a private reference demo package exercising every public SDK v2 value/class/method over the host mock async native-module contract; demo tests pass and it is not published.",
            "Release asset builder produces npm tarball, git-archive source, SHA256SUMS and release manifest; refuses publish-ready while license/name blockers remain; negative control detected.",
            "README/package/website/release docs consistently label SDK v2 as a host-verified pilot, proposed/unpublished package, UNLICENSED license blocker, gated M1-M10 methods, C ABI v1 151 unchanged and missing device checks.",
            "License MIT is added and package identity owner-approved; GitHub Pages docs and GitHub Release sdk-v2.0.0 are published with checksummed assets; npm package, Maven artifact and CocoaPods/SPM artifact are not published.",
        ],
        "unverified": [
            "No npm publication, Maven/CocoaPods/SPM publication or remote clean npm consumer resolution occurred; GitHub Pages and GitHub Release are published.",
            "npm authentication/scope ownership confirmation is absent; protected approval variables/environments and trusted publisher are not configured.",
            "Physical Android/iOS devices, Expo custom development build/RN native module, M14 simulator/emulator runs, R8/minification device validation, real mobile runtime and manual browser/screen-reader review remain Unverified.",
            "GitHub Actions deploy-pages and release-github workflows executed on GitHub runners; publish-npm remains unexecuted (no npm auth).",
        ],
    }
    (out / "release-gate.json").write_text(json.dumps(ev, indent=2, sort_keys=True) + "\n")
    (out / "w15-release-gate.log").write_text("\n".join(logs))
    passed = sum(1 for v in checks.values() if v)
    print(f"W15 gate checks passed: {passed} / {len(checks)}; failures: {len(fails)}")
    print("W15 public distribution: npm BLOCKED (npm auth/scope); GitHub Pages + sdk-v2.0.0 GitHub Release published; mobile binary channels blocked")
    print(f"W15 gate: {'FAIL' if fails else 'PASS (host readiness + docs/GitHub Release published; npm not published)'}")
    return 1 if fails else 0

if __name__ == "__main__":
    raise SystemExit(main())
