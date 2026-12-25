// EdgeFlowARLensView — ARKit face-anchored 3D lens view (SceneKit + ARKit).
//
// Runs ARKit face tracking on the TrueDepth front camera and anchors the bundled
// aviator.usdz to ARFaceAnchor through ARSCNView's own anchor API (ARSCNViewDelegate
// nodeForAnchor), so ARSCNView keeps its internal session delegate and camera
// transform in sync with the live feed. Do NOT set arView.session.delegate here:
// replacing it freezes the SceneKit camera relative to the video background and the
// lens renders displaced.
//
// Auto-fit: every ARFaceAnchor update measures the face mesh (face-local meters)
// and scales/positions the glasses so the frame tracks the real face width at eye
// level, sits on the eye line, and floats just in front of the nose bridge. The
// JS lensScale / lensOffsetY / lensOffsetZ props are fine-tune multipliers on top.
// Model convention: faces +Z toward viewer, +Y up, origin at the nose bridge.
#import <UIKit/UIKit.h>
#import <ARKit/ARKit.h>
#import <SceneKit/SceneKit.h>
#import <React/RCTViewManager.h>
#import <React/RCTUIManager.h>

// aviator.usdz dimensions: 0.1327 m wide, origin at the bridge.
static const CGFloat kLensModelWidth = 0.1327;

@interface EdgeFlowARLensView : UIView <ARSCNViewDelegate>
@end

@implementation EdgeFlowARLensView {
  ARSCNView *_arView;
  SCNNode *_lensNode;
  SCNNode *_modelNode;
  SCNNode *_faceAnchorNode;
  NSMutableArray<SCNMaterial *> *_lensMaterials;
  BOOL _supported;
  BOOL _active;
  BOOL _paused;
  BOOL _tracking;
  BOOL _hasEmitted;
  BOOL _lastEmittedTracking;
  CGFloat _tint;            // 0.2 light .. 1.0 dark smoke lenses
  CGFloat _userScale;       // fine-tune multiplier on auto fit
  CGFloat _userOffsetY;     // meters
  CGFloat _userOffsetZ;     // meters
  CGFloat _autoScale;
  CGFloat _autoOffsetY;
  CGFloat _autoOffsetZ;
  BOOL _hasAutoFit;
  RCTDirectEventBlock _onTrackingChange;
}

- (instancetype)initWithFrame:(CGRect)frame {
  if ((self = [super initWithFrame:frame])) {
    self.backgroundColor = [UIColor blackColor];
    _supported = [ARFaceTrackingConfiguration isSupported];
    _tint = 1.0;
    _userScale = 1.0;
    _userOffsetY = 0.0;
    _userOffsetZ = 0.0;
    _autoScale = 1.0;
    _autoOffsetY = 0.0;
    _autoOffsetZ = 0.0;
    _hasAutoFit = NO;
    _lensMaterials = [NSMutableArray array];

    // Keep ARSCNView's default camera background; its delegate must stay ARSCNView's
    // own, so we wire the public `delegate` (ARSCNViewDelegate) instead.
    _arView = [[ARSCNView alloc] initWithFrame:self.bounds];
    _arView.scene = [SCNScene scene];
    _arView.delegate = self;
    [self addSubview:_arView];

    _lensNode = [SCNNode node];
    NSURL *url = [[NSBundle mainBundle] URLForResource:@"aviator" withExtension:@"usdz"];
    if (url != nil) {
      NSError *error = nil;
      SCNScene *lensScene = [SCNScene sceneWithURL:url options:nil error:&error];
      if (lensScene != nil) {
        _modelNode = [SCNNode node];
        for (SCNNode *child in lensScene.rootNode.childNodes) {
          [_modelNode addChildNode:child];
        }
        [self styleMaterialsInNode:_modelNode];
        [_lensNode addChildNode:_modelNode];
        [self applyLensOpacity];
      }
    }
    [self addSceneLights];
    [self applyLensTransform];
  }
  return self;
}

