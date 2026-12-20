#!/usr/bin/env bash
# W6-A03 — host quality gates.
#
#   pr          unit + conformance + Python unit tests that do not need the
#               ExecuTorch archives, model fixtures or Python runtime
#   full        every CTest test in the build directory, after checking that the
#               required inventory (docs/ci/required-tests.txt) is discovered
#   standalone  the unit-only gate for EDGEFLOW_STANDALONE_CORE=ON builds
#   stress      extended 1,000-process lifecycle stress (manual; slow)
#
# usage: run_host_gates.sh --build-dir DIR --gate pr|full|standalone|stress [--log-dir DIR]
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
build_dir=""
gate=""
log_dir=""

while [ $# -gt 0 ]; do
    case "$1" in
        --build-dir) build_dir=${2:-}; shift 2 ;;
        --gate) gate=${2:-}; shift 2 ;;
        --log-dir) log_dir=${2:-}; shift 2 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done

if [ -z "$build_dir" ] || [ -z "$gate" ]; then
    echo "usage: run_host_gates.sh --build-dir DIR --gate pr|full|standalone|stress [--log-dir DIR]" >&2
    exit 2
fi
if [ ! -d "$build_dir" ]; then
    echo "build directory not found: $build_dir" >&2
    exit 2
fi
if [ -z "$log_dir" ]; then
    log_dir="$build_dir/ci-logs"
fi
mkdir -p "$log_dir"

run_and_tee() {
    local log_file=$1
    shift
    set +e
    "$@" 2>&1 | tee "$log_file"
    local status=${PIPESTATUS[0]}
    set -e
    return "$status"
}

status=0
case "$gate" in
    pr)
        echo "== gate pr: tests without requires-et / requires-model / requires-python"
        run_and_tee "$log_dir/gate-pr.log" \
            ctest --test-dir "$build_dir" \
            -LE "requires-et|requires-model|requires-python" --output-on-failure || status=1
        ;;
    full)
        echo "== gate full: required inventory + complete CTest suite"
        run_and_tee "$log_dir/inventory.log" \
            python3 "$root/scripts/check_test_inventory.py" \
            --build-dir "$build_dir" \
            --expected "$root/docs/ci/required-tests.txt" \
            --output "$log_dir/test-list.txt" || status=1
        if [ "$status" -eq 0 ]; then
            run_and_tee "$log_dir/gate-full.log" \
                ctest --test-dir "$build_dir" --output-on-failure || status=1
        fi
        ;;
    standalone)
        echo "== gate standalone: required standalone inventory + core tests"
        run_and_tee "$log_dir/inventory.log" \
            python3 "$root/scripts/check_test_inventory.py" \
            --build-dir "$build_dir" \
            --expected "$root/docs/ci/required-standalone-tests.txt" \
            --output "$log_dir/test-list.txt" || status=1
        if [ "$status" -eq 0 ]; then
            run_and_tee "$log_dir/gate-standalone.log" \
                ctest --test-dir "$build_dir" -L core --output-on-failure || status=1
        fi
        ;;
    stress)
        echo "== gate stress: extended 1,000-process lifecycle stress (manual)"
        run_and_tee "$log_dir/gate-stress.log" \
            cmake --build "$build_dir" --target edgeflow_lifecycle_stress || status=1
        ;;
    *)
        echo "unknown gate: $gate (expected pr|full|standalone|stress)" >&2
        exit 2
        ;;
esac

if [ "$status" -ne 0 ]; then
    echo "gate $gate FAILED (logs in $log_dir)" >&2
    exit 1
fi
echo "gate $gate passed (logs in $log_dir)"
