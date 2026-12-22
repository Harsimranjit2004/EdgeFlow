# M10-A04 — Source Adapters, Lifecycle, and Buffer Ownership
**Status:** done host/core (ADR-0027) · **Tests:** `EdgeFlowStreamUnitTest`, `EdgeFlowStreamAbiTest`
- No platform/provider types in public core ABI; host fake source adapter only; future M14 providers (VisionCamera v5 candidate unverified) keep handles/permissions behind adapter boundary.
- Lifecycle configure/start/pause/resume/stop/restart deterministic; duplicate commands idempotent; permission-denied/unavailable/EOS/failure events explicit; late callbacks after stop/restart rejected by generation; queued packets dropped counted on loss/stop/restart.
- Payload copied into EdgeFlow-owned storage on acceptance; rejected push consumes no caller bytes; token independent of queue slot; consumer views bytes then releases exactly once; double release/unknown token explicit; active token count zero after drain/release; no native buffer/zero-copy claim on host.
