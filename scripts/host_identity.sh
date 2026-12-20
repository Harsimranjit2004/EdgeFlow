#!/usr/bin/env bash
# W6-A01 — record the inputs of a host build so another developer can reproduce it:
# toolchain, generator, Python/Torch, ExecuTorch commit, model hash, and (when a
# build directory is given) the CMake cache values that select dependencies.
#
# usage: host_identity.sh <out-file> [build-dir]
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
out=${1:?usage: host_identity.sh <out-file> [build-dir]}
build_dir=${2:-}
mkdir -p "$(dirname "$out")"

file_sha256() {
    if command -v shasum >/dev/null 2>&1; then
        shasum -a 256 "$1" | awk '{print $1}'
    else
        sha256sum "$1" | awk '{print $1}'
    fi
}

emit() { printf '%s=%s\n' "$1" "$2"; }

{
    emit timestamp_utc "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    emit git_revision "$(git -C "$root" rev-parse HEAD 2>/dev/null || echo unknown)"
    dirty=clean
    if [ -n "$(git -C "$root" status --porcelain 2>/dev/null | grep -v '^ m ' || true)" ]; then
        dirty=dirty
    fi
    emit git_working_tree "$dirty"
    emit os "$(uname -s) $(uname -r)"
    emit architecture "$(uname -m)"
    emit cmake_version "$(cmake --version 2>/dev/null | head -n 1 || echo unavailable)"
    emit ninja_version "$(ninja --version 2>/dev/null || echo unavailable)"
    emit c_compiler_default "$(cc --version 2>/dev/null | head -n 1 || echo unavailable)"
    emit cxx_compiler_default "$(c++ --version 2>/dev/null | head -n 1 || echo unavailable)"

    python_bin="${root}/.venv/bin/python"
    if [ -x "$python_bin" ]; then
        emit python_executable "$python_bin"
        emit python_version "$("$python_bin" --version 2>&1 | head -n 1)"
        emit torch_version "$("$python_bin" -c 'import torch; print(torch.__version__)' 2>/dev/null || echo unavailable)"
    else
        emit python_executable "unavailable"
    fi

    commit_file="$root/docs/evidence/m0-executorch-commit.txt"
    if [ -f "$commit_file" ]; then
        emit executorch_commit "$(tr -d '[:space:]' < "$commit_file")"
    else
        emit executorch_commit "missing"
    fi

    if [ -f "$root/models/tinycnn.pte" ]; then
        emit model_sha256 "$(file_sha256 "$root/models/tinycnn.pte")"
    else
        emit model_sha256 "missing"
    fi
    if [ -f "$root/models/fixture.json" ]; then
        emit fixture_manifest_sha256 "$(file_sha256 "$root/models/fixture.json")"
    fi
    if [ -f "$root/docs/evidence/m0-python-lock.txt" ]; then
        emit python_lock_sha256 "$(file_sha256 "$root/docs/evidence/m0-python-lock.txt")"
    fi

    if [ -n "$build_dir" ] && [ -f "$build_dir/CMakeCache.txt" ]; then
        emit build_dir "$build_dir"
        for key in \
            CMAKE_BUILD_TYPE CMAKE_GENERATOR CMAKE_C_COMPILER CMAKE_CXX_COMPILER \
            EDGEFLOW_PYTHON_EXECUTABLE EDGEFLOW_STANDALONE_CORE \
            EDGEFLOW_ENABLE_SANITIZERS EDGEFLOW_ENABLE_TSAN \
            EDGEFLOW_ENABLE_EXECUTORCH_ADAPTER \
            EXECUTORCH_CORE_LIBRARY EXECUTORCH_RUNTIME_LIBRARY \
            EXECUTORCH_DATA_LOADER_LIBRARY EXECUTORCH_PORTABLE_KERNELS_LIBRARY \
            EXECUTORCH_PORTABLE_OPS_LIBRARY; do
            value=$(grep -E "^${key}(:|=)" "$build_dir/CMakeCache.txt" | head -n 1 | cut -d= -f2- || true)
            if [ -n "$value" ]; then emit "cache_${key}" "$value"; fi
        done
    fi
} > "$out"

cat "$out"
