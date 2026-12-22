// EdgeFlow iOS React Native module (legacy bridge, interop-compatible with the
// New Architecture). Thin transport over the approved public C ABI: every method
// maps to one ef_* call, handles stay opaque numeric tokens from JS, blocking
// work runs on the module's method queue (never the JS thread), and tensor bytes
// cross the bridge as base64 because the legacy bridge has no typed-array type.
#import <Foundation/Foundation.h>
#import <React/RCTBridgeModule.h>
#import <UIKit/UIKit.h>
#import <Vision/Vision.h>
#import "EdgeFlowLiveStats.h"

#include <edgeflow/edgeflow.h>
#include "adapter/executorch/register_builtin.h"

#include <cstring>
#include <string>
#include <vector>

namespace {

NSString *StatusText(ef_status_t status) {
  const char *text = ef_status_string(status);
  return text != nullptr ? [NSString stringWithUTF8String:text] : @"unknown";
}

NSString *LastMessage() {
  const char *message = ef_last_error_message();
  return (message != nullptr && message[0] != '\0') ? [NSString stringWithUTF8String:message] : @"";
}

void RejectStatus(RCTPromiseRejectBlock reject, ef_status_t status) {
  NSString *code = [NSString stringWithFormat:@"%d", (int)status];
  NSString *last = LastMessage();
  NSString *text = last.length > 0
      ? [NSString stringWithFormat:@"%@: %@", StatusText(status), last]
      : [NSString stringWithFormat:@"%@", StatusText(status)];
  reject(code, text, nil);
}

template <typename T>
T *HandleFrom(double value) {
  return reinterpret_cast<T *>(static_cast<intptr_t>(static_cast<int64_t>(value)));
}

double HandleTo(const void *pointer) {
  return static_cast<double>(static_cast<int64_t>(reinterpret_cast<intptr_t>(pointer)));
}

void EnsureResolver() {
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    edgeflow::adapter::executorch::register_builtin_resolver();
  });
}

NSString *DocumentsDirectory() {
  NSArray<NSString *> *paths = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES);
  return paths.firstObject ?: NSTemporaryDirectory();
}

ef_tensor_desc_t MakeDescriptor() {
  ef_tensor_desc_t desc;
  std::memset(&desc, 0, sizeof desc);
  desc.struct_size = sizeof desc;
  desc.struct_version = EF_TENSOR_DESC_VERSION;
  return desc;
}

BOOL BuildInputDescriptor(ef_predictor_t *predictor,
                          NSString *inputBase64,
                          ef_tensor_desc_t *desc,
                          NSData **keepAlive) {
  if (![inputBase64 isKindOfClass:[NSString class]]) return NO;
  NSData *data = [[NSData alloc] initWithBase64EncodedString:inputBase64 options:0];
  if (data == nil) return NO;
  *desc = MakeDescriptor();
  if (ef_predictor_input_spec(predictor, desc) != EF_OK) return NO;
  desc->data = (void *)data.bytes;
  desc->data_size = data.length;
  *keepAlive = data;
  return YES;
}

NSString *BufferToBase64(ef_buf_t *buffer, ef_status_t *outStatus) {
  const void *view = nullptr;
  size_t size = 0;
  ef_status_t status = ef_buf_data(buffer, &view, &size);
  if (status != EF_OK) {
    *outStatus = status;
    return nil;
  }
  NSData *data = [NSData dataWithBytes:view length:size];
  *outStatus = EF_OK;
  return [data base64EncodedStringWithOptions:0];
}

}  // namespace

@interface EdgeFlowModule : NSObject <RCTBridgeModule>
@end

@implementation EdgeFlowModule {
  NSMutableDictionary<NSNumber *, NSString *> *_engineRoots;
}

RCT_EXPORT_MODULE(EdgeFlow)

- (instancetype)init {
  if ((self = [super init])) {
    _engineRoots = [NSMutableDictionary dictionary];
  }
  return self;
}

+ (BOOL)requiresMainQueueSetup {
  return NO;
}

