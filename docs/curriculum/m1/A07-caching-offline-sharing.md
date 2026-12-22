# M1-A07 — Caching, Offline Use, and Sharing

**Status:** done (ADR-0018) · **Tests:** `EdgeFlowModelLifecycleTest`, `EdgeFlowModelAbiTest`

## Implemented
- Content-addressed blobs `blobs/<sha256>`: identical artifact bytes across models/versions are
  stored once; `ef_model_cache_stats` reports unique bytes, evictable bytes, orphan blobs/bytes and
  record counts without double counting.
- Quota: `ef_model_cache_set_quota` (0 = unlimited); install checks projected unique bytes before
  writing and rejects with `EF_QUOTA` (`FAILED` state) when exceeded; install never auto-evicts.
- Eviction: `ef_model_cache_evict(target_max_bytes, out_freed)` plans unpinned, inactive installed
  records ordered by LRU rank asc then size desc, persists metadata transactionally, deletes blobs
  only after references drop. If the target cannot be reached without touching active/pinned bytes,
  nothing is evicted and `EF_QUOTA` is returned.
- Offline: resolution uses only local validated records (`lookup` / `acquire_lease`); remote-only
  catalogue entries never resolve and no network call exists in the registry.
- Sharing: immutable artifact sharing by content identity only; loaded-session sharing is not
  claimed (requires runtime/session work).

## Evidence / acceptance
- Unit tests: same-hash dedupe across two models (unique bytes counted once), removal keeps shared
  blob until last reference, LRU/size eviction ordering, active+leased protection (`EF_QUOTA`, no
  partial eviction), orphan blob preserved/reported, offline lease after restart.
- C ABI test exercises stats/evict/quota/reopen through public symbols.