- (void)dealloc {
  _arView.delegate = nil;
  [_arView.session pause];
}

- (void)layoutSubviews {
  [super layoutSubviews];
  _arView.frame = self.bounds;
}

// SceneKit parses the USDZ materials, but ARKit's ambient-only lighting leaves
// physicallyBased metalness=1 gold black, and the USDZ lost the lens alpha. Replace
// each material by name with a blinn equivalent that reads correctly on camera.
- (void)styleMaterialsInNode:(SCNNode *)node {
  if (node.geometry != nil) {
    NSMutableArray<SCNMaterial *> *styled = [NSMutableArray array];
    for (SCNMaterial *source in node.geometry.materials) {
      NSString *name = source.name ?: @"";
      NSString *lower = [name lowercaseString];
      SCNMaterial *m = [SCNMaterial material];
      m.name = name;
      m.lightingModelName = SCNLightingModelBlinn;
      m.doubleSided = YES;
      if ([lower containsString:@"gold"] || [lower containsString:@"rim"] || [lower containsString:@"frame"]) {
        m.diffuse.contents = [UIColor colorWithRed:0.88 green:0.69 blue:0.30 alpha:1.0];
        m.specular.contents = [UIColor colorWithRed:1.0 green:0.94 blue:0.78 alpha:1.0];
        m.shininess = 0.55;
      } else if ([lower containsString:@"lens"]) {
        m.diffuse.contents = [UIColor colorWithRed:0.04 green:0.05 blue:0.07 alpha:1.0];
        m.specular.contents = [UIColor colorWithRed:0.55 green:0.60 blue:0.68 alpha:1.0];
        m.shininess = 0.85;
        m.transparencyMode = SCNTransparencyModeAOne;
        m.writesToDepthBuffer = NO;
        [_lensMaterials addObject:m];
      } else if ([lower containsString:@"pad"]) {
        m.diffuse.contents = [UIColor colorWithRed:0.62 green:0.65 blue:0.68 alpha:1.0];
        m.shininess = 0.12;
      } else {
        m.diffuse.contents = [UIColor colorWithRed:0.06 green:0.06 blue:0.07 alpha:1.0];
        m.shininess = 0.2;
      }
      [styled addObject:m];
    }
    node.geometry.materials = styled;
  }
  for (SCNNode *child in node.childNodes) {
    [self styleMaterialsInNode:child];
  }
}

- (void)addSceneLights {
  SCNNode *ambientNode = [SCNNode node];
  SCNLight *ambient = [SCNLight light];
  ambient.type = SCNLightTypeAmbient;
  ambient.intensity = 900;
  ambient.color = [UIColor whiteColor];
  ambientNode.light = ambient;
  [_arView.scene.rootNode addChildNode:ambientNode];

  SCNNode *keyNode = [SCNNode node];
  SCNLight *key = [SCNLight light];
  key.type = SCNLightTypeDirectional;
  key.intensity = 1100;
  key.color = [UIColor colorWithRed:1.0 green:0.97 blue:0.92 alpha:1.0];
  keyNode.light = key;
  keyNode.eulerAngles = SCNVector3Make(-0.35, 0.55, 0.0);
  [_arView.scene.rootNode addChildNode:keyNode];
}

- (void)applyLensOpacity {
  // SceneKit transparency: 1.0 opaque, 0.0 invisible. Tint 1.0 -> dark smoke
  // (0.85); tint 0.2 -> light (0.41).
  CGFloat transparency = 0.30 + _tint * 0.55;
  for (SCNMaterial *m in _lensMaterials) {
    m.transparency = transparency;
  }
}

