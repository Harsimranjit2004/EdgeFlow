// Native live FaceMesh camera view (iOS, no JS per-frame bridge).
//
// AVCaptureSession (front camera, 640x480 @ 30 fps, BGRA) -> per frame on a
// background queue: Apple Vision face box, square crop (1.5x face, 25% margin),
// 192x192 RGB float tensor, EdgeFlow ef_predictor_predict on the ExecuTorch
// runtime -> 468 landmarks mapped onto the preview (aspect-fill, mirrored) and
// drawn with CAShapeLayer. A HUD label reports live fps / mesh presence.
#import <AVFoundation/AVFoundation.h>
#import <CoreImage/CoreImage.h>
#import <React/RCTViewManager.h>
#import <UIKit/UIKit.h>
#import <Vision/Vision.h>

#include <edgeflow/edgeflow.h>
#import <mach/mach.h>
#include "adapter/executorch/register_builtin.h"
#import "EdgeFlowLiveStats.h"

#include <array>
#include <chrono>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace {

constexpr size_t kSide = 192;
constexpr size_t kLandmarks = 468;
constexpr size_t kOutputFloats = kLandmarks * 3 + 1;

// Bounded latest-frame queue: only one pending camera frame is retained. If
// inference is still busy when the next frame arrives, the older pending frame
// is released and counted as a drop; the camera callback never blocks.
constexpr size_t kLatestQueueCapacity = 1;
constexpr size_t kLatencyRing = 128;
constexpr double kStaleThresholdMs = 150.0;

struct LiveMetrics {
    std::mutex mutex;
    uint64_t cameraFrames = 0;
    uint64_t processedFrames = 0;
    uint64_t queueDrops = 0;
    uint64_t queueHighWater = 0;
    uint64_t queueDepth = 0;
    uint64_t staleResults = 0;
    uint64_t predictErrors = 0;
    uint64_t lastResultSeq = 0;
    double lastCaptureTimestampMs = 0.0;
    double lastAgeMs = 0.0;
    double cameraFps = 0.0;
    double inferFps = 0.0;
    double renderFps = 0.0;
    double lastRenderTime = 0.0;
    uint64_t renderFrames = 0;
    bool faceDetected = false;
    float presence = 0.0f;
    std::string streamState = "idle";
    std::string lastError;
    double lastInferMs = 0.0;
    double lastE2eMs = 0.0;
    std::array<double, kLatencyRing> inferRing{};
    std::array<double, kLatencyRing> e2eRing{};
    size_t ringCount = 0;
    size_t ringNext = 0;
};

LiveMetrics &Metrics() {
    static LiveMetrics metrics;
    return metrics;
}

double Percentile(const std::array<double, kLatencyRing> &ring, size_t count, double p) {
    if (count == 0) return 0.0;
    std::array<double, kLatencyRing> copy = ring;
    std::sort(copy.begin(), copy.begin() + (long)std::min(count, kLatencyRing));
    const size_t n = std::min(count, kLatencyRing);
    const size_t index = (size_t)std::min<double>(n - 1, std::ceil(p * n) - 1.0);
    return copy[index];
}

void RecordLatency(double inferMs, double e2eMs) {
    LiveMetrics &m = Metrics();
    std::lock_guard<std::mutex> lock(m.mutex);
    m.lastInferMs = inferMs;
    m.lastE2eMs = e2eMs;
    m.inferRing[m.ringNext] = inferMs;
    m.e2eRing[m.ringNext] = e2eMs;
    m.ringNext = (m.ringNext + 1) % kLatencyRing;
    m.ringCount = std::min(m.ringCount + 1, kLatencyRing);
}

void SetStreamState(const char *state) {
    LiveMetrics &m = Metrics();
    std::lock_guard<std::mutex> lock(m.mutex);
    m.streamState = state != nullptr ? state : "idle";
}

void SetLastError(const char *error) {
    LiveMetrics &m = Metrics();
    std::lock_guard<std::mutex> lock(m.mutex);
    m.lastError = error != nullptr ? error : "";
}

void ResetLatencyRing() {
    LiveMetrics &m = Metrics();
    std::lock_guard<std::mutex> lock(m.mutex);
    m.cameraFrames = 0;
    m.processedFrames = 0;
    m.queueDrops = 0;
    m.queueHighWater = 0;
    m.queueDepth = 0;
    m.staleResults = 0;
    m.predictErrors = 0;
    m.lastResultSeq = 0;
    m.lastCaptureTimestampMs = 0.0;
    m.lastAgeMs = 0.0;
    m.cameraFps = 0.0;
    m.inferFps = 0.0;
    m.renderFps = 0.0;
    m.lastRenderTime = 0.0;
    m.renderFrames = 0;
    m.faceDetected = false;
    m.presence = 0.0f;
    m.streamState = "idle";
    m.lastError.clear();
    m.lastInferMs = 0.0;
    m.lastE2eMs = 0.0;
    m.inferRing.fill(0.0);
    m.e2eRing.fill(0.0);
    m.ringCount = 0;
    m.ringNext = 0;
}

// MediaPipe canonical face mesh contours.
struct Contour {
    const int *indices;
    size_t count;
    bool closed;
};
const int kFaceOval[] = {10, 338, 297, 332, 284, 251, 389, 356, 454, 323, 361, 288, 397, 365, 379, 378,
                         400, 377, 152, 148, 176, 149, 150, 136, 172, 58, 132, 93, 234, 127, 162, 21,
                         54, 103, 67, 109};
const int kLeftEye[] = {33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246};
const int kRightEye[] = {263, 249, 390, 373, 374, 380, 381, 382, 362, 398, 384, 385, 386, 387, 388, 466};
const int kLeftBrow[] = {70, 63, 105, 66, 107, 55, 65, 52, 53, 46};
const int kRightBrow[] = {300, 293, 334, 296, 336, 285, 295, 282, 283, 276};
const int kLipsOuter[] = {61, 146, 91, 181, 84, 17, 314, 405, 321, 375, 291, 409, 270, 269, 267, 0,
                          37, 39, 40, 185};
