# Dev catalog for the Models tab

`server.mjs` is a local, non-inference catalog service used to exercise the Models tab's
download → size + SHA-256 verification → install flow:

```bash
node mock-backend/server.mjs        # http://127.0.0.1:8787
# on a physical device, point the app at the Mac's LAN address:
EXPO_PUBLIC_CATALOG_URL=http://<mac-lan-ip>:8787 npx expo prebuild --platform ios --clean
```

Model artifacts (`mock-backend/models/*.pte`) are gitignored. To make a pack downloadable, put a
real ExecuTorch `.pte` export in `models/` (`facemesh.pte` or `tinycnn.pte` — see the EdgeFlow
repo `models/` directory / `scripts/export_*.py`). Packs without an artifact are reported as
`export_required` and shown as "coming soon" in the app.