- (NSDictionary *)constantsToExport {
  return @{
    @"abiVersion" : @(ef_abi_version()),
    @"version" : [NSString stringWithUTF8String:ef_version()],
  };
}

RCT_EXPORT_METHOD(createEngine:(double)maxSessions
                  storageRoot:(NSString *)storageRoot
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  @try {
    EnsureResolver();
    NSString *root = storageRoot;
    if (![root isAbsolutePath]) {
      root = [DocumentsDirectory() stringByAppendingPathComponent:root];
    }
    if (![[NSFileManager defaultManager] createDirectoryAtPath:root
                                   withIntermediateDirectories:YES
                                                    attributes:nil
                                                         error:nil]) {
      reject(@"11", @"failed to create storage root", nil);
      return;
    }
    // Stage the bundled model into the storage root on first use.
    NSString *bundled = [[NSBundle mainBundle] pathForResource:@"facemesh" ofType:@"pte"];
    if (bundled != nil) {
      NSString *destination = [root stringByAppendingPathComponent:@"facemesh.pte"];
      if (![[NSFileManager defaultManager] fileExistsAtPath:destination]) {
        [[NSFileManager defaultManager] copyItemAtPath:bundled toPath:destination error:nil];
      }
    }

    const std::string rootUtf8 = root.UTF8String;
    ef_engine_config_t config;
    std::memset(&config, 0, sizeof config);
    config.struct_size = sizeof config;
    config.struct_version = EF_ENGINE_CONFIG_VERSION;
    config.max_sessions = maxSessions > 0 ? (uint32_t)maxSessions : 0;
    config.storage_root = rootUtf8.c_str();

    ef_engine_t *engine = nullptr;
    const ef_status_t status = ef_engine_create(&config, &engine);
    if (status != EF_OK) {
      RejectStatus(reject, status);
      return;
    }
    const double handle = HandleTo(engine);
    _engineRoots[@(handle)] = root;
    resolve(@(handle));
  } @catch (NSException *exception) {
    reject(@"11", exception.reason ?: @"exception", nil);
  }
}

RCT_EXPORT_METHOD(destroyEngine:(double)engineHandle
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  [_engineRoots removeObjectForKey:@(engineHandle)];
  ef_engine_destroy(HandleFrom<ef_engine_t>(engineHandle));
  resolve(nil);
}

RCT_EXPORT_METHOD(createPredictor:(double)engineHandle
                  modelName:(NSString *)modelName
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  @try {
    EnsureResolver();
    NSString *path = modelName;
    if (![path isAbsolutePath]) {
      NSString *root = _engineRoots[@(engineHandle)];
      if (root != nil) {
        path = [root stringByAppendingPathComponent:modelName];
      }
    }
    ef_predictor_t *predictor = nullptr;
    const ef_status_t status = ef_predictor_create(
        HandleFrom<ef_engine_t>(engineHandle), path.UTF8String, &predictor);
    if (status != EF_OK) {
      RejectStatus(reject, status);
      return;
    }
    resolve(@(HandleTo(predictor)));
  } @catch (NSException *exception) {
    reject(@"11", exception.reason ?: @"exception", nil);
  }
}

RCT_EXPORT_METHOD(destroyPredictor:(double)predictorHandle
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_predictor_destroy(HandleFrom<ef_predictor_t>(predictorHandle));
  resolve(nil);
}

RCT_EXPORT_METHOD(warmPredictor:(double)predictorHandle
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  const ef_status_t status = ef_predictor_warm(HandleFrom<ef_predictor_t>(predictorHandle));
  if (status != EF_OK) {
    RejectStatus(reject, status);
    return;
  }
  resolve(nil);
}