const int kLipsInner[] = {78, 95, 88, 178, 87, 14, 317, 402, 318, 324, 308, 415, 310, 311, 312, 13,
                          82, 81, 80, 191};
const int kNoseBridge[] = {168, 6, 197, 195, 5, 4, 1, 19, 94};
const int kNoseBase[] = {98, 97, 2, 326, 327};
const Contour kContours[] = {
    {kFaceOval, sizeof(kFaceOval) / sizeof(int), true},
    {kLeftEye, sizeof(kLeftEye) / sizeof(int), true},
    {kRightEye, sizeof(kRightEye) / sizeof(int), true},
    {kLeftBrow, sizeof(kLeftBrow) / sizeof(int), false},
    {kRightBrow, sizeof(kRightBrow) / sizeof(int), false},
    {kLipsOuter, sizeof(kLipsOuter) / sizeof(int), true},
    {kLipsInner, sizeof(kLipsInner) / sizeof(int), true},
    {kNoseBridge, sizeof(kNoseBridge) / sizeof(int), false},
    {kNoseBase, sizeof(kNoseBase) / sizeof(int), false},
};

void StageModel(NSString *root) {
    NSFileManager *fm = [NSFileManager defaultManager];
    [fm createDirectoryAtPath:root withIntermediateDirectories:YES attributes:nil error:nil];
    NSString *bundled = [[NSBundle mainBundle] pathForResource:@"facemesh" ofType:@"pte"];
    NSString *destination = [root stringByAppendingPathComponent:@"facemesh.pte"];
    if (bundled != nil && ![fm fileExistsAtPath:destination]) {
        [fm copyItemAtPath:bundled toPath:destination error:nil];
    }
}

std::string DocumentsModelsDir() {
    NSArray<NSString *> *paths = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES);
    NSString *docs = paths.firstObject ?: NSTemporaryDirectory();
    return [docs stringByAppendingPathComponent:@"models"].UTF8String ?: "";
}

}  // namespace

double FootprintMB() {
    task_vm_info_data_t info;
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    const kern_return_t result = task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &count);
    if (result != KERN_SUCCESS) return 0.0;
    return (double)info.phys_footprint / (1024.0 * 1024.0);
}

NSDictionary *EdgeFlowLiveStatsSnapshot(void) {
    LiveMetrics &m = Metrics();
    std::lock_guard<std::mutex> lock(m.mutex);
    return @{
        @"queueCapacity" : @(kLatestQueueCapacity),
        @"cameraFrames" : @(m.cameraFrames),
        @"processedFrames" : @(m.processedFrames),
        @"queueDrops" : @(m.queueDrops),
        @"queueHighWater" : @(m.queueHighWater),
        @"queueDepth" : @(m.queueDepth),
        @"staleResults" : @(m.staleResults),
        @"staleThresholdMs" : @(kStaleThresholdMs),
        @"predictErrors" : @(m.predictErrors),
        @"lastResultSeq" : @(m.lastResultSeq),
        @"lastCaptureTimestampMs" : @(m.lastCaptureTimestampMs),
        @"lastAgeMs" : @(m.lastAgeMs),
        @"footprintMB" : @(FootprintMB()),
        @"cameraFps" : @(m.cameraFps),
        @"inferFps" : @(m.inferFps),
        @"inferMs" : @(m.lastInferMs),
        @"e2eMs" : @(m.lastE2eMs),
        @"inferP50Ms" : @(Percentile(m.inferRing, m.ringCount, 0.50)),
        @"inferP95Ms" : @(Percentile(m.inferRing, m.ringCount, 0.95)),
        @"inferP99Ms" : @(Percentile(m.inferRing, m.ringCount, 0.99)),
        @"e2eP50Ms" : @(Percentile(m.e2eRing, m.ringCount, 0.50)),
        @"e2eP95Ms" : @(Percentile(m.e2eRing, m.ringCount, 0.95)),
        @"e2eP99Ms" : @(Percentile(m.e2eRing, m.ringCount, 0.99)),
        @"renderFps" : @(m.renderFps),
        @"renderFrames" : @(m.renderFrames),
        @"faceDetected" : @(m.faceDetected),
        @"presence" : @(m.presence),
        @"streamState" : [NSString stringWithUTF8String:m.streamState.c_str()],
        @"lastError" : [NSString stringWithUTF8String:m.lastError.c_str()],
        @"samples" : @(m.ringCount),
    };
}

void EdgeFlowLiveStatsReset(void) {
    ResetLatencyRing();
}

@interface EdgeFlowCameraView : UIView <AVCaptureVideoDataOutputSampleBufferDelegate>
@property(nonatomic, assign, getter=isPaused) BOOL paused;
@property(nonatomic, assign) BOOL meshVisible;
@property(nonatomic, copy) NSString *overlayStyle;
@property(nonatomic, copy) NSString *filterStyle;
@end

@implementation EdgeFlowCameraView {
    AVCaptureSession *_session;
    AVCaptureVideoPreviewLayer *_previewLayer;
    CIContext *_ciContext;
    CAShapeLayer *_lineLayer;
    CAShapeLayer *_dotLayer;
    UILabel *_hudLabel;
    dispatch_queue_t _sessionQueue;
    dispatch_queue_t _captureQueue;
    dispatch_queue_t _processQueue;
    BOOL _configured;
    std::atomic<bool> _running;
    std::atomic<bool> _pausedFlag;
    std::atomic<bool> _meshVisibleFlag;
    std::mutex _styleMutex;
    std::string _overlayStyle;
    std::string _filterStyle;
    CAShapeLayer *_effectLayer;
    std::mutex _pendingMutex;
    CMSampleBufferRef _pendingFrame;
    NSTimeInterval _pendingCapturedAt;
    uint64_t _pendingSequence;
    uint64_t _captureSequence;
    uint64_t _lastResultSequence;
    bool _draining;
    NSTimeInterval _lastCameraArrival;
    NSTimeInterval _lastProcessedAt;
    std::mutex _predictorMutex;
    ef_engine_t *_engine;
    ef_predictor_t *_predictor;
    std::vector<float> _previousPoints;
    double _smoothedFps;
    NSTimeInterval _lastFrameTime;
    NSUInteger _frameCounter;
    double _lastInferMs;
    double _lastE2eMs;
}

- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        _session = [[AVCaptureSession alloc] init];
        _session.sessionPreset = AVCaptureSessionPreset640x480;
        _sessionQueue = dispatch_queue_create("dev.edgeflow.camera.session", DISPATCH_QUEUE_SERIAL);
        _captureQueue = dispatch_queue_create("dev.edgeflow.camera.capture", DISPATCH_QUEUE_SERIAL);
        _processQueue = dispatch_queue_create("dev.edgeflow.camera.process", DISPATCH_QUEUE_SERIAL);
        _pendingFrame = NULL;
        _pendingCapturedAt = 0.0;
        _pendingSequence = 0;
        _captureSequence = 0;
        _lastResultSequence = 0;
        _draining = false;
        _lastCameraArrival = 0.0;
        _lastProcessedAt = 0.0;
        ResetLatencyRing();
        _running = false;
        _pausedFlag = false;
        _meshVisibleFlag = true;
        _overlayStyle = "combined";
        _filterStyle = "none";
        _configured = NO;
        _engine = nullptr;
        _predictor = nullptr;
        _smoothedFps = 0.0;
        _lastFrameTime = 0.0;
        _frameCounter = 0;
        _lastInferMs = 0.0;
        _lastE2eMs = 0.0;

        self.backgroundColor = [UIColor blackColor];
        self.clipsToBounds = YES;

        _ciContext = [CIContext contextWithOptions:nil];
        _previewLayer = [AVCaptureVideoPreviewLayer layerWithSession:_session];
        _previewLayer.videoGravity = AVLayerVideoGravityResizeAspectFill;
        [self.layer addSublayer:_previewLayer];

        _lineLayer = [CAShapeLayer layer];
        _lineLayer.fillColor = [UIColor clearColor].CGColor;
        _lineLayer.strokeColor = [UIColor colorWithRed:0.21 green:0.82 blue:0.50 alpha:1.0].CGColor;
        _lineLayer.lineWidth = 1.5;
        [self.layer addSublayer:_lineLayer];

        _dotLayer = [CAShapeLayer layer];
        _dotLayer.fillColor = [UIColor colorWithRed:0.21 green:0.82 blue:0.50 alpha:0.9].CGColor;
        _dotLayer.strokeColor = [UIColor clearColor].CGColor;
        [self.layer addSublayer:_dotLayer];

        _effectLayer = [CAShapeLayer layer];
        _effectLayer.fillColor = [UIColor clearColor].CGColor;
        _effectLayer.strokeColor = [UIColor clearColor].CGColor;
        _effectLayer.lineWidth = 2.5;
        _effectLayer.lineJoin = kCALineJoinRound;
        [self.layer addSublayer:_effectLayer];

        _hudLabel = [[UILabel alloc] initWithFrame:CGRectZero];
        _hudLabel.textColor = [UIColor whiteColor];
        _hudLabel.backgroundColor = [UIColor colorWithWhite:0.0 alpha:0.55];
        _hudLabel.font = [UIFont monospacedSystemFontOfSize:10 weight:UIFontWeightMedium];
        _hudLabel.text = @"native live · queue 1 latest-only · starting...";
        _hudLabel.numberOfLines = 2;
        [self addSubview:_hudLabel];
    }
    return self;
}

- (BOOL)isPaused {
    return _pausedFlag.load();
}

- (void)setPaused:(BOOL)paused {
    _pausedFlag.store(paused);
    SetStreamState(paused ? "paused" : (_running.load() ? "camera_active" : "idle"));
    if (paused) {
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_lineLayer.path = nil;
            self->_dotLayer.path = nil;
            self->_effectLayer.path = nil;
            self->_hudLabel.text = @"paused — inference idle";
        });
    }
}

- (BOOL)meshVisible {
    return _meshVisibleFlag.load();
}

- (void)setMeshVisible:(BOOL)meshVisible {
    _meshVisibleFlag.store(meshVisible);
    if (!meshVisible) {
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_lineLayer.path = nil;
            self->_dotLayer.path = nil;
        });
    }
}

- (NSString *)overlayStyle {
    std::lock_guard<std::mutex> lock(_styleMutex);
    return [NSString stringWithUTF8String:_overlayStyle.c_str()];
}

- (void)setOverlayStyle:(NSString *)overlayStyle {
    std::lock_guard<std::mutex> lock(_styleMutex);
    NSString *normalized = [overlayStyle isKindOfClass:[NSString class]] ? overlayStyle.lowercaseString : @"combined";
    if (![normalized isEqualToString:@"outline"] && ![normalized isEqualToString:@"points"] && ![normalized isEqualToString:@"combined"]) {
        normalized = @"combined";
    }
    _overlayStyle = normalized.UTF8String;
}

- (NSString *)filterStyle {
    std::lock_guard<std::mutex> lock(_styleMutex);
    return [NSString stringWithUTF8String:_filterStyle.c_str()];
}

- (void)setFilterStyle:(NSString *)filterStyle {
    std::lock_guard<std::mutex> lock(_styleMutex);
    NSString *normalized = [filterStyle isKindOfClass:[NSString class]] ? filterStyle.lowercaseString : @"none";
    if (![normalized isEqualToString:@"glasses"] && ![normalized isEqualToString:@"hat"] &&
        ![normalized isEqualToString:@"paint"] && ![normalized isEqualToString:@"neon"]) {
        normalized = @"none";
    }
    _filterStyle = normalized.UTF8String;
}

