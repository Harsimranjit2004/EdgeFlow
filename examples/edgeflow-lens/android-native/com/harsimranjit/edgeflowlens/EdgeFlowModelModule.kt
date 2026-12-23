package com.harsimranjit.edgeflowlens

import com.facebook.react.bridge.Promise
import com.facebook.react.bridge.ReactApplicationContext
import com.facebook.react.bridge.ReactContextBaseJavaModule
import com.facebook.react.bridge.ReactMethod

class EdgeFlowModelModule(private val ctx: ReactApplicationContext) : ReactContextBaseJavaModule(ctx) {
  override fun getName(): String = "EdgeFlowModel"

  @ReactMethod fun runtimeProbeCapabilities(promise: Promise) = dispatchPromise("runtimeProbeCapabilities", argsOf(), promise)

  @ReactMethod fun trustStoreCreate(storageRoot: String, keysJson: String, minSignatures: Double, maxClockSkewSeconds: Double, promise: Promise) =
    dispatchPromise("trustStoreCreate", argsOf(storageRoot, keysJson, minSignatures, maxClockSkewSeconds), promise)

  @ReactMethod fun trustStoreDestroy(handle: Double, promise: Promise) = dispatchPromise("trustStoreDestroy", argsOf(handle), promise)

  @ReactMethod fun trustVerifyManifest(store: Double, signedManifestJson: String, nowUnix: Double, promise: Promise) =
    dispatchPromise("trustVerifyManifest", argsOf(store, signedManifestJson, nowUnix), promise)

  @ReactMethod fun integrityVerifyFile(path: String, expectedSize: Double, expectedSha256: String, promise: Promise) =
    dispatchPromise("integrityVerifyFile", argsOf(path, expectedSize, expectedSha256), promise)

  @ReactMethod fun modelRegistryCreate(storageRoot: String, quotaBytes: Double, promise: Promise) =
    dispatchPromise("modelRegistryCreate", argsOf(storageRoot, quotaBytes), promise)

  @ReactMethod fun modelRegistryDestroy(handle: Double, promise: Promise) = dispatchPromise("modelRegistryDestroy", argsOf(handle), promise)

  @ReactMethod fun modelRegistryReconcile(handle: Double, promise: Promise) = dispatchPromise("modelRegistryReconcile", argsOf(handle), promise)

  @ReactMethod fun modelCacheStats(handle: Double, promise: Promise) = dispatchPromise("modelCacheStats", argsOf(handle), promise)

  @ReactMethod fun modelImportSigned(registry: Double, trustStore: Double, signedManifestJson: String, snapshotJson: String?, sourcePath: String, archiveTar: Boolean, nowUnix: Double, promise: Promise) =
    dispatchPromise("modelImportSigned", argsOf(registry, trustStore, signedManifestJson, snapshotJson, sourcePath, archiveTar, nowUnix), promise)

  @ReactMethod fun modelActivate(registry: Double, modelId: String, version: Double, variant: String, expectedGeneration: Double, promise: Promise) =
    dispatchPromise("modelActivate", argsOf(registry, modelId, version, variant, expectedGeneration), promise)

  @ReactMethod fun modelAcquireLease(registry: Double, modelId: String, version: Double, variant: String, promise: Promise) =
    dispatchPromise("modelAcquireLease", argsOf(registry, modelId, version, variant), promise)

  @ReactMethod fun modelLeaseRelease(lease: Double, promise: Promise) = dispatchPromise("modelLeaseRelease", argsOf(lease), promise)

  @ReactMethod fun modelCheckCompatible(registry: Double, modelId: String, version: Double, variant: String, snapshotJson: String, promise: Promise) =
    dispatchPromise("modelCheckCompatible", argsOf(registry, modelId, version, variant, snapshotJson), promise)

  @ReactMethod fun runtimeResolveModel(registry: Double, modelId: String, version: Double, variant: String, expectedManifestDigest: String?, capsJson: String?, verdictJson: String?, promise: Promise) =
    dispatchPromise("runtimeResolveModel", argsOf(registry, modelId, version, variant, expectedManifestDigest, capsJson, verdictJson), promise)

  @ReactMethod fun runtimePredictorCreate(engineHandle: Double, registry: Double, resolutionJson: String, promise: Promise) =
    dispatchPromise("runtimePredictorCreate", argsOf(engineHandle, registry, resolutionJson), promise)
}