- (void)applyLensTransform {
  if (_lensNode == nil) return;
  const CGFloat autoScale = _hasAutoFit ? _autoScale : 1.0;
  const CGFloat autoY = _hasAutoFit ? _autoOffsetY : 0.0;
  const CGFloat autoZ = _hasAutoFit ? _autoOffsetZ : 0.0;
  const CGFloat scale = autoScale * (_userScale > 0.0 ? _userScale : 1.0);
  const CGFloat y = autoY + _userOffsetY;
  const CGFloat z = autoZ + _userOffsetZ;
  SCNMatrix4 translate = SCNMatrix4MakeTranslation(0.0, y, z);
  SCNMatrix4 scaleM = SCNMatrix4MakeScale(scale, scale, scale);
  _lensNode.transform = SCNMatrix4Mult(translate, scaleM);
}

// Auto-fit from ARKit's 3D face mesh (face-local meters: +X sideways, +Y up,
// +Z out of the face). Width target = measured face width at its widest point
// (template/cheek line) +4%; vertical target = lens centres on the eye line;
// depth = bridge in front of the central face surface. Exponentially smoothed
// so the lens doesn't jitter with mesh updates.
- (void)updateAutoFitForFace:(ARFaceAnchor *)face {
  ARFaceGeometry *geometry = face.geometry;
  if (geometry == nil) return;
  const simd_float3 *v = geometry.vertices;
  const NSUInteger n = geometry.vertexCount;
  if (v == NULL || n == 0) return;

  float maxAbsX = 0.0f;
  float eyeLineY = 0.0f;
  for (NSUInteger i = 0; i < n; ++i) {
    const float ax = fabsf(v[i].x);
    if (ax > maxAbsX) {
      maxAbsX = ax;
      eyeLineY = v[i].y;
    }
  }
  if (maxAbsX <= 0.0f) return;

  float surfaceZ = -0.5f;
  for (NSUInteger i = 0; i < n; ++i) {
    if (fabsf(v[i].y - eyeLineY) < 0.02f && fabsf(v[i].x) < 0.05f) {
      if (v[i].z > surfaceZ) surfaceZ = v[i].z;
    }
  }
  if (surfaceZ < -0.4f) surfaceZ = 0.0f;

  // Face mesh max|x| includes the hidden temple/ear-side shell, ~1.25x the
  // visible face width, so aim at 0.82 * mesh width for glasses ~ face width.
  const CGFloat targetScale = MAX(0.70, MIN(1.30, ((2.0 * maxAbsX) * 0.82) / kLensModelWidth));
  // Model origin is at the top of the bridge; lens centres sit ~13 mm below the
  // origin at scale 1, so raise the origin to seat lens centres on the eye line.
  const CGFloat targetY = eyeLineY + 0.007 * targetScale;
  const CGFloat targetZ = surfaceZ + 0.010 * targetScale;

  if (!_hasAutoFit) {
    _autoScale = targetScale;
    _autoOffsetY = targetY;
    _autoOffsetZ = targetZ;
    _hasAutoFit = YES;
  } else {
    const CGFloat k = 0.18;
    _autoScale += (targetScale - _autoScale) * k;
    _autoOffsetY += (targetY - _autoOffsetY) * k;
    _autoOffsetZ += (targetZ - _autoOffsetZ) * k;
  }
  [self applyLensTransform];
}

- (void)emitTracking:(BOOL)tracking {
  if (_hasEmitted && _lastEmittedTracking == tracking) return;
  _hasEmitted = YES;
  _lastEmittedTracking = tracking;
  if (_onTrackingChange != nil) {
    _onTrackingChange(@{ @"tracking" : @(tracking), @"supported" : @(_supported) });
  }
}

- (void)startSession {
  if (!_supported || _active == NO) {
    [self emitTracking:NO];
    return;
  }
  ARFaceTrackingConfiguration *config = [[ARFaceTrackingConfiguration alloc] init];
  config.maximumNumberOfTrackedFaces = 1;
  [_arView.session runWithConfiguration:config
                                options:ARSessionRunOptionResetTracking | ARSessionRunOptionRemoveExistingAnchors];
  _paused = NO;
}