- (void)layoutSubviews {
    [super layoutSubviews];
    _previewLayer.frame = self.bounds;
    _lineLayer.frame = self.bounds;
    _dotLayer.frame = self.bounds;
    _effectLayer.frame = self.bounds;
    _hudLabel.frame = CGRectMake(8, self.bounds.size.height - 42, self.bounds.size.width - 16, 34);
}

- (void)didMoveToWindow {
    [super didMoveToWindow];
    if (self.window != nil) {
        [self startCamera];
    } else {
        [self stopCamera];
    }
}

- (void)dealloc {
    [self stopCamera];
    dispatch_sync(_sessionQueue, ^{
        for (AVCaptureInput *input in self->_session.inputs) [self->_session removeInput:input];
        for (AVCaptureOutput *output in self->_session.outputs) [self->_session removeOutput:output];
    });
}

- (void)configureSession {
    if (_configured) return;
    [_session beginConfiguration];
    AVCaptureDeviceDiscoverySession *discovery = [AVCaptureDeviceDiscoverySession
        discoverySessionWithDeviceTypes:@[AVCaptureDeviceTypeBuiltInWideAngleCamera]
                              mediaType:AVMediaTypeVideo
                               position:AVCaptureDevicePositionFront];
    AVCaptureDevice *device = discovery.devices.firstObject;
    if (device == nil) {
        [_session commitConfiguration];
        SetStreamState("camera_unavailable");
        SetLastError("no front camera available");
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_hudLabel.text = @"no front camera available";
        });
        return;
    }
    NSError *error = nil;
    AVCaptureDeviceInput *input = [AVCaptureDeviceInput deviceInputWithDevice:device error:&error];
    if (input == nil || ![_session canAddInput:input]) {
        SetStreamState("camera_unavailable");
        SetLastError("front camera input unavailable");
        [_session commitConfiguration];
        return;
    }
    [_session addInput:input];

    AVCaptureVideoDataOutput *output = [[AVCaptureVideoDataOutput alloc] init];
    output.videoSettings = @{(id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA)};
    output.alwaysDiscardsLateVideoFrames = YES;
    [output setSampleBufferDelegate:self queue:_captureQueue];
    if ([_session canAddOutput:output]) [_session addOutput:output];

    // Data output stays sensor-native landscape; CoreImage rotates + mirrors
    // each frame to the upright selfie orientation matching the preview.
    for (AVCaptureConnection *connection in output.connections) {
        connection.automaticallyAdjustsVideoMirroring = NO;
        connection.videoMirrored = NO;
    }
    _previewLayer.connection.automaticallyAdjustsVideoMirroring = NO;
    _previewLayer.connection.videoMirrored = YES;

    edgeflow::adapter::executorch::register_builtin_resolver();
    const std::string root = DocumentsModelsDir();
    StageModel([NSString stringWithUTF8String:root.c_str()]);
    ef_engine_config_t config;
    std::memset(&config, 0, sizeof config);
    config.struct_size = sizeof config;
    config.struct_version = EF_ENGINE_CONFIG_VERSION;
    config.max_sessions = 1;
    config.storage_root = root.c_str();
    ef_engine_t *engine = nullptr;
    if (ef_engine_create(&config, &engine) == EF_OK) {
        const std::string modelPath = root + "/facemesh.pte";
        ef_predictor_t *predictor = nullptr;
        if (ef_predictor_create(engine, modelPath.c_str(), &predictor) == EF_OK) {
            std::lock_guard<std::mutex> lock(_predictorMutex);
            _engine = engine;
            _predictor = predictor;
        } else {
            ef_engine_destroy(engine);
            SetStreamState("model_unavailable");
            SetLastError("createPredictor failed");
        }
    } else {
        SetStreamState("model_unavailable");
        SetLastError("createEngine failed");
    }
    [_session commitConfiguration];
    _configured = YES;
}

- (void)startCamera {
    dispatch_async(_sessionQueue, ^{
        if (self->_running.load()) return;
        AVAuthorizationStatus status = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
        if (status == AVAuthorizationStatusDenied || status == AVAuthorizationStatusRestricted) {
            SetStreamState("permission_denied");
            SetLastError("camera permission denied");
            dispatch_async(dispatch_get_main_queue(), ^{ self->_hudLabel.text = @"camera permission denied"; });
            return;
        }
        SetStreamState("starting");
        [self configureSession];
        if (self->_predictor == nullptr) {
            SetStreamState("model_unavailable");
            SetLastError("model load failed");
            dispatch_async(dispatch_get_main_queue(), ^{ self->_hudLabel.text = @"model load failed"; });
        } else {
            SetStreamState("camera_active");
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            [UIApplication sharedApplication].idleTimerDisabled = YES;
        });
        [self->_session startRunning];
        self->_running.store(true);
    });
}

- (void)stopCamera {
    _running.store(false);
    SetStreamState("stopped");
    dispatch_async(dispatch_get_main_queue(), ^{
        [UIApplication sharedApplication].idleTimerDisabled = NO;
    });
    {
        std::lock_guard<std::mutex> lock(_pendingMutex);
        if (_pendingFrame != NULL) {
            CFRelease(_pendingFrame);
            _pendingFrame = NULL;
        }
        _pendingCapturedAt = 0.0;
        _draining = false;
    }
    dispatch_async(_sessionQueue, ^{
        if ([self->_session isRunning]) [self->_session stopRunning];
        std::lock_guard<std::mutex> lock(self->_predictorMutex);
        if (self->_predictor != nullptr) {
            ef_predictor_destroy(self->_predictor);
            self->_predictor = nullptr;
        }
        if (self->_engine != nullptr) {
            ef_engine_destroy(self->_engine);
            self->_engine = nullptr;
        }
    });
}

