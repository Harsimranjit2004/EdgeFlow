#!/usr/bin/env bash
# W6-A01 — ExecuTorch archive layout detection for host CI scripts.
#
# The CMake defaults point at the Debug/ layout under third_party/executorch/
# cmake-out (README). On a host where the archives were built flat in cmake-out/
# (no Debug/ subdirectory), populate EDGEFLOW_ET_OVERRIDE_ARGS with the cache
# overrides so a fresh configure still selects real archives; the values are then
# recorded in the lane's cache-summary and identity report.
#
# Source this file; it sets:
#   EDGEFLOW_ET_LAYOUT          "default" or "flat"
#   EDGEFLOW_ET_OVERRIDE_ARGS   array of -D cache override arguments (may be empty)
EDGEFLOW_ET_OVERRIDE_ARGS=()
EDGEFLOW_ET_LAYOUT=default
_ef_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
_ef_out="$_ef_root/third_party/executorch/cmake-out"
if [ ! -f "$_ef_out/Debug/libexecutorch_core.a" ] && [ -f "$_ef_out/libexecutorch_core.a" ]; then
    EDGEFLOW_ET_LAYOUT=flat
    EDGEFLOW_ET_OVERRIDE_ARGS=(
        "-DEXECUTORCH_CORE_LIBRARY=$_ef_out/libexecutorch_core.a"
        "-DEXECUTORCH_RUNTIME_LIBRARY=$_ef_out/libexecutorch.a"
        "-DEXECUTORCH_DATA_LOADER_LIBRARY=$_ef_out/extension/data_loader/libextension_data_loader.a"
        "-DEXECUTORCH_PORTABLE_KERNELS_LIBRARY=$_ef_out/kernels/portable/libportable_kernels.a"
        "-DEXECUTORCH_PORTABLE_OPS_LIBRARY=$_ef_out/kernels/portable/libportable_ops_lib.a"
    )
fi
unset _ef_root _ef_out
