# M2-A04 — Hardened Archive Extraction and Staging

**Status:** done for uncompressed POSIX ustar TAR on host/core (ADR-0019; compressed archives
explicitly rejected) · **Tests:** `EdgeFlowTrustIntegrityTest`, `EdgeFlowTrustAbiTest`

## Implemented
- Accepted format: uncompressed POSIX ustar TAR (magic `ustar\0`, version `00`), regular-file
  entries only. Compressed archives (gzip/zip), directories, symlinks, hardlinks, devices, FIFOs
  and other entry types are rejected before extraction.
- Preflight validation before any write: checksum, format, strict octal size, entry count (64),
  per-entry bytes (256 MiB), total expanded bytes (512 MiB), path length (128), depth (8), normalized
  relative paths (reject absolute, `..`, `.`/empty segments, backslash, colon/drive, NUL, non-zero
  field padding, reserved device names), duplicate normalized paths, truncation/trailing garbage,
  and exact inventory match (path + size) against manifest artifacts.
- Extraction into private `mkdtemp` staging dir (0700) under registry `staging/`; `openat` with
  `O_DIRECTORY|O_NOFOLLOW`, `mkdirat`, files `O_CREAT|O_EXCL|O_NOFOLLOW` 0600 + `fstat` identity
  checks; streaming SHA-256 while writing; exact byte count; fsync; post-extraction reopen (no-follow)
  size + SHA-256 verification of every file. Failures remove only this operation's staging dir.
- Extracted file hands off to M1's atomic content-addressed install/commit; active blobs never
  overwritten in place; success path deletes the owned staging dir.

## Evidence / acceptance
- Adversarial corpus: `../`, absolute, `a/../b`, backslash, drive colon, empty segment, `.`,
  trailing slash, reserved name `CON/`, long path, depth limit, links/special types (`1`–`7`),
  duplicate path, bad checksum, bad magic, truncated header/data, oversized declared entry, entry
  count limit, total-size limit, unexpected extra/missing file, wrong content same size
  (`EF_INTEGRITY`), multi-file partial failure; normal + nested extraction byte-for-byte; staging
  cleanup and outside-staging sentinel unchanged. Compressed ratio limits are N/A because compressed
  formats are not accepted.