- (void)captureOutput:(AVCaptureOutput *)output
    didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer
           fromConnection:(AVCaptureConnection *)connection {
    if (!_running.load()) return;
    const NSTimeInterval arrival = CACurrentMediaTime();
    LiveMetrics &metrics = Metrics();
    bool schedule = false;
    if (_pausedFlag.load()) {
        std::lock_guard<std::mutex> mlock(metrics.mutex);
        metrics.cameraFrames += 1;
        if (_lastCameraArrival > 0.0) {
            const double instant = 1.0 / std::max(arrival - _lastCameraArrival, 1e-4);
            metrics.cameraFps = metrics.cameraFps <= 0.0 ? instant : metrics.cameraFps * 0.85 + instant * 0.15;
        }
        _lastCameraArrival = arrival;
        return;
    }
    {
        std::lock_guard<std::mutex> lock(_pendingMutex);
        if (_pendingFrame != NULL) {
            // Queue is capacity 1: replace the older pending frame and count it.
            CFRelease(_pendingFrame);
            _pendingFrame = NULL;
            {
                std::lock_guard<std::mutex> mlock(metrics.mutex);
                metrics.queueDrops += 1;
            }
        }
        _pendingFrame = (CMSampleBufferRef)CFRetain(sampleBuffer);
        _pendingCapturedAt = arrival;
        _pendingSequence = ++_captureSequence;
        if (!_draining) {
            _draining = true;
            schedule = true;
        }
        {
            std::lock_guard<std::mutex> mlock(metrics.mutex);
            metrics.queueHighWater = std::max<uint64_t>(metrics.queueHighWater, 1);
            metrics.queueDepth = 1;
            metrics.cameraFrames += 1;
            if (_lastCameraArrival > 0.0) {
                const double instant = 1.0 / std::max(arrival - _lastCameraArrival, 1e-4);
                metrics.cameraFps = metrics.cameraFps <= 0.0
                    ? instant
                    : metrics.cameraFps * 0.85 + instant * 0.15;
            }
        }
        _lastCameraArrival = arrival;
    }
    if (schedule) {
        dispatch_async(_processQueue, ^{
            [self drainLatestFrames];
        });
    }
}

- (void)drainLatestFrames {
    while (true) {
        CMSampleBufferRef frame = NULL;
        NSTimeInterval capturedAt = 0.0;
        uint64_t sequence = 0;
        {
            std::lock_guard<std::mutex> lock(_pendingMutex);
            if (!_running.load()) {
                if (_pendingFrame != NULL) { CFRelease(_pendingFrame); _pendingFrame = NULL; }
                _draining = false;
                return;
            }
            if (_pendingFrame == NULL) {
                _draining = false;
                return;
            }
            frame = _pendingFrame;
            capturedAt = _pendingCapturedAt;
            sequence = _pendingSequence;
            _pendingFrame = NULL;
            {
                LiveMetrics &metrics = Metrics();
                std::lock_guard<std::mutex> mlock(metrics.mutex);
                metrics.queueDepth = 0;
            }
        }
        @autoreleasepool {
            [self processSampleBuffer:frame capturedAt:capturedAt sequence:sequence];
        }
        CFRelease(frame);
    }
}