RCT_EXPORT_METHOD(predictorSpec:(double)predictorHandle
                  isInput:(BOOL)isInput
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_tensor_desc_t desc = MakeDescriptor();
  ef_predictor_t *predictor = HandleFrom<ef_predictor_t>(predictorHandle);
  const ef_status_t status =
      isInput ? ef_predictor_input_spec(predictor, &desc) : ef_predictor_output_spec(predictor, &desc);
  if (status != EF_OK) {
    RejectStatus(reject, status);
    return;
  }
  NSMutableArray<NSNumber *> *shape = [NSMutableArray array];
  const uint32_t rank = desc.rank <= EF_MAX_TENSOR_RANK ? desc.rank : 0;
  for (uint32_t index = 0; index < rank; ++index) {
    [shape addObject:@(desc.shape[index])];
  }
  resolve(@{
    @"dtype" : @(desc.dtype),
    @"rank" : @(desc.rank),
    @"shape" : shape,
    @"dataSize" : @(desc.data_size),
  });
}

RCT_EXPORT_METHOD(predict:(double)predictorHandle
                  input:(NSString *)inputBase64
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_predictor_t *predictor = HandleFrom<ef_predictor_t>(predictorHandle);
  ef_tensor_desc_t desc;
  NSData *keepAlive = nil;
  if (!BuildInputDescriptor(predictor, inputBase64, &desc, &keepAlive)) {
    RejectStatus(reject, EF_INVALID_ARGUMENT);
    return;
  }
  ef_buf_t *buffer = nullptr;
  const ef_status_t status = ef_predictor_predict(predictor, &desc, &buffer);
  if (status != EF_OK) {
    RejectStatus(reject, status);
    return;
  }
  ef_status_t viewStatus = EF_OK;
  NSString *encoded = BufferToBase64(buffer, &viewStatus);
  ef_buf_release(buffer);
  if (viewStatus != EF_OK || encoded == nil) {
    RejectStatus(reject, viewStatus);
    return;
  }
  resolve(encoded);
}

