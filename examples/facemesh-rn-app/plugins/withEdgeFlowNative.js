// Expo config plugin: wire the EdgeFlow iOS native module into the app target.
//
// Copies native/ios/EdgeFlowModule.mm and assets/models/facemesh.pte into the
// generated Xcode project, adds the .mm source and the .pte bundle resource,
// and sets header search paths + linker flags for the EdgeFlow runtime staged
// by scripts/build-ios-runtime.sh under ci-out/ios-runtime/<platform>/.
//
// The staged directory is keyed by Xcode's $(PLATFORM_NAME) (iphoneos or
// iphonesimulator) with identical file names, so one OTHER_LDFLAGS array
// serves both SDKs. Every array entry is written quoted: pbxproj serialization
// is verbatim, and CocoaPods/Xcode reject unquoted $(...) values.
const { withDangerousMod, withXcodeProject } = require("@expo/config-plugins");
const fs = require("fs");
const path = require("path");

const MODULE_FILES = ["EdgeFlowModule.mm", "EdgeFlowCameraView.mm", "EdgeFlowLiveStats.h"];

const RUNTIME = "$(SRCROOT)/../../../ci-out/ios-runtime/$(PLATFORM_NAME)";

const HEADER_SEARCH_PATHS = [
  "$(SRCROOT)/../../../core/include",
  "$(SRCROOT)/../../../core/src",
  "$(SRCROOT)/../../../third_party",
  "$(SRCROOT)/../../../third_party/executorch/runtime/core/portable_type/c10",
  "$(SRCROOT)/../../../third_party/executorch/cmake-out/include",
  "$(SRCROOT)/../../../.venv/lib/python3.11/site-packages/torch/include",
  "$(SRCROOT)/../../../.venv/lib/python3.11/site-packages/torch/include/torch/csrc/api/include",
];

const LINKER_FLAGS = [
  `${RUNTIME}/libedgeflow_runtime.a`,
  `${RUNTIME}/libexecutorch.a`,
  "-force_load",
  `${RUNTIME}/libkernels_optimized.a`,
  `${RUNTIME}/libthreadpool.a`,
  "-framework",
  "Accelerate",
  "-framework",
  "Vision",
  "-lc++",
  "-lz",
];

function quoteEntry(value) {
  return `"${String(value).replace(/^"|"$/g, "")}"`;
}

function asList(value) {
  if (Array.isArray(value)) return value.map(quoteEntry);
  if (typeof value === "string" && value.length > 0) return [quoteEntry(value)];
  return ['"$(inherited)"'];
}

function stageFiles(projectRoot, iosRoot, appName) {
  const destination = path.join(iosRoot, appName);
  fs.mkdirSync(destination, { recursive: true });
  for (const name of MODULE_FILES) {
    fs.copyFileSync(
      path.join(projectRoot, "native/ios", name),
      path.join(destination, name),
    );
  }
  const model = path.join(projectRoot, "assets/models/facemesh.pte");
  if (!fs.existsSync(model)) {
    throw new Error(
      "withEdgeFlowNative: assets/models/facemesh.pte is missing — run `npm run prepare-model` first",
    );
  }
  fs.copyFileSync(model, path.join(destination, "facemesh.pte"));
}

module.exports = function withEdgeFlowNative(config) {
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

    for (const name of MODULE_FILES) {
      if (!name.endsWith(".mm")) continue;
      project.addSourceFile(`${appName}/${name}`, { target: target.uuid }, groupKey);
    }
    project.addResourceFile(`${appName}/facemesh.pte`, { target: target.uuid }, groupKey);

    const buildConfigSection = project.pbxXCBuildConfigurationSection();
    for (const key of Object.keys(buildConfigSection)) {
      const entry = buildConfigSection[key];
      if (!entry || typeof entry !== "object" || !entry.buildSettings) continue;
      const settings = entry.buildSettings;
      if (settings.INFOPLIST_FILE !== `${appName}/Info.plist`) continue;

      const existingHeaders = asList(settings.HEADER_SEARCH_PATHS);
      settings.HEADER_SEARCH_PATHS = Array.from(
        new Set([...existingHeaders, ...HEADER_SEARCH_PATHS.map(quoteEntry)]),
      );
      settings.IPHONEOS_DEPLOYMENT_TARGET = "17.0";

      const existingLd = asList(settings.OTHER_LDFLAGS);
      // No de-duplication here: linker flags are ordered option/value pairs
      // (-framework X, -force_load Y), so removing "duplicate" tokens rewires
      // the pairs and clang mistakes a framework name for an input file.
      settings.OTHER_LDFLAGS = [...existingLd, ...LINKER_FLAGS.map(quoteEntry)];
    }
    return cfg;
  });

  return config;
};