- (void)processSampleBuffer:(CMSampleBufferRef)sampleBuffer capturedAt:(NSTimeInterval)capturedAt sequence:(uint64_t)sequence {
    @autoreleasepool {
        CVPixelBufferRef pixelBuffer = CMSampleBufferGetImageBuffer(sampleBuffer);
        if (pixelBuffer == NULL) return;

        // 0. Sensor-native buffers are landscape; rotate + mirror into an
        // upright selfie-oriented CIImage so Vision, the crop and the overlay
        // share one coordinate space matching the mirrored preview.
        CIImage *ci = [CIImage imageWithCVPixelBuffer:pixelBuffer options:nil];
        ci = [ci imageByApplyingOrientation:kCGImagePropertyOrientationLeftMirrored];
        const CGRect rawExtent = ci.extent;
        ci = [ci imageByApplyingTransform:CGAffineTransformMakeTranslation(-rawExtent.origin.x, -rawExtent.origin.y)];
        const CGRect extent = ci.extent;
        const double imageWidth = extent.size.width;
        const double imageHeight = extent.size.height;
        if (imageWidth <= 0 || imageHeight <= 0) return;

        // 1. Apple Vision face box on the upright image.
        BOOL faceDetected = NO;
        CGRect face = CGRectZero;
        @try {
            VNImageRequestHandler *handler = [[VNImageRequestHandler alloc]
                initWithCIImage:ci
                     orientation:kCGImagePropertyOrientationUp
                         options:@{}];
            VNDetectFaceRectanglesRequest *request = [[VNDetectFaceRectanglesRequest alloc] init];
            [handler performRequests:@[request] error:nil];
            double bestArea = 0.0;
            for (VNFaceObservation *observation in request.results) {
                const CGRect box = observation.boundingBox;
                const double area = box.size.width * box.size.height;
                if (area > bestArea) {
                    bestArea = area;
                    face = CGRectMake(box.origin.x * imageWidth,
                                      (1.0 - box.origin.y - box.size.height) * imageHeight,
                                      box.size.width * imageWidth, box.size.height * imageHeight);
                    faceDetected = YES;
                }
            }
        } @catch (NSException *exception) {
            (void)exception;
        }

        // 2. Square face crop (1.5x face box, 25% margin per side; centre fallback).
        const double minSide = std::min(imageWidth, imageHeight);
        double side;
        double cropX;
        double cropY;
        if (faceDetected) {
            side = std::min(minSide, (double)std::max(face.size.width, face.size.height) * 1.5);
            const double cx = face.origin.x + face.size.width / 2.0;
            const double cy = face.origin.y + face.size.height / 2.0;
            cropX = std::min(std::max(cx - side / 2.0, 0.0), imageWidth - side);
            cropY = std::min(std::max(cy - side / 2.0, 0.0), imageHeight - side);
        } else {
            side = minSide;
            cropX = (imageWidth - side) / 2.0;
            cropY = (imageHeight - side) / 2.0;
        }

        // 3. Render the crop to 192x192 RGBA8 via CoreImage, then convert to
        // [1, 3, 192, 192] channels-first RGB float32 in [0, 1].
        // CIImage coordinates are bottom-left origin.
        const CGRect cropRect = CGRectMake(cropX, imageHeight - (cropY + side), side, side);
        CGImageRef cropped = [_ciContext createCGImage:ci fromRect:cropRect];
        if (cropped == NULL) return;
        std::vector<uint8_t> rgba(kSide * kSide * 4, 0);
        CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceRGB();
        CGContextRef bitmap = CGBitmapContextCreate(rgba.data(), kSide, kSide, 8, kSide * 4, colorSpace,
                                                    kCGImageAlphaNoneSkipLast | kCGBitmapByteOrder32Big);
        CGColorSpaceRelease(colorSpace);
        if (bitmap == NULL) {
            CGImageRelease(cropped);
            return;
        }
        CGContextSetInterpolationQuality(bitmap, kCGInterpolationMedium);
        CGContextDrawImage(bitmap, CGRectMake(0, 0, kSide, kSide), cropped);
        CGContextRelease(bitmap);
        CGImageRelease(cropped);

        std::vector<float> tensor(kSide * kSide * 3);
        const size_t plane = kSide * kSide;
        for (size_t index = 0; index < plane; ++index) {
            tensor[index] = rgba[index * 4] / 255.0f;
            tensor[plane + index] = rgba[index * 4 + 1] / 255.0f;
            tensor[2 * plane + index] = rgba[index * 4 + 2] / 255.0f;
        }

        // 4. EdgeFlow predict on the same queue (no JS bridge).
        std::vector<float> outputCopy;
        {
            std::lock_guard<std::mutex> lock(_predictorMutex);
            if (_predictor == nullptr) return;
            ef_tensor_desc_t desc;
            std::memset(&desc, 0, sizeof desc);
            desc.struct_size = sizeof desc;
            desc.struct_version = EF_TENSOR_DESC_VERSION;
            desc.dtype = EF_DTYPE_FLOAT32;
            desc.rank = 4;
            desc.shape[0] = 1;
            desc.shape[1] = 3;
            desc.shape[2] = (int64_t)kSide;
            desc.shape[3] = (int64_t)kSide;
            desc.data = tensor.data();
            desc.data_size = tensor.size() * sizeof(float);
            ef_buf_t *buffer = nullptr;
            const auto predictStart = std::chrono::steady_clock::now();
            const ef_status_t predictStatus = ef_predictor_predict(_predictor, &desc, &buffer);
            const double predictMs = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - predictStart).count();
            if (predictStatus != EF_OK || buffer == nullptr) {
                LiveMetrics &m = Metrics();
                std::lock_guard<std::mutex> mlock(m.mutex);
                m.predictErrors += 1;
                return;
            }
            const void *view = nullptr;
            size_t size = 0;
            bool copied = false;
            if (ef_buf_data(buffer, &view, &size) == EF_OK && size >= kOutputFloats * sizeof(float)) {
                const float *values = (const float *)view;
                outputCopy.assign(values, values + kOutputFloats);
                copied = true;
            }
            ef_buf_release(buffer);
            if (!copied) return;
            const NSTimeInterval resultNow = CACurrentMediaTime();
            const double e2eMs = (resultNow - capturedAt) * 1000.0;
            const double ageMs = e2eMs;
            RecordLatency(predictMs, e2eMs);
            bool stale = false;
            {
                LiveMetrics &m = Metrics();
                std::lock_guard<std::mutex> mlock(m.mutex);
                m.processedFrames += 1;
                m.lastResultSeq = sequence;
                m.lastCaptureTimestampMs = capturedAt * 1000.0;
                m.lastAgeMs = ageMs;
                m.faceDetected = faceDetected;
                m.presence = outputCopy[kLandmarks * 3];
                if (ageMs > kStaleThresholdMs) {
                    m.staleResults += 1;
                    stale = true;
                }
            }
            _lastInferMs = predictMs;
            _lastE2eMs = e2eMs;
            _lastResultSequence = sequence;
            if (stale) return;
        }
        if (outputCopy.empty()) return;

        // 5. Light temporal smoothing of the landmark coordinates.
        if (_previousPoints.size() == kLandmarks * 3) {
            for (size_t i = 0; i < kLandmarks * 3; ++i) {
                outputCopy[i] = _previousPoints[i] * 0.4f + outputCopy[i] * 0.6f;
            }
        }
        _previousPoints.assign(outputCopy.begin(), outputCopy.begin() + kLandmarks * 3);

        const float presence = outputCopy[kLandmarks * 3];
        const NSTimeInterval now = CACurrentMediaTime();
        if (_lastFrameTime > 0.0) {
            const double instant = 1.0 / std::max(now - _lastFrameTime, 1e-4);
            _smoothedFps = _smoothedFps <= 0.0 ? instant : _smoothedFps * 0.85 + instant * 0.15;
        }
        _lastFrameTime = now;
        _frameCounter += 1;
        {
            LiveMetrics &m = Metrics();
            std::lock_guard<std::mutex> mlock(m.mutex);
            if (_lastProcessedAt > 0.0) {
                const double instant = 1.0 / std::max(now - _lastProcessedAt, 1e-4);
                m.inferFps = m.inferFps <= 0.0 ? instant : m.inferFps * 0.85 + instant * 0.15;
            }
            _lastProcessedAt = now;
        }
        NSDictionary *stats = EdgeFlowLiveStatsSnapshot();

        const NSUInteger frame = _frameCounter;
        const double fps = _smoothedFps;
        dispatch_async(dispatch_get_main_queue(), ^{
            [self drawMesh:outputCopy presence:presence fps:fps faceDetected:faceDetected frame:frame
                     width:(size_t)imageWidth height:(size_t)imageHeight cropX:cropX cropY:cropY side:side
                     stats:stats inferMs:_lastInferMs e2eMs:_lastE2eMs sequence:_lastResultSequence];
        });
    }
}

