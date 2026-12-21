#!/usr/bin/env bash
# Stage the real pretrained face mesh model into the app.
#
# Exports models/facemesh.pte from the upstream MediaPipe Face Mesh checkpoint
# when missing (needs torch + executorch in the repo .venv), then copies the
# .pte into assets/models/ where the native module picks it up.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
app=$(cd "$here/.." && pwd)
root=$(cd "$app/../.." && pwd)
models="$root/models"

if [ ! -f "$models/facemesh.pte" ]; then
    echo "== exporting face mesh model (scripts/export_facemesh.py)"
    "$root/.venv/bin/python" "$root/scripts/export_facemesh.py"
fi

mkdir -p "$app/assets/models"
cp "$models/facemesh.pte" "$app/assets/models/facemesh.pte"
echo "== staged $app/assets/models/facemesh.pte"
shasum -a 256 "$app/assets/models/facemesh.pte"
