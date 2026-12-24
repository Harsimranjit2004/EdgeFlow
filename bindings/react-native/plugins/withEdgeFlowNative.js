// Expo config plugin for @harsimranjit/edgeflow-sdk native iOS module.
//
// Copies the package's native iOS sources, public headers, prebuilt runtime
// archives (iphoneos / iphonesimulator), and bundled FaceMesh reference model
// into an Expo prebuild Xcode project and wires linker/header settings.
const { withDangerousMod, withInfoPlist, withXcodeProject } = require("@expo/config-plugins");
const fs = require("fs");
const path = require("path");

const PACKAGE_ROOT = path.resolve(__dirname, "..");
const NATIVE_ROOT = path.join(PACKAGE_ROOT, "native", "ios");
const SOURCE_FILES = ["EdgeFlowModule.mm", "EdgeFlowCameraView.mm", "EdgeFlowModelModule.mm", "EdgeFlowRuntimeModule.mm", "EdgeFlowARLensView.mm"];
const HEADER_FILES = ["EdgeFlowLiveStats.h", "EdgeFlowBridge.h"];

function quote(value) {
  return `"${String(value).replace(/^"|"$/g, "")}"`;
}

function asList(value) {
  if (Array.isArray(value)) return value.map(quote);
  if (typeof value === "string" && value.length > 0) return [quote(value)];
  return ['"$(inherited)"'];
}

function stageFiles(projectRoot, iosRoot, appName) {
  const destination = path.join(iosRoot, appName);
  fs.mkdirSync(destination, { recursive: true });
  for (const name of [...SOURCE_FILES, ...HEADER_FILES]) {
    fs.copyFileSync(path.join(NATIVE_ROOT, name), path.join(destination, name));
  }
  const model = path.join(NATIVE_ROOT, "assets", "facemesh.pte");
  if (!fs.existsSync(model)) {
    throw new Error("withEdgeFlowNative: package native/ios/assets/facemesh.pte is missing");
  }
  fs.copyFileSync(model, path.join(destination, "facemesh.pte"));
  const lens = path.join(NATIVE_ROOT, "assets", "aviator.usdz");
  if (fs.existsSync(lens)) {
    fs.copyFileSync(lens, path.join(destination, "aviator.usdz"));
  }
}

module.exports = function withEdgeFlowNative(config) {
  config = withInfoPlist(config, (cfg) => {
    cfg.modResults.NSCameraUsageDescription =
      "EdgeFlow Face Lab uses the front camera on-device to detect face landmarks; camera frames never leave the device.";
    return cfg;
  });

  config = withDangerousMod(config, [
    "ios",
    async (cfg) => {
      stageFiles(cfg.modRequest.projectRoot, cfg.modRequest.platformProjectRoot, cfg.modRequest.projectName);
      return cfg;
    },
  ]);

  config = withXcodeProject(config, (cfg) => {
    const project = cfg.modResults;
    const appName = cfg.modRequest.projectName;
    const projectRoot = cfg.modRequest.projectRoot;
    const iosRoot = cfg.modRequest.platformProjectRoot;
    stageFiles(projectRoot, iosRoot, appName);

    const target = project.getFirstTarget();
    const groupKey =
      project.findPBXGroupKey({ name: appName }) ||
      project.getFirstProject().firstProject.mainGroup;

    for (const name of SOURCE_FILES) {
      project.addSourceFile(`${appName}/${name}`, { target: target.uuid }, groupKey);
    }
    project.addResourceFile(`${appName}/facemesh.pte`, { target: target.uuid }, groupKey);
    if (fs.existsSync(path.join(NATIVE_ROOT, "assets", "aviator.usdz"))) {
      project.addResourceFile(`${appName}/aviator.usdz`, { target: target.uuid }, groupKey);
    }

    const relInclude = path.relative(iosRoot, path.join(NATIVE_ROOT, "include"));
    const relRuntime = path.relative(iosRoot, path.join(NATIVE_ROOT, "runtime"));
    const headerPath = `$(SRCROOT)/${relInclude}`;
    const runtimePath = `$(SRCROOT)/${relRuntime}/$(PLATFORM_NAME)`;
    const linkerFlags = [
      `${runtimePath}/libedgeflow_runtime.a`,
      `${runtimePath}/libexecutorch.a`,
      "-force_load",
      `${runtimePath}/libkernels_optimized.a`,
      `${runtimePath}/libthreadpool.a`,
      "-framework", "Accelerate",
      "-framework", "Vision",
      "-framework", "CoreImage",
      "-framework", "AVFoundation",
      "-framework", "ARKit",
      "-framework", "SceneKit",
      "-lc++",
      "-lz",
    ];

    const buildConfigSection = project.pbxXCBuildConfigurationSection();
    for (const key of Object.keys(buildConfigSection)) {
      const entry = buildConfigSection[key];
      if (!entry || typeof entry !== "object" || !entry.buildSettings) continue;
      const settings = entry.buildSettings;
      if (settings.INFOPLIST_FILE !== `${appName}/Info.plist`) continue;
      settings.HEADER_SEARCH_PATHS = Array.from(new Set([...asList(settings.HEADER_SEARCH_PATHS), quote(headerPath)]));
      settings.IPHONEOS_DEPLOYMENT_TARGET = "17.0";
      settings.OTHER_LDFLAGS = [...asList(settings.OTHER_LDFLAGS), ...linkerFlags.map(quote)];
    }
    return cfg;
  });

  return config;
};