- (void)drawMesh:(const std::vector<float> &)output
        presence:(float)presence
             fps:(double)fps
    faceDetected:(BOOL)faceDetected
           frame:(NSUInteger)frame
           width:(size_t)width
          height:(size_t)height
           cropX:(double)cropX
           cropY:(double)cropY
            side:(double)side
           stats:(NSDictionary *)stats
         inferMs:(double)inferMs
           e2eMs:(double)e2eMs
        sequence:(uint64_t)sequence {
    const CGSize bounds = self.bounds.size;
    if (bounds.width <= 1.0 || bounds.height <= 1.0) return;
    {
        const NSTimeInterval renderNow = CACurrentMediaTime();
        LiveMetrics &m = Metrics();
        std::lock_guard<std::mutex> mlock(m.mutex);
        m.renderFrames += 1;
        if (m.lastRenderTime > 0.0) {
            const double instant = 1.0 / std::max(renderNow - m.lastRenderTime, 1e-4);
            m.renderFps = m.renderFps <= 0.0 ? instant : m.renderFps * 0.85 + instant * 0.15;
        }
        m.lastRenderTime = renderNow;
    }
    const BOOL validFace = faceDetected && presence >= 0.5f;
    if (!validFace) {
        _lineLayer.path = nil;
        _dotLayer.path = nil;
        _effectLayer.path = nil;
        if (frame % 3 == 0) {
            _hudLabel.text = [NSString stringWithFormat:
                @"cam %.1f · inf %.1f fps · %.0fms p50 %.0f/p95 %.0f\n"
                @"no face — overlay cleared · drop %llu · s%llu",
                [stats[@"cameraFps"] doubleValue],
                [stats[@"inferFps"] doubleValue],
                inferMs,
                [stats[@"inferP50Ms"] doubleValue],
                [stats[@"inferP95Ms"] doubleValue],
                (unsigned long long)[stats[@"queueDrops"] unsignedLongLongValue],
                (unsigned long long)sequence];
        }
        return;
    }
    const CGFloat scale = MAX(bounds.width / (CGFloat)width, bounds.height / (CGFloat)height);
    const CGFloat offsetX = (bounds.width - (CGFloat)width * scale) / 2.0;
    const CGFloat offsetY = (bounds.height - (CGFloat)height * scale) / 2.0;

    auto mapPoint = [&](size_t index) -> CGPoint {
        const float lx = output[index * 3];
        const float ly = output[index * 3 + 1];
        const double imageX = cropX + ((double)lx / (double)kSide) * side;
        const double imageY = cropY + ((double)ly / (double)kSide) * side;
        const CGFloat x = offsetX + (CGFloat)imageX * scale;
        const CGFloat y = offsetY + (CGFloat)imageY * scale;
        // The CoreImage pipeline already mirrors the frame like the front preview.
        return CGPointMake(x, y);
    };

    CGMutablePathRef linePath = CGPathCreateMutable();
    for (size_t contour = 0; contour < sizeof(kContours) / sizeof(kContours[0]); ++contour) {
        const Contour &definition = kContours[contour];
        CGPoint first = CGPointZero;
        for (size_t i = 0; i < definition.count; ++i) {
            const CGPoint point = mapPoint((size_t)definition.indices[i]);
            if (i == 0) {
                first = point;
                CGPathMoveToPoint(linePath, NULL, point.x, point.y);
            } else {
                CGPathAddLineToPoint(linePath, NULL, point.x, point.y);
            }
        }
        if (definition.closed) {
            CGPathAddLineToPoint(linePath, NULL, first.x, first.y);
            CGPathCloseSubpath(linePath);
        }
    }
    CGMutablePathRef dotPath = CGPathCreateMutable();
    for (size_t index = 0; index < kLandmarks; index += 2) {
        const CGPoint point = mapPoint(index);
        CGPathAddEllipseInRect(dotPath, NULL, CGRectMake(point.x - 1.1, point.y - 1.1, 2.2, 2.2));
    }

    const NSString *style = [self overlayStyle];
    const BOOL meshVisible = _meshVisibleFlag.load();
    const BOOL drawLines = meshVisible && ([style isEqualToString:@"outline"] || [style isEqualToString:@"combined"]);
    const BOOL drawDots = meshVisible && ([style isEqualToString:@"points"] || [style isEqualToString:@"combined"]);
    _lineLayer.path = drawLines ? linePath : nil;
    _dotLayer.path = drawDots ? dotPath : nil;
    CGPathRelease(linePath);
    CGPathRelease(dotPath);

    const NSString *filter = [self filterStyle];
    CGMutablePathRef effectPath = CGPathCreateMutable();
    UIColor *effectStroke = [UIColor clearColor];
    UIColor *effectFill = [UIColor clearColor];
    if ([filter isEqualToString:@"glasses"]) {
        const CGPoint l1 = mapPoint(33), l2 = mapPoint(133), r1 = mapPoint(362), r2 = mapPoint(263);
        const CGPoint lc = CGPointMake((l1.x + l2.x) / 2, (l1.y + l2.y) / 2);
        const CGPoint rc = CGPointMake((r1.x + r2.x) / 2, (r1.y + r2.y) / 2);
        const CGFloat lrx = MAX(18, hypot(l2.x - l1.x, l2.y - l1.y) * 0.62);
        const CGFloat rrx = MAX(18, hypot(r2.x - r1.x, r2.y - r1.y) * 0.62);
        CGPathAddEllipseInRect(effectPath, NULL, CGRectMake(lc.x - lrx, lc.y - lrx * 0.58, lrx * 2, lrx * 1.16));
        CGPathAddEllipseInRect(effectPath, NULL, CGRectMake(rc.x - rrx, rc.y - rrx * 0.58, rrx * 2, rrx * 1.16));
        const CGPoint lb = mapPoint(133), rb = mapPoint(362);
        CGPathMoveToPoint(effectPath, NULL, lb.x, lb.y);
        CGPathAddLineToPoint(effectPath, NULL, rb.x, rb.y);
        effectStroke = [UIColor colorWithRed:0.55 green:0.85 blue:1.0 alpha:1.0];
        effectFill = [UIColor colorWithRed:0.35 green:0.68 blue:1.0 alpha:0.20];
    } else if ([filter isEqualToString:@"hat"]) {
        const CGPoint top = mapPoint(10), left = mapPoint(21), right = mapPoint(251);
        const CGFloat width = MAX(70.0, hypot(right.x - left.x, right.y - left.y) * 0.9);
        const CGPoint apex = CGPointMake(top.x, top.y - width * 0.72);
        CGPathMoveToPoint(effectPath, NULL, apex.x, apex.y);
        CGPathAddLineToPoint(effectPath, NULL, top.x - width * 0.5, top.y + 6);
        CGPathAddLineToPoint(effectPath, NULL, top.x + width * 0.5, top.y + 6);
        CGPathCloseSubpath(effectPath);
        effectStroke = [UIColor colorWithRed:1.0 green:0.86 blue:0.35 alpha:1.0];
        effectFill = [UIColor colorWithRed:0.78 green:0.2 blue:0.56 alpha:0.82];
    } else if ([filter isEqualToString:@"paint"]) {
        for (size_t i = 0; i < sizeof(kFaceOval) / sizeof(kFaceOval[0]); ++i) {
            const CGPoint p = mapPoint((size_t)kFaceOval[i]);
            if (i == 0) CGPathMoveToPoint(effectPath, NULL, p.x, p.y);
            else CGPathAddLineToPoint(effectPath, NULL, p.x, p.y);
        }
        CGPathCloseSubpath(effectPath);
        effectFill = [UIColor colorWithRed:1.0 green:0.3 blue:0.55 alpha:0.22];
    } else if ([filter isEqualToString:@"neon"]) {
        for (size_t i = 0; i < sizeof(kFaceOval) / sizeof(kFaceOval[0]); ++i) {
            const CGPoint p = mapPoint((size_t)kFaceOval[i]);
            if (i == 0) CGPathMoveToPoint(effectPath, NULL, p.x, p.y);
            else CGPathAddLineToPoint(effectPath, NULL, p.x, p.y);
        }
        CGPathCloseSubpath(effectPath);
        effectStroke = [UIColor colorWithRed:0.25 green:0.95 blue:0.95 alpha:1.0];
        _effectLayer.lineWidth = 4.0;
        _effectLayer.shadowColor = effectStroke.CGColor;
        _effectLayer.shadowOpacity = 0.8;
        _effectLayer.shadowRadius = 8;
        _effectLayer.shadowOffset = CGSizeZero;
    } else {
        _effectLayer.lineWidth = 2.5;
        _effectLayer.shadowOpacity = 0.0;
    }
    _effectLayer.path = effectPath;
    _effectLayer.strokeColor = effectStroke.CGColor;
    _effectLayer.fillColor = effectFill.CGColor;
    CGPathRelease(effectPath);

    const UIColor *color = presence >= 0.5f
        ? [UIColor colorWithRed:0.21 green:0.82 blue:0.50 alpha:1.0]
        : [UIColor colorWithRed:0.94 green:0.55 blue:0.24 alpha:1.0];
    _lineLayer.strokeColor = color.CGColor;
    _dotLayer.fillColor = color.CGColor;

    if (frame % 3 == 0) {
        _hudLabel.text = [NSString stringWithFormat:
            @"cam %.1f · inf %.1f fps · %.0fms p50 %.0f/p95 %.0f\n"
            @"e2e %.0f/%.0fms · drop %llu · stale %llu · mesh %.2f · s%llu",
            [stats[@"cameraFps"] doubleValue],
            [stats[@"inferFps"] doubleValue],
            inferMs,
            [stats[@"inferP50Ms"] doubleValue],
            [stats[@"inferP95Ms"] doubleValue],
            [stats[@"e2eP50Ms"] doubleValue],
            [stats[@"e2eP95Ms"] doubleValue],
            (unsigned long long)[stats[@"queueDrops"] unsignedLongLongValue],
            (unsigned long long)[stats[@"staleResults"] unsignedLongLongValue],
            presence,
            (unsigned long long)sequence];
    }
}

@end

@interface EdgeFlowCameraViewManager : RCTViewManager
@end

@implementation EdgeFlowCameraViewManager

RCT_EXPORT_MODULE(EdgeFlowCameraView)

- (UIView *)view {
    return [[EdgeFlowCameraView alloc] init];
}

+ (BOOL)requiresMainQueueSetup {
    return YES;
}

RCT_CUSTOM_VIEW_PROPERTY(paused, BOOL, EdgeFlowCameraView) {
    view.paused = json ? [json boolValue] : NO;
}

RCT_CUSTOM_VIEW_PROPERTY(meshVisible, BOOL, EdgeFlowCameraView) {
    view.meshVisible = json ? [json boolValue] : YES;
}

RCT_CUSTOM_VIEW_PROPERTY(overlayStyle, NSString, EdgeFlowCameraView) {
    view.overlayStyle = [json isKindOfClass:[NSString class]] ? json : @"combined";
}

RCT_CUSTOM_VIEW_PROPERTY(filterStyle, NSString, EdgeFlowCameraView) {
    view.filterStyle = [json isKindOfClass:[NSString class]] ? json : @"none";
}

@end
