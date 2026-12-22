// App-owned config plugin: runs after @harsimranjit/edgeflow-sdk and replaces the
// SDK's reference copy with EdgeFlow Lens product copy for the camera permission.
const { withInfoPlist } = require("@expo/config-plugins");

const CAMERA_COPY =
  "EdgeFlow Lens uses the front camera on this device for live AR effects and face landmarks. Camera frames stay on your device and are never uploaded.";

module.exports = function withLensCameraCopy(config) {
  return withInfoPlist(config, (cfg) => {
    cfg.modResults.NSCameraUsageDescription = CAMERA_COPY;
    return cfg;
  });
};
