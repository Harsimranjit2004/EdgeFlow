#!/usr/bin/env bash
# Build the EdgeFlow Android runtime (core + ExecuTorch adapter) for arm64-v8a.
# Cross-compiles the same 68 core sources as the iOS runtime script with the NDK
# toolchain and links them against ExecuTorch Android static libs built by
# scripts/build-android-executorch.sh. Outputs under ci-out/android-runtime/<abi>/:
#   libedgeflow_runtime.a   core + adapter (151 C ABI exports)
#   libedgeflow_android.so  linked runtime + CPU kernels (stripped, 16 KB pages)
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
sdk=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-/opt/homebrew/share/android-commandlinetools}}
ndk=${EDGEFLOW_ANDROID_NDK:-$sdk/ndk/27.1.12297006}
et_build=${EDGEFLOW_ANDROID_ET_BUILD:-$root/ci-out/executorch-android-arm64}
abi=${1:-arm64-v8a}
case "$abi" in
    arm64-v8a) target=aarch64-linux-android26 ;;
    *) echo "unsupported ABI: $abi" >&2; exit 2 ;;
esac

toolchain="$ndk/toolchains/llvm/prebuilt/darwin-x86_64"
clang="$toolchain/bin/clang"
clangxx="$toolchain/bin/clang++"
ar="$toolchain/bin/llvm-ar"
[ -x "$clangxx" ] || { echo "NDK clang++ not found at $clangxx" >&2; exit 2; }
[ -f "$et_build/libexecutorch.a" ] || { echo "ExecuTorch Android libs missing (run scripts/build-android-executorch.sh)" >&2; exit 2; }

torch_inc=$(ls -d "$root"/.venv/lib/python*/site-packages/torch/include | head -1)
out="$root/ci-out/android-runtime/$abi"
objdir="$out/obj"
rm -rf "$objdir"
mkdir -p "$objdir"
et_commit=$(tr -d '[:space:]' < "$root/docs/evidence/m0-executorch-commit.txt")

includes=(-I "$root/core/include" -I "$root/core/src" -I "$root/third_party" -I "$torch_inc"
    -I "$root/third_party/executorch/cmake-out/include"
    -I "$root/third_party/executorch/runtime/core/portable_type/c10")
flags=(-std=c++17 -O2 -DNDEBUG -fPIC -fvisibility=hidden -fvisibility-inlines-hidden
    -DEDGEFLOW_EXECUTORCH_VERSION='"1.5.0"'
    -DEDGEFLOW_EXECUTORCH_COMMIT="\"$et_commit\""
    --target="$target" -stdlib=libc++ "${includes[@]}")

core_sources=(
    # --- M0 core + API ---
    core/src/api/c_api.cpp
    core/src/api/c_api_buf.cpp
    core/src/api/c_api_predictor.cpp
    core/src/api/c_api_run.cpp
    # --- M1–M10 additive C ABI ---
    core/src/api/c_api_model.cpp
    core/src/api/c_api_trust.cpp
    core/src/api/c_api_runtime.cpp
    core/src/api/c_api_session.cpp
    core/src/api/c_api_scheduler.cpp
    core/src/api/c_api_pipeline.cpp
    core/src/api/c_api_telemetry.cpp
    core/src/api/c_api_contract.cpp
    core/src/api/c_api_contract_predictor.cpp
    core/src/api/c_api_reliability.cpp
    core/src/api/c_api_stream.cpp
    core/src/buffer/buffer.cpp
    core/src/buffer/output_owner.cpp
    core/src/compat/compatibility.cpp
    core/src/compat/requirements.cpp
    core/src/compat/rules.cpp
    core/src/compat/resolver.cpp
    core/src/contract/contract_engine.cpp
    core/src/contract/predictor_registry.cpp
    core/src/model/model_manifest.cpp
    core/src/model/model_registry.cpp
    core/src/model/sha256.cpp
    core/src/trust/ed25519.cpp
    core/src/trust/integrity.cpp
    core/src/trust/archive.cpp
    core/src/trust/trust_verify.cpp
    core/src/trust/trust_store.cpp
    core/src/trust/third_party/tweetnacl.c
    core/src/runtime/runtime_capabilities.cpp
    core/src/reliability/reliability.cpp
    core/src/stream/stream_engine.cpp
    core/src/resource/accounting.cpp
    core/src/resource/budget.cpp
    core/src/resource/eviction.cpp
    core/src/resource/governor.cpp
    core/src/api/handle_registry.cpp
    core/src/engine/engine.cpp
    core/src/engine/engine_config.cpp
    core/src/engine/handle_table.cpp
    core/src/engine/version.cpp
    core/src/error/error.cpp
    core/src/execution/execution_dispatcher.cpp
    core/src/predictor/predictor.cpp
    core/src/run/run.cpp
    core/src/scheduler/scheduler.cpp
    core/src/scheduler/scheduler_policy.cpp
    core/src/scheduler/scheduler_tokens.cpp
    core/src/pipeline/pipeline_compiler.cpp
    core/src/pipeline/pipeline_router.cpp
    core/src/pipeline/pipeline_executor.cpp
    core/src/telemetry/telemetry_hub.cpp
    core/src/session/session_manager.cpp
    core/src/session/session_tokens.cpp
    core/src/tensor/dtype.cpp
    core/src/tensor/tensor_validation.cpp
    core/src/adapter/runtime_provider.cpp
    core/src/adapter/runtime_adapter_bridge.cpp
    # --- ExecuTorch adapter + builtin resolver/runtime provider ---
    core/src/adapter/executorch/executorch_adapter.cpp
    core/src/adapter/executorch/executorch_capabilities.cpp
    core/src/adapter/executorch/executorch_capabilities_snapshot.cpp
    core/src/adapter/executorch/executorch_error.cpp
    core/src/adapter/executorch/executorch_runtime_adapter.cpp
    core/src/adapter/executorch/register_builtin.cpp
    core/src/adapter/executorch/register_runtime.cpp
)

