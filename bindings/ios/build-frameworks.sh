#!/usr/bin/env bash
# W7-A03 — build the CEdgeFlow.xcframework consumed by the Swift package.
#
# One static-library framework per slice: macOS arm64 (host `swift test`),
# iOS simulator arm64 and iOS device arm64. The EdgeFlow core is built in
# standalone mode (EDGEFLOW_STANDALONE_CORE=ON, no ExecuTorch/PyTorch) and
# EDGEFLOW_CORE_LIBRARY_TYPE=STATIC. Output is gitignored: Artifacts/.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=$(cd "$here/../.." && pwd)
work="$root/ci-out/ios-framework"
artifact_dir="$here/Artifacts"
out="$artifact_dir/CEdgeFlow.xcframework"
cmake_bin=${CMAKE:-cmake}

rm -rf "$work" "$out"
mkdir -p "$work" "$artifact_dir"

make_framework() {
    local name=$1
    local lib=$2
    local min_os=$3
    local platform=$4
    local ios=$5
    local fw="$work/$name/CEdgeFlow.framework"

    mkdir -p "$fw/Headers/edgeflow" "$fw/Modules"
    cp "$root"/core/include/edgeflow/*.h "$fw/Headers/edgeflow/"
    cp "$lib" "$fw/CEdgeFlow"

    cat > "$fw/Headers/edgeflow_umbrella.h" <<'EOF'
/* generated umbrella: every public EdgeFlow header (ADR-0013) */
EOF
    for header in "$root"/core/include/edgeflow/*.h; do
        printf '#include "edgeflow/%s"\n' "$(basename "$header")" >> "$fw/Headers/edgeflow_umbrella.h"
    done
    cat > "$fw/Modules/module.modulemap" <<'EOF'
framework module CEdgeFlow {
    umbrella header "edgeflow_umbrella.h"
    export *
    module * { export * }
}
EOF

    local device_family=""
    if [ "$ios" = "yes" ]; then
        device_family="
	<key>UIDeviceFamily</key>
	<array>
		<integer>1</integer>
		<integer>2</integer>
	</array>"
    fi

    cat > "$fw/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleIdentifier</key>
	<string>dev.edgeflow.CEdgeFlow</string>
	<key>CFBundleName</key>
	<string>CEdgeFlow</string>
	<key>CFBundleExecutable</key>
	<string>CEdgeFlow</string>
	<key>CFBundlePackageType</key>
	<string>FMWK</string>
	<key>CFBundleShortVersionString</key>
	<string>0.1.0</string>
	<key>CFBundleVersion</key>
	<string>1</string>
	<key>MinimumOSVersion</key>
	<string>$min_os</string>
	<key>CFBundleSupportedPlatforms</key>
	<array>
		<string>$platform</string>
	</array>$device_family
</dict>
</plist>
EOF
}

build_slice() {
    local name=$1
    shift
    local bdir="$work/$name/build"
    echo "== building core slice $name"
    "$cmake_bin" -S "$root" -B "$bdir" \
        -DCMAKE_BUILD_TYPE=Release \
        -DEDGEFLOW_STANDALONE_CORE=ON \
        -DEDGEFLOW_CORE_LIBRARY_TYPE=STATIC \
        "$@" > "$work/$name-configure.log" 2>&1 ||
        { tail -30 "$work/$name-configure.log"; exit 1; }
    "$cmake_bin" --build "$bdir" --target edgeflow -j8 > "$work/$name-build.log" 2>&1 ||
        { tail -40 "$work/$name-build.log"; exit 1; }
}

build_slice macos \
    -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0
make_framework macos "$work/macos/build/core/libedgeflow.a" 13.0 MacOSX no

build_slice iphonesimulator \
    -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_SYSROOT=iphonesimulator \
    -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0
make_framework iphonesimulator "$work/iphonesimulator/build/core/libedgeflow.a" 16.0 iPhoneSimulator yes

build_slice iphoneos \
    -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_SYSROOT=iphoneos \
    -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0
make_framework iphoneos "$work/iphoneos/build/core/libedgeflow.a" 16.0 iPhoneOS yes

xcodebuild -create-xcframework \
    -framework "$work/macos/CEdgeFlow.framework" \
    -framework "$work/iphonesimulator/CEdgeFlow.framework" \
    -framework "$work/iphoneos/CEdgeFlow.framework" \
    -output "$out" > "$work/xcframework.log" 2>&1 ||
    { cat "$work/xcframework.log"; exit 1; }

echo "built $out"
ls "$out"
