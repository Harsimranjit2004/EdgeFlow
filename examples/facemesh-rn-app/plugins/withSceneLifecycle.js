// Expo config plugin: adopt the UIScene lifecycle in the generated iOS project.
//
// Apps linked against the iOS 26+ SDK are terminated at launch by UIKit when
// they still use the pre-scene UIApplicationDelegate lifecycle:
//   UIApplicationEvaluateRuntimeIssueForNoSceneLifecycleAdoption (EXC_BREAKPOINT)
//
// The Expo SDK 54 template predates that requirement, so this plugin:
//   1. adds UIApplicationSceneManifest to Info.plist pointing at SceneDelegate,
//   2. removes the app-delegate window creation and appends a SceneDelegate class
//      that starts React Native inside the window scene.
const { withAppDelegate, withInfoPlist } = require("@expo/config-plugins");

const SCENE_MANIFEST = {
  UIApplicationSupportsMultipleScenes: false,
  UISceneConfigurations: {
    UIWindowSceneSessionRoleApplication: [
      {
        UISceneConfigurationName: "Default Configuration",
        UISceneDelegateClassName: "$(PRODUCT_MODULE_NAME).SceneDelegate",
      },
    ],
  },
};

const SCENE_DELEGATE_CLASS = `// UIScene lifecycle adoption (required when linked against the iOS 26+ SDK).
// Without it UIKit terminates the app at launch with
// UIApplicationEvaluateRuntimeIssueForNoSceneLifecycleAdoption (SIGTRAP).
class SceneDelegate: UIResponder, UIWindowSceneDelegate {
  var window: UIWindow?

  func scene(
    _ scene: UIScene,
    willConnectTo session: UISceneSession,
    options connectionOptions: UIScene.ConnectionOptions
  ) {
    guard let windowScene = scene as? UIWindowScene,
          let appDelegate = UIApplication.shared.delegate as? AppDelegate,
          let factory = appDelegate.reactNativeFactory else {
      return
    }
    let window = UIWindow(windowScene: windowScene)
    self.window = window
    factory.startReactNative(
      withModuleName: "main",
      in: window,
      launchOptions: nil)
  }

  func scene(_ scene: UIScene, openURLContexts URLContexts: Set<UIOpenURLContext>) {
    for context in URLContexts {
      _ = RCTLinkingManager.application(
        UIApplication.shared,
        open: context.url,
        options: [:])
    }
  }
}

`;

function patchAppDelegate(contents) {
  if (contents.includes("class SceneDelegate")) return contents;
  let next = contents.replace(/\n\s*var window: UIWindow\?\n/, "\n");
  next = next.replace(
    /#if os\(iOS\) \|\| os\(tvOS\)\n\s*window = UIWindow\(frame: UIScreen\.main\.bounds\)\n\s*factory\.startReactNative\(\n\s*withModuleName: "main",\n\s*in: window,\n\s*launchOptions: launchOptions\)\n#endif\n/,
    "    // The root view is created by SceneDelegate (UIScene lifecycle).\n",
  );
  next = next.replace(
    "class ReactNativeDelegate: ExpoReactNativeFactoryDelegate {",
    `${SCENE_DELEGATE_CLASS}class ReactNativeDelegate: ExpoReactNativeFactoryDelegate {`,
  );
  return next;
}

module.exports = function withSceneLifecycle(config) {
  config = withInfoPlist(config, (cfg) => {
    cfg.modResults.UIApplicationSceneManifest = SCENE_MANIFEST;
    return cfg;
  });
  config = withAppDelegate(config, (cfg) => {
    if (cfg.modResults.language !== "swift") {
      throw new Error("withSceneLifecycle expects the Swift AppDelegate template");
    }
    cfg.modResults.contents = patchAppDelegate(cfg.modResults.contents);
    return cfg;
  });
  return config;
};
