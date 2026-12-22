# 11. Performance & Memory Budget

Targets are device-class goals on iPhone 18 Pro (iPhone19,2) Release build; measure before claiming.
All timings exclude Debug/sanitizer builds; report p50/p95/p99 with valid sample counts.

| Budget | Target | Hard guard / degradation |
|---|---|---|
| Cold app start to interactive camera UI | ≤2.0 s | skeleton UI if >1 s; never block on model load |
| Camera start/permission resume | ≤1.0 s | show “Starting camera…” state |
| Camera capture | 30 fps requested; ≥24 fps sustained | latest-only queue; drop oldest pending |
| FaceMesh inference | ≤25 ms warm p50 target (current pilot ~40–45 ms on iPhone 18 Pro Debug/Release-pilot) | at most 1 in-flight; stale >150 ms discard; pause nonessential branches |
| End-to-end capture→overlay | p95 ≤120 ms target | drop stale result; clear overlay on no-face |
| Segmentation (future) | ≤20 ms/p95 budget at low frequency or every 2nd frame | reduce frequency/resolution; fallback mesh-only filters |
| Detector/classifier (future) | ≤15 ms each when active | run on-demand or low frequency |
| Model load/warm | active face pack ≤300 ms warm after load; switch ≤1 s | show loading; cancel previous load safely |
| Frame queue | capacity 1, high-water ≤1, depth 0/1 | explicit queueDrops; never unbounded |
| Process footprint | ≤180 MB typical; ≤250 MB with segmentation | unload inactive models; handle memory warning; release pending frame |
| Model storage | default pack quota ≤1.5 GB | prompt LRU; never silently delete user creations |
| Download | resumable; verify before install | abort on mismatch; no partial load |
| Thermal | sustain 1–5 min without severe throttling; adaptive pause optional | reduce optional workloads under pressure; keep camera responsive |
| Battery | avoid redundant models; don't run Holistic + separate models together without need | on-demand depth/video effects |

**Measurement method:** native timestamps for capture→predict→render; ring buffer 128 samples for
percentiles (report n); `phys_footprint`; queue/drop/stale counters; test 1-minute and 5-minute
continuous runs, memory pressure and background/foreground; compare against platform-native
fallbacks on the same device. Current package metrics already provide camera/infer/render FPS,
infer/e2e p50/p95/p99, drops, stale, queue depth/high-water, errors, footprint, stream state.
