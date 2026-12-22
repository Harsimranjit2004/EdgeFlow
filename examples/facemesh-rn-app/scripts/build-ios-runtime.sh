#!/usr/bin/env bash
# Build the EdgeFlow iOS runtime (core + ExecuTorch adapter + builtin resolver)
# as static archives for the FaceMesh example app.
#
# ExecuTorch runtime/kernels come from the official prebuilt Apple xcframeworks
# published for 1.5.0 (https://ossci-ios.s3.amazonaws.com/executorch/ — the same
# archives the swiftpm-1.5.0 Package.swift points at; sha256 checked below).
# EdgeFlow itself is compiled from this repository's core + adapter sources for
# iPhoneOS and iPhoneSimulator arm64. Output goes to ci-out/ios-runtime/<slice>/.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
app=$(cd "$here/.." && pwd)
root=$(cd "$app/../.." && pwd)
et_dir="$root/ci-out/et-swiftpm/xcf"
out="$root/ci-out/ios-runtime"
python="$root/.venv/bin/python"

mkdir -p "$et_dir" "$out"

fetch_et() {
    local name=$1 sha=$2
    local zip="$et_dir/$name-1.5.0.zip"
    if [ ! -f "$zip" ]; then
        curl -sL -o "$zip" "https://ossci-ios.s3.amazonaws.com/executorch/$name-1.5.0.zip"
    fi
    local actual
    actual=$(shasum -a 256 "$zip" | awk '{print $1}')
    if [ "$actual" != "$sha" ]; then
        echo "sha256 mismatch for $name-1.5.0.zip: $actual != $sha" >&2
        exit 1
    fi
    if [ ! -d "$et_dir/$name.xcframework" ]; then
        (cd "$et_dir" && unzip -oq "$zip")
    fi
}

fetch_et executorch 3a861b6f6afd4264033a592309564932d96af758042b5c75574069fc0893313f
fetch_et kernels_optimized 57016af23701a3d1a05883a9ed882e30e86c2365bafcc638be6d6754e9e943fe
fetch_et threadpool e036395eadd549dba201e5a9660976cabf978d54e8972d5c37d799d3859e5f4f

torch_dir=$("$python" -c "import torch, pathlib; print(pathlib.Path(torch.__file__).parent)")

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

includes=(
    -I "$root/core/include"
    -I "$root/core/src"
    -I "$root/third_party"
    -I "$root/third_party/executorch/runtime/core/portable_type/c10"
    -I "$root/third_party/executorch/cmake-out/include"
    -I "$torch_dir/include"
    -I "$torch_dir/include/torch/csrc/api/include"
)

build_slice() {
    local name=$1 sdk=$2 target=$3 et_slice=$4 et_suffix=$5
    local dir="$out/$name"
    rm -rf "$dir/obj"
    mkdir -p "$dir/obj"
    local et_commit
    et_commit=$(tr -d '[:space:]' < "$root/docs/evidence/m0-executorch-commit.txt")
    local flags=(-std=c++17 -O2 -DNDEBUG -fvisibility=hidden -fvisibility-inlines-hidden
        -DEDGEFLOW_EXECUTORCH_VERSION='"1.5.0"'
        -DEDGEFLOW_EXECUTORCH_COMMIT="\"$et_commit\""
        -isysroot "$(xcrun --sdk "$sdk" --show-sdk-path)" -target "$target" "${includes[@]}")
    local pids=()
    local index=0
    for source in "${core_sources[@]}"; do
        local object="$dir/obj/$(printf '%02d' $index)_$(basename "${source%.cpp}").o"
        index=$((index + 1))
        case "$source" in
            *.c) xcrun --sdk "$sdk" clang -std=gnu11 -O2 -DNDEBUG -fvisibility=hidden                      -isysroot "$(xcrun --sdk "$sdk" --show-sdk-path)" -target "$target" "${includes[@]}"                      -c "$root/$source" -o "$object" & ;;
            *)   xcrun --sdk "$sdk" clang++ "${flags[@]}" -c "$root/$source" -o "$object" & ;;
        esac
        pids+=($!)
        if [ "${#pids[@]}" -ge 6 ]; then
            wait "${pids[0]}"
            pids=("${pids[@]:1}")
        fi
    done
    for pid in "${pids[@]}"; do wait "$pid"; done
    xcrun --sdk "$sdk" ar rcs "$dir/libedgeflow_runtime.a" "$dir"/obj/*.o

    # Stage the ExecuTorch slice under platform-neutral names so the Xcode
    # target can link one $(PLATFORM_NAME)-relative set of flags.
    cp "$et_dir/executorch.xcframework/$et_slice/libexecutorch_${et_suffix}.a" "$dir/libexecutorch.a"
    cp "$et_dir/kernels_optimized.xcframework/$et_slice/libkernels_optimized_${et_suffix}.a" \
        "$dir/libkernels_optimized.a"
    cp "$et_dir/threadpool.xcframework/$et_slice/libthreadpool_${et_suffix}.a" "$dir/libthreadpool.a"
    echo "built $dir/libedgeflow_runtime.a ($(du -h "$dir/libedgeflow_runtime.a" | cut -f1)) + ET slice $et_slice"
}

build_slice iphoneos iphoneos arm64-apple-ios16.0 ios-arm64 ios
build_slice iphonesimulator iphonesimulator arm64-apple-ios16.0-simulator ios-arm64-simulator simulator
