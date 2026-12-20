#!/usr/bin/env bash
# W7-A05 — build and run the iOS simulator runtime probe.
#
# Builds a minimal app bundle (Probe.app) against the ios-arm64-simulator slice of
# Artifacts/CEdgeFlow.xcframework, installs it on the named simulator, launches it
# with --console and requires the "SIMULATOR PROBE OK" line. This exercises the
# Swift facade on a real iOS simulator runtime (host XCTest covers the macOS slice).
#
# usage: run-simulator-probe.sh ["iPhone 18 Pro"]
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=$(cd "$here/../.." && pwd)
device=${1:-"iPhone 18 Pro"}
fw="$here/Artifacts/CEdgeFlow.xcframework/ios-arm64-simulator"
out="$root/ci-out/ios-simulator-probe"
app="$out/Probe.app"

if [ ! -d "$fw" ]; then
    bash "$here/build-frameworks.sh"
fi

rm -rf "$app"
mkdir -p "$app"

sdk=$(xcrun --sdk iphonesimulator --show-sdk-path)
echo "== building Probe.app for arm64-apple-ios16.0-simulator"
swiftc -parse-as-library \
    -target arm64-apple-ios16.0-simulator \
    -sdk "$sdk" \
    -F "$fw" \
    -framework CEdgeFlow \
    -framework UIKit \
    -lc++ \
    "$here/Sources/EdgeFlow/EdgeFlow.swift" \
    "$here/Samples/SimulatorProbe/Probe.swift" \
    -o "$app/Probe"

cat > "$app/Info.plist" <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleIdentifier</key>
	<string>dev.edgeflow.simulatorprobe</string>
	<key>CFBundleName</key>
	<string>Probe</string>
	<key>CFBundleExecutable</key>
	<string>Probe</string>
	<key>CFBundlePackageType</key>
	<string>APPL</string>
	<key>CFBundleShortVersionString</key>
	<string>0.1.0</string>
	<key>CFBundleVersion</key>
	<string>1</string>
	<key>MinimumOSVersion</key>
	<string>16.0</string>
	<key>CFBundleSupportedPlatforms</key>
	<array>
		<string>iPhoneSimulator</string>
	</array>
	<key>UIDeviceFamily</key>
	<array>
		<integer>1</integer>
		<integer>2</integer>
	</array>
	<key>UIApplicationSceneManifest</key>
	<dict>
		<key>UIApplicationSupportsMultipleScenes</key>
		<false/>
		<key>UISceneConfigurations</key>
		<dict>
			<key>UIWindowSceneSessionRoleApplication</key>
			<array>
				<dict>
					<key>UISceneConfigurationName</key>
					<string>Default</string>
					<key>UISceneDelegateClassName</key>
					<string>ProbeSceneDelegate</string>
				</dict>
			</array>
		</dict>
	</dict>
</dict>
</plist>
EOF

codesign --force --sign - --timestamp=none "$app" > /dev/null 2>&1 || true

echo "== booting simulator: $device"
xcrun simctl boot "$device" > /dev/null 2>&1 || true
xcrun simctl bootstatus "$device" -b > /dev/null

echo "== installing and launching probe"
xcrun simctl install "$device" "$app"
xcrun simctl launch --terminate-running-process "$device" dev.edgeflow.simulatorprobe > /dev/null
sleep 3
container=$(xcrun simctl get_app_container "$device" dev.edgeflow.simulatorprobe data)
result="$container/Documents/probe-result.txt"
if [ ! -f "$result" ]; then
    echo "probe did not write $result" >&2
    exit 1
fi
cat "$result"
grep -q "SIMULATOR PROBE OK" "$result"
echo "ios simulator probe passed on $device"
