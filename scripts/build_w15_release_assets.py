#!/usr/bin/env python3
"""W15-A05 — build/audit release assets from the current tagged/clean source.

Builds the npm pilot tarball, a git-archive source bundle, SHA256SUMS and a
release manifest. Read-only with respect to the registry: never publishes.
Publication readiness is reported via publishing_blockers; --require-publish-ready
fails while package license/name approval is unresolved.
"""
from __future__ import annotations
import argparse, hashlib, json, subprocess, sys, tarfile, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RN = ROOT / "bindings/react-native"
FORBIDDEN_SUFFIXES = (".env", ".pem", ".key", "id_rsa")
FORBIDDEN_PATHS = ("package/node_modules/", "package/src/", "package/test/", "package/.git/", "package/package-lock.json")

def run(cmd, cwd=ROOT, ok=(0,)):
    r = subprocess.run(cmd, cwd=str(cwd), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return r.returncode, r.stdout

def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()

def dirty_status() -> str:
    _, st = run(["git", "status", "--porcelain", "--untracked-files=no"])
    lines = []
    for line in st.splitlines():
        path = line[3:].strip()
        if path == "third_party/executorch" or path.startswith("docs/evidence/"):
            continue
        lines.append(line)
    return "\n".join(lines)

def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out-dir", default=str(ROOT / "ci-out/w15-release-assets"))
    ap.add_argument("--tag", default="")
    ap.add_argument("--require-tag", action="store_true")
    ap.add_argument("--allow-dirty", action="store_true")
    ap.add_argument("--require-publish-ready", action="store_true")
    ap.add_argument("--require-release-ready", action="store_true")
    a = ap.parse_args()
    out = Path(a.out_dir).resolve()
    out.mkdir(parents=True, exist_ok=True)
    pkg = json.loads((RN / "package.json").read_text())
    name, version, license_id = pkg["name"], pkg["version"], pkg.get("license", "")
    surface = json.loads((ROOT / "bindings/contract/public-surface.v2.json").read_text())
    blockers: list[str] = []
    if license_id in ("", "UNLICENSED") or not (ROOT / "LICENSE").is_file():
        blockers.append("license unresolved: package.json license is UNLICENSED and repository LICENSE file is missing (owner must select/add license)")
    elif license_id != "MIT" or "MIT License" not in (ROOT / "LICENSE").read_text(errors="replace"):
        blockers.append("license metadata mismatch: expected MIT package license + LICENSE file")
    if name != "@harsimranjit/edgeflow-sdk":
        blockers.append(f"package name identity not approved/consistent: {name}")
    blockers.append("npm publish requires 2FA OTP or trusted publisher configuration (CLI logged in as harsimranjit); protected publish approval variables not configured")
    dirty = dirty_status()
    if dirty and not a.allow_dirty:
        print("W15 asset build refuses dirty working tree:\n" + dirty, file=sys.stderr)
        return 2
    tag = a.tag or f"sdk-v{version}"
    tag_matches = False
    c, o = run(["git", "rev-parse", "-q", "--verify", f"refs/tags/{tag}"])
    if c == 0:
        _, head = run(["git", "rev-parse", "HEAD"])
        _, tagged = run(["git", "rev-parse", f"{tag}^{{commit}}"])
        tag_matches = head.strip() == tagged.strip()
    if a.require_tag and not tag_matches:
        print(f"W15 asset build requires clean tag {tag} at HEAD", file=sys.stderr)
        return 3
    if a.require_publish_ready and blockers:
        print("W15 publish blockers:", file=sys.stderr)
        for b in blockers: print(" - " + b, file=sys.stderr)
        return 4
    release_blockers = [b for b in blockers if not (b.startswith("npm authentication") or "owner approval" in b)]
    if a.require_release_ready and release_blockers:
        print("W15 release blockers:", file=sys.stderr)
        for b in release_blockers: print(" - " + b, file=sys.stderr)
        return 4

    # npm tarball
    c, npm_out = run(["npm", "pack", "--pack-destination", str(out)], cwd=RN)
    if c != 0:
        print(npm_out, file=sys.stderr)
        return 5
    tarballs = sorted(out.glob(f"*{version}.tgz"))
    tarball = next((t for t in tarballs if name.split("/")[-1] in t.name), tarballs[-1] if tarballs else None)
    if tarball is None or not tarball.is_file():
        print("npm pack produced no tarball", file=sys.stderr)
        return 5
    # audit tarball contents/metadata
    with tarfile.open(tarball, "r:gz") as tf:
        members = tf.getnames()
        pkg_member = next((m for m in members if m.endswith("/package.json") or m == "package.json"), None)
        readme_member = next((m for m in members if m.endswith("/README.md")), None)
        inner_pkg = {}
        readme = ""
        if pkg_member:
            stream = tf.extractfile(pkg_member)
            if stream is not None:
                inner_pkg = json.loads(stream.read().decode())
        if readme_member:
            stream = tf.extractfile(readme_member)
            if stream is not None:
                readme = stream.read().decode(errors="replace")
    if inner_pkg.get("name") != name or inner_pkg.get("version") != version:
        blockers.append("tarball package.json name/version mismatch")
    if "not yet published" not in readme.lower() or "physical android" not in readme.lower():
        blockers.append("README missing pilot disclosure / missing device checks")
    if inner_pkg.get("license") in ("", "UNLICENSED"):
        blockers.append("tarball license is UNLICENSED")
    bad_members = [m for m in members
                   if any(m.startswith(p) or ("/" + p) in m for p in FORBIDDEN_PATHS)
                   or m.endswith(FORBIDDEN_SUFFIXES)]
    if bad_members:
        blockers.append(f"tarball contains forbidden paths: {bad_members[:5]}")
    contains_license = any(m.endswith("/LICENSE") or m == "LICENSE" for m in members)
    if not contains_license:
        blockers.append("tarball has no LICENSE file")

    # source archive from committed HEAD (immutable tag when tagged)
    src_archive = out / f"edgeflow-sdk-{version}-source.tar.gz"
    archive_rc, o = run(["git", "archive", "--format=tar.gz", f"--prefix=EdgeFlow-{version}/", "-o", str(src_archive), "HEAD"])
    if archive_rc != 0:
        print(o, file=sys.stderr)
        return 6
    # checksums
    assets = sorted([tarball, src_archive])
    sums_lines = [f"{sha256(p)}  {p.name}" for p in assets]
    sums = out / "SHA256SUMS"
    sums.write_text("\n".join(sums_lines) + "\n")

    # release manifest
    _, commit = run(["git", "rev-parse", "HEAD"])
    _, subject = run(["git", "log", "-1", "--pretty=%s"])
    manifest = {
        "schema": "edgeflow.release.manifest.v1",
        "sdk_version": version,
        "c_abi": {"version": 1, "export_count": 151},
        "package": {"name": name, "version": version, "license": license_id,
                    "publish_status": "not_published"},
        "tag": tag, "tag_exists": tag_matches, "tag_matches_head": tag_matches,
        "source_revision": commit.strip(), "source_subject": subject.strip(),
        "source_tag": tag if tag_matches else None,
        "verification_mode": "tagged" if tag_matches else "dry_run_untagged",
        "working_tree_clean": not bool(dirty),
        "artifacts": [{"name": p.name, "size_bytes": p.stat().st_size, "sha256": sha256(p)} for p in assets],
        "checksums_file": "SHA256SUMS",
        "tarball_contents": members,
        "publishing_blockers": blockers,
        "missing_device_checks": [
            "physical Android device", "physical iOS device",
            "Expo custom development build / React Native native module target",
            "M14 simulator/emulator runs", "R8/minification device validation",
            "real ExecuTorch mobile runtime", "manual browser/screen-reader review"],
        "publication_claims": {
            "npm": "not published; blocked pending owner license/package-name approval and npm authentication",
            "github_pages": "workflow prepared; deployment not enabled in this build",
            "github_release": "workflow prepared (draft release); tag/release not created in this build",
            "android_maven": "not published; device gates incomplete",
            "ios_spm_cocoapods": "not published; device gates incomplete",
        },
        "publish_ready": len(blockers) == 0,
        "release_ready": len(release_blockers) == 0,
        "release_blockers": release_blockers,
    }
    (out / "release-manifest.json").write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
    print(f"W15 release assets written to {out}")
    print(f"tarball={tarball.name} tarball_sha256={sha256(tarball)}")
    print(f"source={src_archive.name} tag={tag} tag_matches_head={tag_matches} clean={not bool(dirty)}")
    print(f"publish_ready={len(blockers) == 0} blockers={len(blockers)}")
    for b in blockers: print("BLOCKER: " + b)
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
