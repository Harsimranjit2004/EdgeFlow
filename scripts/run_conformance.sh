#!/usr/bin/env bash
# Run the public-API conformance suite in one or more build lanes.
#
#   ./scripts/run_conformance.sh                    # every lane that exists
#   ./scripts/run_conformance.sh build build-tsan   # specific lanes
#
# These are the tests that hold the C ABI to its documented contract. They are all
# compiled as C11 and use only the public headers (plus one C++ support file that
# registers the fixture executor).
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"

filter='EdgeFlow(PublicHeader|TensorLayout|EngineLifecycle|BufferAbi|PredictorAbi|RunAbi|AbiLayout|AbiFrozen|NegativeMatrix|PredictorExecutorchAbi|M0HostE2e|FaceMeshE2e)Test'

lanes=("$@")
if [ ${#lanes[@]} -eq 0 ]; then
    lanes=(build build-release build-sanitize build-tsan)
fi

status=0
for lane in "${lanes[@]}"; do
    if [ ! -d "$lane" ]; then
        echo "== $lane: not configured, skipping"
        continue
    fi
    echo "== $lane"
    if ! cmake --build "$lane" -j8 >/dev/null; then
        echo "   build FAILED"
        status=1
        continue
    fi
    if ! ctest --test-dir "$lane" -R "$filter" --output-on-failure; then
        status=1
    fi
done

if [ "$status" -eq 0 ]; then
    echo
    echo "Conformance: all lanes green"
else
    echo
    echo "Conformance: failures above"
fi
exit "$status"
