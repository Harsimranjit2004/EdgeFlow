// EdgeFlowARLensView — ARKit face-anchored 3D lens view (SceneKit + ARKit).
//
// Runs ARKit face tracking on the TrueDepth front camera and anchors a USDZ lens
// (aviator.usdz, bundled by the Expo plugin) to the ARFaceAnchor transform, so the
// glasses follow the head's 6DoF pose (position + yaw/pitch/roll) like a snap-style
// 3D lens. The model is authored +Z toward viewer, +Y up, origin at nose bridge.
// JS props: active, paused, lensOpacity, lensScale, lensOffsetY, lensOffsetZ,
// onTrackingChange ({tracking, supported}).
#import <UIKit/UIKit.h>
#import <ARKit/ARKit.h>
#import <SceneKit/SceneKit.h>
#import <React/RCTViewManager.h>
#import <React/RCTUIManager.h>

@interface EdgeFlowARLensView : UIView <ARSessionDelegate>
@end

@implementation EdgeFlowARLensView {
  ARSCNView *_arView;
  SCNNode *_anchorNode;
  SCNNode *_modelNode;
  BOOL _supported;
  BOOL _active;
  BOOL _paused;
  BOOL _tracking;
  BOOL _hasEmitted;
  BOOL _lastEmittedTracking;
  CGFloat _lensOpacity;
  CGFloat _lensScale;
  CGFloat _lensOffsetY;
  CGFloat _lensOffsetZ;
  RCTDirectEventBlock _onTrackingChange;
}

- (instancetype)initWithFrame:(CGRect)frame {
  if ((self = [super initWithFrame:frame])) {
    self.backgroundColor = [UIColor blackColor];
    _supported = [ARFaceTrackingConfiguration isSupported];
    _lensOpacity = 1.0;
    _lensScale = 1.0;
    _lensOffsetY = 0.0;
    _lensOffsetZ = 0.0;

    _arView = [[ARSCNView alloc] initWithFrame:self.bounds];
    _arView.automaticallyUpdatesLighting = NO;
    _arView.scene = [SCNScene scene];
    _arView.scene.background.contents = [UIColor blackColor];
    _arView.session.delegate = self;
    [self addSubview:_arView];

    NSURL *url = [[NSBundle mainBundle] URLForResource:@"aviator" withExtension:@"usdz"];
    if (url != nil) {
      NSError *error = nil;
      SCNScene *lensScene = [SCNScene sceneWithURL:url options:nil error:&error];
      if (lensScene != nil) {
        _modelNode = [SCNNode node];
        for (SCNNode *child in lensScene.rootNode.childNodes) {
          [_modelNode addChildNode:child];
        }
        _modelNode.opacity = _lensOpacity;
        _anchorNode = [SCNNode node];
        [_anchorNode addChildNode:_modelNode];
        _anchorNode.hidden = YES;
        [_arView.scene.rootNode addChildNode:_anchorNode];
      }
    }
  }
  return self;
}

- (void)dealloc {
  _arView.session.delegate = nil;
  [_arView.session pause];
}

- (void)layoutSubviews {
  [super layoutSubviews];
  _arView.frame = self.bounds;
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
  if (_anchorNode != nil) _anchorNode.hidden = YES;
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
    if (_anchorNode != nil) _anchorNode.hidden = YES;
    [self emitTracking:NO];
  } else {
    [self startSession];
  }
}

- (void)setLensOpacity:(CGFloat)value {
  _lensOpacity = MAX(0.0, MIN(1.0, value));
  if (_modelNode != nil) _modelNode.opacity = _lensOpacity;
}

- (void)setLensScale:(CGFloat)value {
  _lensScale = value > 0.0 ? value : 1.0;
}

- (void)setLensOffsetY:(CGFloat)value { _lensOffsetY = value; }
- (void)setLensOffsetZ:(CGFloat)value { _lensOffsetZ = value; }

- (void)setOnTrackingChange:(RCTDirectEventBlock)block {
  _onTrackingChange = [block copy];
}

#pragma mark - ARSessionDelegate

- (void)session:(ARSession *)session didUpdateFrame:(ARFrame *)frame {
  ARFaceAnchor *face = nil;
  for (ARAnchor *anchor in frame.anchors) {
    if ([anchor isKindOfClass:[ARFaceAnchor class]]) {
      face = (ARFaceAnchor *)anchor;
      break;
    }
  }
  if (face == nil) {
    dispatch_async(dispatch_get_main_queue(), ^{
      if (self->_anchorNode != nil) self->_anchorNode.hidden = YES;
      self->_tracking = NO;
      [self emitTracking:NO];
    });
    return;
  }
  simd_float4x4 anchorTransform = face.transform;
  SCNMatrix4 m = SCNMatrix4FromMat4(anchorTransform);
  // Anchor local space: +Y up the face, +Z out of the face toward the viewer.
  m = SCNMatrix4Translate(m, 0.0, self->_lensOffsetY, self->_lensOffsetZ);
  m = SCNMatrix4Scale(m, self->_lensScale, self->_lensScale, self->_lensScale);
  dispatch_async(dispatch_get_main_queue(), ^{
    if (self->_anchorNode != nil) {
      self->_anchorNode.transform = m;
      self->_anchorNode.hidden = NO;
    }
    self->_tracking = YES;
    [self emitTracking:YES];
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