RCT_EXPORT_METHOD(preprocessImage:(NSString *)imageBase64
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  @try {
    NSData *data = [[NSData alloc] initWithBase64EncodedString:imageBase64 options:0];
    UIImage *image = data != nil ? [UIImage imageWithData:data] : nil;
    CGImageRef cgImage = image != nil ? image.CGImage : NULL;
    if (image == nil || cgImage == NULL) {
      reject(@"1", @"invalid image data", nil);
      return;
    }

    const UIImageOrientation orientation = image.imageOrientation;
    const BOOL swapped = (orientation == UIImageOrientationLeft || orientation == UIImageOrientationRight ||
                          orientation == UIImageOrientationLeftMirrored ||
                          orientation == UIImageOrientationRightMirrored);
    const CGFloat imageWidth = (CGFloat)(swapped ? CGImageGetHeight(cgImage) : CGImageGetWidth(cgImage));
    const CGFloat imageHeight = (CGFloat)(swapped ? CGImageGetWidth(cgImage) : CGImageGetHeight(cgImage));

    CGImagePropertyOrientation cgOrientation = kCGImagePropertyOrientationUp;
    switch (orientation) {
      case UIImageOrientationDown: cgOrientation = kCGImagePropertyOrientationDown; break;
      case UIImageOrientationLeft: cgOrientation = kCGImagePropertyOrientationLeft; break;
      case UIImageOrientationRight: cgOrientation = kCGImagePropertyOrientationRight; break;
      case UIImageOrientationUpMirrored: cgOrientation = kCGImagePropertyOrientationUpMirrored; break;
      case UIImageOrientationDownMirrored: cgOrientation = kCGImagePropertyOrientationDownMirrored; break;
      case UIImageOrientationLeftMirrored: cgOrientation = kCGImagePropertyOrientationLeftMirrored; break;
      case UIImageOrientationRightMirrored: cgOrientation = kCGImagePropertyOrientationRightMirrored; break;
      default: break;
    }

    // Face detection with Apple Vision gives a real face crop to the mesh.
    BOOL faceDetected = NO;
    CGRect face = CGRectZero;
    @try {
      VNImageRequestHandler *handler =
          [[VNImageRequestHandler alloc] initWithCGImage:cgImage orientation:cgOrientation options:@{}];
      VNDetectFaceRectanglesRequest *request = [[VNDetectFaceRectanglesRequest alloc] init];
      NSError *visionError = nil;
      [handler performRequests:@[request] error:&visionError];
      double bestArea = 0.0;
      for (VNFaceObservation *observation in request.results) {
        const CGRect box = observation.boundingBox;  // normalized, origin bottom-left
        const double area = box.size.width * box.size.height;
        if (area > bestArea) {
          bestArea = area;
          face = CGRectMake(box.origin.x * imageWidth,
                            (1.0 - box.origin.y - box.size.height) * imageHeight,
                            box.size.width * imageWidth,
                            box.size.height * imageHeight);
          faceDetected = YES;
        }
      }
    } @catch (NSException *exception) {
      (void)exception;
    }

    const CGFloat minSide = MIN(imageWidth, imageHeight);
    CGFloat sidePx;
    CGFloat cropX;
    CGFloat cropY;
    if (faceDetected) {
      // Square crop around the detected face with ~25 % margin per side (1.5x box).
      sidePx = MIN(minSide, MAX(face.size.width, face.size.height) * 1.5);
      const CGFloat centerX = face.origin.x + face.size.width / 2.0;
      const CGFloat centerY = face.origin.y + face.size.height / 2.0;
      cropX = MIN(MAX(centerX - sidePx / 2.0, 0.0), imageWidth - sidePx);
      cropY = MIN(MAX(centerY - sidePx / 2.0, 0.0), imageHeight - sidePx);
    } else {
      sidePx = minSide;
      cropX = (imageWidth - sidePx) / 2.0;
      cropY = (imageHeight - sidePx) / 2.0;
    }

    // 1. Normalize orientation into an upright image of known pixel size.
    UIGraphicsImageRendererFormat *fullFormat = [UIGraphicsImageRendererFormat defaultFormat];
    fullFormat.scale = 1.0;
    fullFormat.opaque = YES;
    UIGraphicsImageRenderer *fullRenderer =
        [[UIGraphicsImageRenderer alloc] initWithSize:CGSizeMake(imageWidth, imageHeight) format:fullFormat];
    UIImage *upright = [fullRenderer imageWithActions:^(UIGraphicsImageRendererContext *context) {
      (void)context;
      [image drawInRect:CGRectMake(0, 0, imageWidth, imageHeight)];
    }];

    // 2. Crop the selected square and resize to the model's 192x192 input.
    const NSUInteger side = 192;
    UIGraphicsImageRendererFormat *cropFormat = [UIGraphicsImageRendererFormat defaultFormat];
    cropFormat.scale = 1.0;
    cropFormat.opaque = YES;
    UIGraphicsImageRenderer *cropRenderer =
        [[UIGraphicsImageRenderer alloc] initWithSize:CGSizeMake(side, side) format:cropFormat];
    const CGFloat cropScale = (CGFloat)side / sidePx;
    UIImage *crop = [cropRenderer imageWithActions:^(UIGraphicsImageRendererContext *context) {
      (void)context;
      [upright drawInRect:CGRectMake(-cropX * cropScale, -cropY * cropScale,
                                     imageWidth * cropScale, imageHeight * cropScale)];
    }];

    CGImageRef croppedImage = crop.CGImage;
    if (croppedImage == NULL) {
      reject(@"11", @"image resize failed", nil);
      return;
    }
    std::vector<uint8_t> rgba(side * side * 4, 0);
    CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceRGB();
    CGContextRef bitmap = CGBitmapContextCreate(rgba.data(), side, side, 8, side * 4, colorSpace,
                                                kCGImageAlphaNoneSkipLast | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(colorSpace);
    if (bitmap == NULL) {
      reject(@"11", @"bitmap context creation failed", nil);
      return;
    }
    CGContextTranslateCTM(bitmap, 0, side);
    CGContextScaleCTM(bitmap, 1, -1);
    CGContextDrawImage(bitmap, CGRectMake(0, 0, side, side), croppedImage);
    CGContextRelease(bitmap);

    // Channels-first [1, 3, 192, 192] RGB float32 in [0, 1] — the model contract.
    const size_t plane = (size_t)side * side;
    std::vector<float> tensor(plane * 3);
    for (size_t index = 0; index < plane; ++index) {
      tensor[index] = rgba[index * 4] / 255.0f;
      tensor[plane + index] = rgba[index * 4 + 1] / 255.0f;
      tensor[plane * 2 + index] = rgba[index * 4 + 2] / 255.0f;
    }
    NSData *output = [NSData dataWithBytes:tensor.data() length:tensor.size() * sizeof(float)];
    resolve(@{
      @"input" : [output base64EncodedStringWithOptions:0],
      @"faceDetected" : @(faceDetected),
      @"cropX" : @(cropX),
      @"cropY" : @(cropY),
      @"side" : @(sidePx),
      @"imageWidth" : @(imageWidth),
      @"imageHeight" : @(imageHeight),
    });
  } @catch (NSException *exception) {
    reject(@"11", exception.reason ?: @"exception", nil);
  }
}

RCT_EXPORT_METHOD(submit:(double)predictorHandle
                  input:(NSString *)inputBase64
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_predictor_t *predictor = HandleFrom<ef_predictor_t>(predictorHandle);
  ef_tensor_desc_t desc;
  NSData *keepAlive = nil;
  if (!BuildInputDescriptor(predictor, inputBase64, &desc, &keepAlive)) {
    RejectStatus(reject, EF_INVALID_ARGUMENT);
    return;
  }
  ef_run_t *run = nullptr;
  const ef_status_t status = ef_predictor_submit(predictor, &desc, &run);
  if (status != EF_OK) {
    RejectStatus(reject, status);
    return;
  }
  resolve(@(HandleTo(run)));
}

RCT_EXPORT_METHOD(pollRun:(double)runHandle
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_run_state_t state = EF_RUN_QUEUED;
  const ef_status_t status = ef_run_poll(HandleFrom<ef_run_t>(runHandle), &state);
  if (status != EF_OK) {
    RejectStatus(reject, status);
    return;
  }
  resolve(@((int)state));
}

RCT_EXPORT_METHOD(waitRun:(double)runHandle
                  timeoutMs:(double)timeoutMs
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  const uint32_t timeout = timeoutMs > 0 ? (uint32_t)timeoutMs : 0;
  const ef_status_t status = ef_run_wait(HandleFrom<ef_run_t>(runHandle), timeout);
  if (status != EF_OK) {
    RejectStatus(reject, status);
    return;
  }
  resolve(nil);
}

RCT_EXPORT_METHOD(cancelRun:(double)runHandle
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  const ef_status_t status = ef_run_cancel(HandleFrom<ef_run_t>(runHandle));
  if (status != EF_OK) {
    RejectStatus(reject, status);
    return;
  }
  resolve(nil);
}

RCT_EXPORT_METHOD(runResult:(double)runHandle
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_buf_t *buffer = nullptr;
  const ef_status_t status = ef_run_result(HandleFrom<ef_run_t>(runHandle), &buffer);
  if (status != EF_OK) {
    RejectStatus(reject, status);
    return;
  }
  ef_status_t viewStatus = EF_OK;
  NSString *encoded = BufferToBase64(buffer, &viewStatus);
  ef_buf_release(buffer);
  if (viewStatus != EF_OK || encoded == nil) {
    RejectStatus(reject, viewStatus);
    return;
  }
  resolve(encoded);
}

RCT_EXPORT_METHOD(releaseRun:(double)runHandle
                  resolver:(RCTPromiseResolveBlock)resolve
                  rejecter:(RCTPromiseRejectBlock)reject) {
  ef_run_release(HandleFrom<ef_run_t>(runHandle));
  resolve(nil);
}

RCT_EXPORT_METHOD(getLiveStats:(RCTPromiseResolveBlock)resolve
                  reject:(RCTPromiseRejectBlock)reject) {
    resolve(EdgeFlowLiveStatsSnapshot());
}

@end
