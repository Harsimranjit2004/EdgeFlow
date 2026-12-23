#!/usr/bin/env bash
# Build the ExecuTorch static runtime + CPU kernels for Android arm64-v8a.
# Uses the CMake configuration in third_party/executorch with the NDK toolchain.
# Output: ci-out/executorch-android-arm64/*.a (consumed by scripts/build-android-runtime.sh).
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
sdk=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-/opt/homebrew/share/android-commandlinetools}}
ndk=${EDGEFLOW_ANDROID_NDK:-$sdk/ndk/27.1.12297006}
build="$root/ci-out/executorch-android-arm64"
python=${EDGEFLOW_PYTHON:-$root/.venv/bin/python}

cmake -S "$root/third_party/executorch" -B "$build" -G Ninja \
    -DPython3_EXECUTABLE="$python" -DPython_EXECUTABLE="$python" \
    -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 -DANDROID_STL=c++_shared \
    -DCMAKE_BUILD_TYPE=Release \
    -DEXECUTORCH_PAL_DEFAULT=android \
    -DEXECUTORCH_BUILD_ANDROID_JNI=OFF -DEXECUTORCH_BUILD_DEVTOOLS=OFF \
    -DEXECUTORCH_BUILD_XNNPACK=OFF \
    -DEXECUTORCH_BUILD_KERNELS_OPTIMIZED=ON -DEXECUTORCH_BUILD_KERNELS_QUANTIZED=OFF \
    -DEXECUTORCH_BUILD_KERNELS_LLM=OFF \
    -DEXECUTORCH_BUILD_EXTENSION_MODULE=OFF -DEXECUTORCH_BUILD_EXTENSION_TENSOR=OFF \
    -DEXECUTORCH_BUILD_EXTENSION_LLM=OFF -DBUILD_TESTING=OFF
ninja -C "$build" executorch portable_kernels optimized_kernels portable_ops_lib \
    optimized_ops_lib extension_data_loader extension_threadpool
echo "ExecuTorch Android libs ready under $build"
