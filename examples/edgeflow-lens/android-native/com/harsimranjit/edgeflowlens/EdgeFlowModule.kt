package com.harsimranjit.edgeflowlens

import com.facebook.react.bridge.Promise
import com.facebook.react.bridge.ReactApplicationContext
import com.facebook.react.bridge.ReactContextBaseJavaModule
import com.facebook.react.bridge.ReactMethod
import java.io.File

class EdgeFlowModule(private val ctx: ReactApplicationContext) : ReactContextBaseJavaModule(ctx) {
  override fun getName(): String = "EdgeFlow"

  override fun getConstants(): MutableMap<String, Any> = mutableMapOf(
    "abiVersion" to 1,
    "version" to "2.5.0-android",
  )

  @ReactMethod
  fun createEngine(maxSessions: Double, storageRoot: String, promise: Promise) {
    try {
      val dir = if (storageRoot.startsWith("/")) File(storageRoot) else File(ctx.filesDir, storageRoot)
      dir.mkdirs()
      val model = File(dir, "facemesh.pte")
      if (!model.exists()) {
        ctx.assets.open("facemesh.pte").use { input -> model.outputStream().use { output -> input.copyTo(output) } }
      }
      dispatchPromise("createEngine", argsOf(maxSessions, dir.absolutePath), promise)
    } catch (e: Exception) {
      promise.reject("11", e.message, e)
    }
  }

  @ReactMethod fun destroyEngine(handle: Double, promise: Promise) = dispatchPromise("destroyEngine", argsOf(handle), promise)

  @ReactMethod fun createPredictor(engineHandle: Double, modelName: String, promise: Promise) =
    dispatchPromise("createPredictor", argsOf(engineHandle, modelName), promise)

  @ReactMethod fun warmPredictor(handle: Double, promise: Promise) = dispatchPromise("warmPredictor", argsOf(handle), promise)

  @ReactMethod fun destroyPredictor(handle: Double, promise: Promise) = dispatchPromise("destroyPredictor", argsOf(handle), promise)

  @ReactMethod fun predict(handle: Double, input: String, promise: Promise) = dispatchPromise("predict", argsOf(handle, input), promise)

  @ReactMethod
  fun predictorSpec(handle: Double, isInput: Boolean, promise: Promise) {
    try {
      promise.resolve(specToMap(handle, isInput))
    } catch (f: NativeFailure) {
      promise.reject(f.code, f.message)
    } catch (e: Exception) {
      promise.reject("1", e.message, e)
    }
  }
}
