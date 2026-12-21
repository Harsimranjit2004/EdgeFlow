# Run the FaceMesh app on your iPhone — tutorial

Tested device on this Mac: **"Harsimranjit's iPhone"** (iPhone 16 Pro, UDID
`00008140-001238EC346A801C`, iOS 16+ developer mode required).
`xcrun devicectl list devices` currently shows it as `unavailable` until steps 1–3 are done.

Official tutorials this follows:

* Expo — Set up your environment (iOS device, local development build):
  https://docs.expo.dev/get-started/set-up-your-environment/?device=physical&platform=ios
* Expo — iOS Developer Mode:
  https://docs.expo.dev/guides/ios-developer-mode
* Apple — Enabling Developer Mode on a device:
  https://developer.apple.com/documentation/xcode/enabling-developer-mode-on-a-device
* Apple — Pairing your devices with Xcode:
  https://developer.apple.com/documentation/xcode/pairing-your-devices-with-xcode
* Expo CLI `--device` flag:
  https://docs.expo.dev/more/expo-cli/

## Step 1 — connect and trust the iPhone (once)

1. Plug the iPhone into the Mac with a USB cable and unlock it.
2. Tap **Trust This Computer** → enter the passcode.
3. On the Mac: `xcrun devicectl list devices` — the iPhone should leave `unavailable`
   (it may still say `connected` / need a first pairing through Xcode).

## Step 2 — enable Developer Mode on the iPhone (once)

The toggle only appears after the phone has been seen by Xcode once.

1. On the Mac open **Xcode → Window → Devices and Simulators** (or
   `Xcode → Open Developer Tool → Device Hub`). Select the iPhone; Xcode shows
   "Enable Developer Mode".
2. On the iPhone: **Settings → Privacy & Security → Developer Mode** → turn on → **Restart**.
3. After the reboot unlock the phone → tap **Turn On** in the alert → enter passcode.

Apple docs: https://developer.apple.com/documentation/xcode/enabling-developer-mode-on-a-device

## Step 3 — add your Apple ID to Xcode (once)

1. **Xcode → Settings → Accounts → "+" → Apple ID** → sign in.
2. Note the **Team** name (a free "Personal Team" is enough).
3. Free account limits: the app stops working after **7 days** (rebuild to renew); a
   few apps and devices at a time. Paid Apple Developer Program removes the 7-day limit.

## Step 4 — make the bundle id unique

Edit `examples/facemesh-rn-app/app.json` — change `dev.edgeflow.facemesh` to something
unique to you, e.g.:

```json
"ios": { "bundleIdentifier": "com.harsimranjit.edgeflowfacemesh" },
"android": { "package": "com.harsimranjit.edgeflowfacemesh" }
```

## Step 5 — build, install and launch on the device

```bash
cd examples/facemesh-rn-app
npm install                      # resolves @edgeflow/react-native from ../../bindings/react-native
npm run prepare-model            # stages assets/models/facemesh.pte
npx expo prebuild --clean        # generates ios/ and android/ (already gitignored)
npx expo run:ios --device        # pick "Harsimranjit's iPhone"
```

Or open `ios/*.xcworkspace` in Xcode, select target **EdgeFlowFaceMesh**,
**Signing & Capabilities** → tick *Automatically manage signing* → choose your Team,
select the iPhone and press **Run**.

First launch on the phone: if iOS blocks it, go
**Settings → General → VPN & Device Management** → trust
"Apple Development: <your Apple ID>".

If `pod install` fails: `pod --version` should be ≥ 1.17 (already installed here);
run `cd ios && pod install --repo-update`.

## Step 6 — what you will see (current status)

The app opens and shows **"Native module unavailable"** (or `not_found` when creating a
predictor). That is expected today:

* the React Native native module `"EdgeFlow"` (Kotlin/Swift glue over the facade in
  `bindings/react-native` + `bindings/ios`) is still the *proposed* W7-A04 target;
* the mobile packages embed the standalone core (no ExecuTorch runtime), so
  `createPredictor("facemesh.pte")` returns `NOT_FOUND` until the ExecuTorch iOS
  runtime archives + model-path resolver are linked into the app.

To actually see the 468-landmark face mesh on the phone: wire the Swift native module
over `bindings/ios/Sources/EdgeFlow/EdgeFlow.swift`, link `CEdgeFlow.xcframework` and
the ExecuTorch iOS archives, and copy `facemesh.pte` into the app bundle. That device
run also closes the W8 gate rows **G15/G16** (currently *Unverified*, the reason the M0
recommendation is No-Go).
