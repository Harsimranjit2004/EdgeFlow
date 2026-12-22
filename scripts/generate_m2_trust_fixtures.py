#!/usr/bin/env python3
"""Generate deterministic M2 trust fixtures (non-production test keys).

The generated header contains only public keys, signed fixture metadata and
signatures; it never contains private keys. Test keys are derived from fixed
development seeds so the corpus is reproducible. Run with:
`python scripts/generate_m2_trust_fixtures.py`.

This script mirrors the canonical manifest and signed-payload formats defined in
ADR-0019 / core/src/trust so C and C++ tests can verify real Ed25519 signatures.
"""
from __future__ import annotations

import hashlib
from pathlib import Path

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "tests" / "fixtures" / "m2_trust_fixtures.h"

SHA_V1 = "9b1b2aea48be20261116fb79ba63e870c6234af354583facf8485a1df2447ed4"
SHA_V2 = "b25e7783da21a231cf91afcecdf0c560b6915c279fc88a23491f6edd7c05c24d"
SHA_SHARED = "ed2bbd79a165080fcd9baa0224dc763f7772695128af7d97758e6e6ace94a106"
SIZE_V1 = len("edgeflow-model-payload-v1")
SIZE_V2 = len("edgeflow-model-payload-v2")
SIZE_SHARED = len("edgeflow-model-shared-payload")


def canonical_manifest(version: int, artifact_sha: str, artifact_size: int) -> str:
    return (
        "edgeflow.model.manifest.v1\n"
        "schema=1\n"
        "model_id=trusted-model\n"
        f"version={version}\n"
        "variant=fp32\n"
        "precision=fp32\n"
        "backend=cpu\n"
        "quality=full\n"
        "license=Apache-2.0\n"
        "sbom=-\n"
        "format=pte\n"
        f"artifact=model.pte:{artifact_size}:{artifact_sha}\n"
        "input=1:3:1,3,32\n"
        "output=1:2:1,10\n"
        "min_abi=1\n"
        "min_runtime=1.0.0\n"
        "runtime_id=-\n"
        "required_precision=fp32\n"
        "required_backend=cpu\n"
        "required_capabilities=1\n"
        "required_ops=aten::conv2d\n"
    )


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


MANIFESTS = {
    1: canonical_manifest(1, SHA_SHARED, SIZE_SHARED),
    2: canonical_manifest(2, SHA_V2, SIZE_V2),
}
MANIFEST_DIGESTS = {k: sha256_hex(v.encode()) for k, v in MANIFESTS.items()}


def signed_payload(manifest_kind: int, publisher: str, metadata_version: int,
                   rollback_epoch: int, issued_at: int, expires_at: int) -> bytes:
    return (
        "edgeflow.signed.manifest.v1\n"
        f"publisher_id={publisher}\n"
        f"metadata_version={metadata_version}\n"
        f"rollback_epoch={rollback_epoch}\n"
        f"issued_at={issued_at}\n"
        f"expires_at={expires_at}\n"
        f"manifest_sha256={MANIFEST_DIGESTS[manifest_kind]}\n"
        + MANIFESTS[manifest_kind]
    ).encode()


def key_from_seed(seed_byte: int) -> Ed25519PrivateKey:
    return Ed25519PrivateKey.from_private_bytes(bytes([seed_byte]) * 32)


KEYS = {
    "key-a": key_from_seed(0x11),
    "key-b": key_from_seed(0x22),
    "key-c": key_from_seed(0x33),
    "key-d": key_from_seed(0x44),  # never enrolled in fixtures
}


def public_bytes(key: Ed25519PrivateKey) -> bytes:
    return key.public_key().public_bytes(
        encoding=serialization.Encoding.Raw,
        format=serialization.PublicFormat.Raw,
    )


