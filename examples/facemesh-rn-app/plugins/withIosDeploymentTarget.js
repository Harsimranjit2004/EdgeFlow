// Expo config plugin: raise every Pod target's deployment target to iOS 17.0.
//
// react-native-svg ships pod targets declared for iOS 12.4, which Xcode 27
// rejects (minimum supported is 15.0); the prebuilt ExecuTorch 1.5.0 slices are
// also built for iOS 17.0. Pinning all pods to 17.0 keeps the app linkable on
// this toolchain. The app target itself is raised in withEdgeFlowNative.
const { withPodfile } = require("@expo/config-plugins");

const DEPLOYMENT_TARGET = "17.0";
const MARKER = "EDGEFLOW_DEPLOYMENT_TARGET_PATCH";

module.exports = function withIosDeploymentTarget(config) {
  return withPodfile(config, (cfg) => {
    let contents = cfg.modResults.contents;
    if (!contents.includes(MARKER)) {
      const patch = [
        `    # ${MARKER}`,
        "    installer.pods_project.targets.each do |target|",
        "      target.build_configurations.each do |config|",
        `        config.build_settings['IPHONEOS_DEPLOYMENT_TARGET'] = '${DEPLOYMENT_TARGET}'`,
        "      end",
        "    end",
      ].join("\n");
      contents = contents.replace(/^(\s*)post_install do \|installer\|\n/m, (match) => `${match}${patch}\n`);
    }
    cfg.modResults.contents = contents;
    return cfg;
  });
};
