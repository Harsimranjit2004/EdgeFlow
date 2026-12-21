// Metro config for the FaceMesh example.
//
// `@edgeflow/react-native` is linked from ../../bindings/react-native (file:
// dependency). Metro only watches the app folder by default, so the symlinked
// package outside the project root is invisible to the resolver. Watch the
// facade folder and point the package name at it explicitly.
const path = require("path");
const { getDefaultConfig } = require("expo/metro-config");

const projectRoot = __dirname;
const facadeRoot = path.resolve(projectRoot, "../../bindings/react-native");

const config = getDefaultConfig(projectRoot);

config.watchFolders = [projectRoot, facadeRoot];
config.resolver.nodeModulesPaths = [
  path.resolve(projectRoot, "node_modules"),
  path.resolve(facadeRoot, "node_modules"),
];
config.resolver.extraNodeModules = {
  ...config.resolver.extraNodeModules,
  "@edgeflow/react-native": facadeRoot,
};
if ("unstable_enableSymlinks" in config.resolver) {
  config.resolver.unstable_enableSymlinks = true;
}

module.exports = config;