# Cases: name, manifest_kind, publisher, metadata_version, rollback_epoch,
#        issued_at, expires_at, signers (first signer active for the case)
CASES = [
    ("BASE_VALID", 1, "acme-models", 1, 1, 1700000000, 1700086400, ["key-a"]),
    ("V2_VALID", 2, "acme-models", 2, 2, 1700001000, 1700087400, ["key-a", "key-b"]),
    ("ALT_V1_MANIFEST2", 2, "acme-models", 1, 1, 1700000000, 1700086400, ["key-a"]),
    ("LOW_EPOCH", 1, "acme-models", 3, 1, 1700002000, 1800000000, ["key-a"]),
    ("EXPIRED", 1, "acme-models", 4, 4, 1700000000, 1700000100, ["key-a"]),
    ("FUTURE", 1, "acme-models", 5, 5, 1700005000, 1700086400, ["key-a"]),
    ("CLOCK_NEW", 1, "acme-models", 6, 6, 1700002000, 1800000000, ["key-a"]),
    ("CLOCK_NEXT", 1, "acme-models", 7, 7, 1700000000, 1800000000, ["key-a"]),
    ("WRONG_PUBLISHER", 1, "other-models", 1, 1, 1700000000, 1700086400, ["key-a"]),
    ("UNAUTHORIZED_KEY", 1, "acme-models", 1, 1, 1700000000, 1700086400, ["key-d"]),
    ("BAD_CANON", 1, "acme-models", 1, 1, 1700000000, 1700086400, ["key-a"]),
    ("V2_B_SIGNED", 1, "acme-models", 2, 2, 1700001000, 1700087400, ["key-b"]),
]


def c_bytes(data: bytes) -> str:
    return ", ".join(f"0x{b:02x}" for b in data)


def main() -> int:
    # Sanity: RFC 8032 test vector 1 (empty message) against the crypto library.
    rfc_pub = bytes.fromhex(
        "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a")
    rfc_sig = bytes.fromhex(
        "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
        "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b")
    rfc_sk = bytes.fromhex(
        "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60")
    signer = Ed25519PrivateKey.from_private_bytes(rfc_sk)
    assert public_bytes(signer) == rfc_pub
    signer.public_key().verify(rfc_sig, b"")

    lines = [
        "/* Generated by scripts/generate_m2_trust_fixtures.py — do not edit by hand.",
        " * Non-production test public keys and Ed25519 signatures only.",
        " * Canonical formats: ADR-0019 / core/src/trust. */",
        "#ifndef M2_TRUST_FIXTURES_H",
        "#define M2_TRUST_FIXTURES_H",
        "",
        f'#define M2_ARTIFACT_PATH "model.pte"',
        f'#define M2_ARTIFACT1_SHA "{SHA_SHARED}"',
        f"#define M2_ARTIFACT1_SIZE {SIZE_SHARED}",
        f'#define M2_ARTIFACT2_SHA "{SHA_V2}"',
        f"#define M2_ARTIFACT2_SIZE {SIZE_V2}",
        f'#define M2_MANIFEST1_DIGEST "{MANIFEST_DIGESTS[1]}"',
        f'#define M2_MANIFEST2_DIGEST "{MANIFEST_DIGESTS[2]}"',
        "",
    ]
    for name in ("key-a", "key-b", "key-c", "key-d"):
        pub = public_bytes(KEYS[name])
        lines.append(
            f"static const unsigned char M2_PUBLIC_{name.replace('-', '_').upper()}[32] = "
            f"{{{c_bytes(pub)}}};")
    lines += ["",
              "typedef struct {",
              "    const char* name;",
              "    int manifest_kind;",
              "    const char* publisher_id;",
              "    unsigned long long metadata_version;",
              "    unsigned long long rollback_epoch;",
              "    long long issued_at;",
              "    long long expires_at;",
              "    int sig_count;",
              "    const char* key_ids[2];",
              "    unsigned char sigs[2][64];",
              "} M2FixtureCase;",
              "",
              "static const M2FixtureCase M2_CASES[] = {"]
    for (name, kind, publisher, mv, epoch, issued, expires, signers) in CASES:
        payload = signed_payload(kind, publisher, mv, epoch, issued, expires)
        sign_data = payload + b"\n" if name == "BAD_CANON" else payload
        sigs = [(key, KEYS[key].sign(sign_data)) for key in signers]
        sigs = sigs + [("", bytes(64))] * (2 - len(sigs))
        lines.append("    {")
        lines.append(f'        "{name}", {kind}, "{publisher}", {mv}ULL, {epoch}ULL,')
        lines.append(f"        {issued}LL, {expires}LL, {len(signers)},")
        lines.append('        {"%s", "%s"},' % (sigs[0][0], sigs[1][0]))
        lines.append("        {")
        for key, sig in sigs:
            lines.append("            {" + c_bytes(sig) + "},")
        lines.append("        }")
        lines.append("    },")
    lines += ["};", "",
              f"#define M2_FIXTURE_CASE_COUNT {len(CASES)}", "",
              "#endif", ""]
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text("\n".join(lines))
    print(f"wrote {OUT} ({len(CASES)} cases)")
    print("manifest1 digest:", MANIFEST_DIGESTS[1])
    print("manifest2 digest:", MANIFEST_DIGESTS[2])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
