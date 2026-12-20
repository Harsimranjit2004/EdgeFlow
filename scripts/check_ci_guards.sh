#!/usr/bin/env bash
# W6-A01/A02 — negative configure guards and the standalone configure check.
#
# Proves that missing/invalid inputs fail with an actionable message instead of
# being treated as product failures, and that EDGEFLOW_STANDALONE_CORE configures
# without any ExecuTorch archives or PyTorch (the unit-only CI job relies on it).
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
# shellcheck source=scripts/detect_et_archives.sh
source "$root/scripts/detect_et_archives.sh"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/edgeflow-ci-guards.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
failures=0

check_failure() {
    local name=$1
    local expected=$2
    shift 2
    local dir="$tmp/$name"
    local log="$tmp/$name.log"
    if cmake -S "$root" -B "$dir" "$@" > "$log" 2>&1; then
        echo "FAIL [$name]: configure unexpectedly succeeded"
        failures=$((failures + 1))
        return
    fi
    if grep -q "$expected" "$log"; then
        echo "ok [$name]: configure failed as expected ($expected)"
    else
        echo "FAIL [$name]: expected '$expected' in configure output"
        tail -10 "$log"
        failures=$((failures + 1))
    fi
}

check_failure missing-et-archive "ExecuTorch runtime library not found" \
    ${EDGEFLOW_ET_OVERRIDE_ARGS[@]+"${EDGEFLOW_ET_OVERRIDE_ARGS[@]}"} \
    -DEXECUTORCH_RUNTIME_LIBRARY=/nonexistent/libexecutorch.a
check_failure invalid-python "Could not locate PyTorch headers" \
    ${EDGEFLOW_ET_OVERRIDE_ARGS[@]+"${EDGEFLOW_ET_OVERRIDE_ARGS[@]}"} \
    -DEDGEFLOW_PYTHON_EXECUTABLE=/nonexistent/python
check_failure sanitizer-conflict "Enable either ASan/UBSan or ThreadSanitizer, not both" \
    -DEDGEFLOW_ENABLE_SANITIZERS=ON -DEDGEFLOW_ENABLE_TSAN=ON

standalone="$tmp/standalone"
if cmake -S "$root" -B "$standalone" \
    -DCMAKE_BUILD_TYPE=Debug \
    -DEDGEFLOW_STANDALONE_CORE=ON \
    -DEXECUTORCH_RUNTIME_LIBRARY=/nonexistent/libexecutorch.a \
    -DEDGEFLOW_PYTHON_EXECUTABLE=/nonexistent/python > "$tmp/standalone.log" 2>&1; then
    echo "ok [standalone-configure]: configured without ExecuTorch archives or Python"
    test_list=$(ctest --test-dir "$standalone" -N 2>&1 || true)
    if printf '%s\n' "$test_list" | grep -qE 'TinyCNNNumericalParity|EdgeFlowExecuTorchAdapterTest|EdgeFlowPredictorExecutorchAbiTest'; then
        echo "FAIL [standalone-configure]: ExecuTorch-dependent tests must not be discovered"
        failures=$((failures + 1))
    else
        count=$(printf '%s\n' "$test_list" | grep -cE 'Test +#[0-9]+:' || true)
        echo "ok [standalone-configure]: ExecuTorch/model tests not discovered ($count core tests)"
    fi
else
    echo "FAIL [standalone-configure]: standalone configure failed"
    tail -15 "$tmp/standalone.log"
    failures=$((failures + 1))
fi

if [ "$failures" -ne 0 ]; then
    echo "CI guards: $failures failure(s)" >&2
    exit 1
fi
echo "CI guards passed: missing ET archive, invalid Python and sanitizer conflict rejected; standalone configure clean"
