#!/usr/bin/env bash
# W6-A04 — clean host matrix: Debug, Release, combined ASan+UBSan, TSan.
#
# Every lane uses a fresh build directory (never a reused cache), records its
# toolchain/identity and logs, verifies the test inventory and fixtures, and
# prints a per-lane gate summary.
#
# Honest labelling:
#   * asan-ubsan is ONE combined `-fsanitize=address,undefined` run (not two
#     separate ASan-only / UBSan-only lanes).
#   * only EdgeFlow targets are instrumented; prebuilt ExecuTorch archives are
#     not instrumented unless rebuilt with matching flags.
#   * release links whatever ET archives the CMake cache selects; the defaults
#     point at the Debug archives unless cache overrides are supplied.
#
# usage: run_host_matrix.sh [--lane all|debug|release|asan-ubsan|tsan] [--out-root DIR]
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
# shellcheck source=scripts/detect_et_archives.sh
source "$root/scripts/detect_et_archives.sh"
lane=all
out_root="$root/ci-out"

while [ $# -gt 0 ]; do
    case "$1" in
        --lane) lane=${2:-}; shift 2 ;;
        --out-root) out_root=${2:-}; shift 2 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done

if [ "$lane" = "all" ]; then
    lanes=(debug release asan-ubsan tsan)
else
    lanes=("$lane")
fi

jobs=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)
overall=0

for name in "${lanes[@]}"; do
    case "$name" in
        debug) configure=(-DCMAKE_BUILD_TYPE=Debug); label="Debug" ;;
        release) configure=(-DCMAKE_BUILD_TYPE=Release); label="Release (ET archives from cache; defaults are Debug archives unless overridden)" ;;
        asan-ubsan) configure=(-DCMAKE_BUILD_TYPE=Debug -DEDGEFLOW_ENABLE_SANITIZERS=ON); label="Debug + ASan+UBSan combined (EdgeFlow targets; prebuilt ET archives uninstrumented)" ;;
        tsan) configure=(-DCMAKE_BUILD_TYPE=Debug -DEDGEFLOW_ENABLE_TSAN=ON); label="Debug + TSan (EdgeFlow targets; prebuilt ET archives uninstrumented)" ;;
        *) echo "unknown lane: $name" >&2; exit 2 ;;
    esac

    dir="$out_root/$name"
    logs="$dir/logs"
    rm -rf "$dir"
    mkdir -p "$logs"
    echo "== lane $name: fresh directory $dir ($label)"

    bash "$root/scripts/host_identity.sh" "$logs/identity.txt" >/dev/null

    if [ "$EDGEFLOW_ET_LAYOUT" = "flat" ]; then
        echo "note: flat ExecuTorch archive layout detected under third_party/executorch/cmake-out (cache overrides recorded)"
    fi

    if ! cmake -S "$root" -B "$dir" \
        ${EDGEFLOW_ET_OVERRIDE_ARGS[@]+"${EDGEFLOW_ET_OVERRIDE_ARGS[@]}"} \
        "${configure[@]}" > "$logs/configure.log" 2>&1; then
        tail -20 "$logs/configure.log"
        printf 'lane=%s\nconfiguration=%s\nresult=FAILED\nreason=configure\nlogs=%s\n' "$name" "$label" "$logs" > "$logs/gate.txt"
        overall=1
        cat "$logs/gate.txt"
        continue
    fi

    grep -E '^(EXECUTORCH_.*_LIBRARY|EDGEFLOW_PYTHON_EXECUTABLE|EDGEFLOW_ENABLE_(SANITIZERS|TSAN)|EDGEFLOW_STANDALONE_CORE|CMAKE_BUILD_TYPE)' \
        "$dir/CMakeCache.txt" > "$logs/cache-summary.txt" || true

    cache_ok=1
    while IFS= read -r line; do
        value=${line#*=}
        if [ ! -f "$value" ]; then
            echo "cache path missing on disk: $line" >> "$logs/cache-summary.txt"
            cache_ok=0
        fi
    done < <(grep -E '^EXECUTORCH_.*_LIBRARY:' "$dir/CMakeCache.txt" || true)
    if [ "$cache_ok" -ne 1 ]; then
        printf 'lane=%s\nconfiguration=%s\nresult=FAILED\nreason=cache-path\nlogs=%s\n' "$name" "$label" "$logs" > "$logs/gate.txt"
        overall=1
        cat "$logs/gate.txt"
        continue
    fi

    bash "$root/scripts/host_identity.sh" "$logs/identity.txt" "$dir" >/dev/null

    if ! cmake --build "$dir" -j"$jobs" > "$logs/build.log" 2>&1; then
        tail -25 "$logs/build.log"
        printf 'lane=%s\nconfiguration=%s\nresult=FAILED\nreason=build\nlogs=%s\n' "$name" "$label" "$logs" > "$logs/gate.txt"
        overall=1
        cat "$logs/gate.txt"
        continue
    fi

    if ! python3 "$root/scripts/check_test_inventory.py" \
        --build-dir "$dir" \
        --expected "$root/docs/ci/required-tests.txt" \
        --output "$logs/test-list.txt" > "$logs/inventory.log" 2>&1; then
        cat "$logs/inventory.log"
        printf 'lane=%s\nconfiguration=%s\nresult=FAILED\nreason=inventory\nlogs=%s\n' "$name" "$label" "$logs" > "$logs/gate.txt"
        overall=1
        continue
    fi

    if ! python3 "$root/scripts/verify_fixtures.py" > "$logs/fixture-check.log" 2>&1; then
        cat "$logs/fixture-check.log"
        printf 'lane=%s\nconfiguration=%s\nresult=FAILED\nreason=fixtures\nlogs=%s\n' "$name" "$label" "$logs" > "$logs/gate.txt"
        overall=1
        continue
    fi

    if ctest --test-dir "$dir" --output-on-failure > "$logs/ctest.log" 2>&1; then
        summary=$(grep -E 'tests passed' "$logs/ctest.log" | tail -n 1)
        printf 'lane=%s\nconfiguration=%s\nresult=passed\ntests=%s\nlogs=%s\n' \
            "$name" "$label" "$summary" "$logs" > "$logs/gate.txt"
    else
        tail -30 "$logs/ctest.log"
        printf 'lane=%s\nconfiguration=%s\nresult=FAILED\nreason=ctest\nlogs=%s\n' "$name" "$label" "$logs" > "$logs/gate.txt"
        overall=1
    fi
    cat "$logs/gate.txt"
done

if [ "$overall" -ne 0 ]; then
    echo "host matrix: FAILED" >&2
    exit 1
fi
echo "host matrix: all selected lanes passed"