- (void)stopSession {
  [_arView.session pause];
  _tracking = NO;
  _hasAutoFit = NO;
  [self emitTracking:NO];
}

- (void)setActive:(BOOL)active {
  _active = active;
  if (active) {
    [self startSession];
  } else {
    [self stopSession];
  }
}

- (void)setPaused:(BOOL)paused {
  _paused = paused;
  if (!_active) return;
  if (paused) {
    [_arView.session pause];
    _tracking = NO;
    [self emitTracking:NO];
  } else {
    [self startSession];
  }
}

- (void)setLensOpacity:(CGFloat)value {
  _tint = MAX(0.0, MIN(1.0, value));
  [self applyLensOpacity];
}

- (void)setLensScale:(CGFloat)value {
  _userScale = value > 0.0 ? value : 1.0;
  [self applyLensTransform];
}

- (void)setLensOffsetY:(CGFloat)value {
  _userOffsetY = value;
  [self applyLensTransform];
}

- (void)setLensOffsetZ:(CGFloat)value {
  _userOffsetZ = value;
  [self applyLensTransform];
}

- (void)setOnTrackingChange:(RCTDirectEventBlock)block {
  _onTrackingChange = [block copy];
}

#pragma mark - ARSCNViewDelegate

- (SCNNode *)renderer:(id<SCNSceneRenderer>)renderer nodeForAnchor:(ARAnchor *)anchor {
  if (![anchor isKindOfClass:[ARFaceAnchor class]]) return nil;
  SCNNode *faceNode = [SCNNode node];
  [_lensNode removeFromParentNode];
  [faceNode addChildNode:_lensNode];
  _faceAnchorNode = faceNode;
  _hasAutoFit = NO;
  return faceNode;
}

- (void)renderer:(id<SCNSceneRenderer>)renderer didAddNode:(SCNNode *)node forAnchor:(ARAnchor *)anchor {
  if (![anchor isKindOfClass:[ARFaceAnchor class]]) return;
  [self updateAutoFitForFace:(ARFaceAnchor *)anchor];
  dispatch_async(dispatch_get_main_queue(), ^{
    self->_tracking = YES;
    [self emitTracking:YES];
  });
}

- (void)renderer:(id<SCNSceneRenderer>)renderer didUpdateNode:(SCNNode *)node forAnchor:(ARAnchor *)anchor {
  if (![anchor isKindOfClass:[ARFaceAnchor class]]) return;
  [self updateAutoFitForFace:(ARFaceAnchor *)anchor];
}

- (void)renderer:(id<SCNSceneRenderer>)renderer didRemoveNode:(SCNNode *)node forAnchor:(ARAnchor *)anchor {
  if (![anchor isKindOfClass:[ARFaceAnchor class]]) return;
  _hasAutoFit = NO;
  dispatch_async(dispatch_get_main_queue(), ^{
    self->_tracking = NO;
    [self emitTracking:NO];
  });
}

@end

@interface EdgeFlowARLensViewManager : RCTViewManager
@end

@implementation EdgeFlowARLensViewManager

RCT_EXPORT_MODULE(EdgeFlowARLensView)

+ (BOOL)requiresMainQueueSetup {
  return YES;
}

- (UIView *)view {
  return [[EdgeFlowARLensView alloc] initWithFrame:CGRectZero];
}

RCT_EXPORT_VIEW_PROPERTY(active, BOOL)
RCT_EXPORT_VIEW_PROPERTY(paused, BOOL)
RCT_EXPORT_VIEW_PROPERTY(lensOpacity, CGFloat)
RCT_EXPORT_VIEW_PROPERTY(lensScale, CGFloat)
RCT_EXPORT_VIEW_PROPERTY(lensOffsetY, CGFloat)
RCT_EXPORT_VIEW_PROPERTY(lensOffsetZ, CGFloat)
RCT_EXPORT_VIEW_PROPERTY(onTrackingChange, RCTDirectEventBlock)

@end