echo "== compiling ${#core_sources[@]} core sources for $abi ($target)"
pids=()
for source in "${core_sources[@]}"; do
    rel="${source//\//_}"
    object="$objdir/${rel%.*}.o"
    case "$source" in
        *.c) "$clang" --target="$target" -O2 -DNDEBUG -fPIC -fvisibility=hidden "${includes[@]}" -c "$root/$source" -o "$object" & ;;
        *)   "$clangxx" "${flags[@]}" -c "$root/$source" -o "$object" & ;;
    esac
    pids+=($!)
    if [ "${#pids[@]}" -ge 6 ]; then wait "${pids[0]}"; pids=("${pids[@]:1}"); fi
done
for pid in "${pids[@]}"; do wait "$pid"; done

"$ar" rcs "$out/libedgeflow_runtime.a" "$objdir"/*.o
echo "built $out/libedgeflow_runtime.a ($(du -h "$out/libedgeflow_runtime.a" | cut -f1))"

et_libs=(
    "$et_build/libexecutorch_core.a"
    "$et_build/libexecutorch.a"
    "$et_build/extension/data_loader/libextension_data_loader.a"
    "$et_build/kernels/portable/libportable_kernels.a"
    "$et_build/kernels/optimized/liboptimized_kernels.a"
    "$et_build/kernels/optimized/libcpublas.a"
    "$et_build/kernels/optimized/libeigen_blas.a"
    "$et_build/kernels/portable/cpu/util/libkernels_util_all_deps.a"
    "$et_build/extension/threadpool/libextension_threadpool.a"
    "$et_build/backends/xnnpack/third-party/cpuinfo/libcpuinfo.a"
    "$et_build/backends/xnnpack/third-party/pthreadpool/libpthreadpool.a"
)
# Only ONE op registration library may be whole-archived: ExecuTorch's operator
# registry is fixed at kMaxOperators=250, and registering portable + optimized
# sets together aborts in a static constructor on device (observed on vivo V2420).
ops_libs=(
    "$et_build/kernels/portable/libportable_ops_lib.a"
)
"$clangxx" --target="$target" -shared -o "$out/libedgeflow_android.so" \
    -Wl,--whole-archive "${ops_libs[@]}" "$out/libedgeflow_runtime.a" -Wl,--no-whole-archive \
    "${et_libs[@]}" -Wl,--no-undefined -Wl,--gc-sections -Wl,-z,max-page-size=16384 \
    -lc++_shared -llog -landroid -lm
"$toolchain/bin/llvm-strip" --strip-unneeded "$out/libedgeflow_android.so"
echo "linked $out/libedgeflow_android.so ($(du -h "$out/libedgeflow_android.so" | cut -f1))"
"$toolchain/bin/llvm-nm" -D --defined-only "$out/libedgeflow_android.so" | grep -c " T ef_" | sed 's/^/exported ef_ symbols: /'
