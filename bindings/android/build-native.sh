#!/usr/bin/env bash
# W7-A02 — build the Android native libraries for the selected ABIs.
#
# Builds the runtime-independent EdgeFlow core (EDGEFLOW_STANDALONE_CORE=ON, no
# ExecuTorch/PyTorch) and the JNI bridge with the Android NDK toolchain, then
# stages libedgeflow.so, libedgeflow_jni.so and libc++_shared.so under
# edgeflow/src/main/jniLibs/<abi>/ so the Gradle library packages them.
#
# usage: build-native.sh [abi ...]        (default: arm64-v8a x86_64)
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=$(cd "$here/../.." && pwd)
sdk=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-/opt/homebrew/share/android-commandlinetools}}
ndk=${EDGEFLOW_ANDROID_NDK:-$sdk/ndk/27.1.12297006}
cmake_bin=${EDGEFLOW_ANDROID_CMAKE:-$sdk/cmake/3.22.1/bin/cmake}
[ -x "$cmake_bin" ] || cmake_bin=$(command -v cmake)
min_sdk=26

abis=("$@")
if [ ${#abis[@]} -eq 0 ]; then
    abis=(arm64-v8a x86_64)
fi

if [ ! -f "$ndk/build/cmake/android.toolchain.cmake" ]; then
    echo "Android NDK not found at $ndk (set EDGEFLOW_ANDROID_NDK or ANDROID_HOME)" >&2
    exit 2
fi

for abi in "${abis[@]}"; do
    case "$abi" in
        arm64-v8a) triple=aarch64-linux-android ;;
        x86_64) triple=x86_64-linux-android ;;
        *) echo "unsupported ABI in this script: $abi" >&2; exit 2 ;;
    esac

    out="$here/edgeflow/src/main/jniLibs/$abi"
    build="$root/ci-out/android-native/$abi"
    rm -rf "$build"
    mkdir -p "$out" "$build"

    echo "== building native libraries for $abi (NDK $ndk, API $min_sdk)"
    "$cmake_bin" -S "$here/edgeflow/src/main/cpp" -B "$build" \
        -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
        -DANDROID_ABI="$abi" \
        -DANDROID_PLATFORM="android-$min_sdk" \
        -DANDROID_STL=c++_shared \
        -DCMAKE_BUILD_TYPE=Release > "$build/configure.log" 2>&1 ||
        { tail -20 "$build/configure.log"; exit 1; }
    "$cmake_bin" --build "$build" -j8 > "$build/build.log" 2>&1 ||
        { tail -30 "$build/build.log"; exit 1; }

    cp "$build/edgeflow-core/libedgeflow.so" "$out/libedgeflow.so"
    cp "$build/libedgeflow_jni.so" "$out/libedgeflow_jni.so"
    cp "$ndk/toolchains/llvm/prebuilt/darwin-x86_64/sysroot/usr/lib/$triple/libc++_shared.so" \
        "$out/libc++_shared.so"

    echo "staged $abi: $(ls "$out" | tr '\n' ' ')"
done
