package dev.edgeflow.android

import java.util.concurrent.atomic.AtomicBoolean

/**
 * Internal JNI declarations (W7-A02, ADR-0011).
 *
 * One native method bridges one approved `ef_*` function; no ExecuTorch or
 * EdgeFlow internal type crosses this boundary. Native methods are only reached
 * through [JniEdgeFlowBridge] and the public facade in EdgeFlow.kt.
 */
internal object NativeBinding {
    private val loaded = AtomicBoolean(false)

    @Volatile
    private var loadFailure: String? = null

    /** Loads the packaged native libraries once; returns an actionable error or null. */
    fun ensureLoaded(): String? {
        if (loaded.get()) return null
        synchronized(this) {
            if (loaded.get()) return null
            loadFailure?.let { return it }
            return try {
                System.loadLibrary("edgeflow")
                System.loadLibrary("edgeflow_jni")
                loaded.set(true)
                null
            } catch (error: UnsatisfiedLinkError) {
                val message = "EdgeFlow native library could not be loaded for this ABI " +
                    "(expected libedgeflow.so, libedgeflow_jni.so and libc++_shared.so for " +
                    "arm64-v8a or x86_64): " + (error.message ?: "UnsatisfiedLinkError")
                loadFailure = message
                message
            }
        }
    }

    external fun nativeAbiVersion(): Int

    external fun nativeVersion(): String

    external fun nativeStatusString(status: Int): String

    external fun nativeLastErrorMessage(): String

    external fun nativeEngineCreate(maxSessions: Int, storageRoot: String, outStatus: IntArray): Long

    external fun nativeEngineDestroy(engine: Long)

    external fun nativePredictorCreate(engine: Long, modelName: String, outStatus: IntArray): Long

    external fun nativePredictorWarm(predictor: Long): Int

    external fun nativePredictorSpec(predictor: Long, isInput: Boolean): LongArray

    external fun nativePredictorPredict(predictor: Long, input: FloatArray, output: FloatArray): Int

    external fun nativePredictorDestroy(predictor: Long)

    external fun nativeSubmit(predictor: Long, input: FloatArray, outStatus: IntArray): Long

    external fun nativeRunPoll(run: Long, outState: IntArray): Int

    external fun nativeRunWait(run: Long, timeoutMs: Int): Int

    external fun nativeRunCancel(run: Long): Int

    external fun nativeRunResult(run: Long, output: FloatArray): Int

    external fun nativeRunRelease(run: Long)
}

/**
 * Internal bridge between the facade and the native transport. JVM unit tests
 * substitute a fake implementation to exercise wrapper lifecycle, error mapping
 * and executor dispatch without loading native code.
 */
internal interface EdgeFlowBridge {
    fun loadError(): String?
    fun abiVersion(): Int
    fun version(): String
    fun statusString(status: Int): String
    fun lastErrorMessage(): String
    fun createEngine(maxSessions: Int, storageRoot: String, outStatus: IntArray): Long
    fun destroyEngine(handle: Long)
    fun createPredictor(engine: Long, modelName: String, outStatus: IntArray): Long
    fun warmPredictor(predictor: Long): Int
    fun predictorSpec(predictor: Long, isInput: Boolean): LongArray
    fun predict(predictor: Long, input: FloatArray, output: FloatArray): Int
    fun destroyPredictor(handle: Long)
    fun submit(predictor: Long, input: FloatArray, outStatus: IntArray): Long
    fun pollRun(run: Long, outState: IntArray): Int
    fun waitRun(run: Long, timeoutMs: Int): Int
    fun cancelRun(run: Long): Int
    fun runResult(run: Long, output: FloatArray): Int
    fun releaseRun(run: Long)
}

/** Real bridge: JNI transport only, no policy (ADR-0011 D2). */
internal class JniEdgeFlowBridge : EdgeFlowBridge {
    override fun loadError(): String? = NativeBinding.ensureLoaded()
    override fun abiVersion(): Int = NativeBinding.nativeAbiVersion()
    override fun version(): String = NativeBinding.nativeVersion()
    override fun statusString(status: Int): String = NativeBinding.nativeStatusString(status)
    override fun lastErrorMessage(): String = NativeBinding.nativeLastErrorMessage()

    override fun createEngine(maxSessions: Int, storageRoot: String, outStatus: IntArray): Long =
        NativeBinding.nativeEngineCreate(maxSessions, storageRoot, outStatus)

    override fun destroyEngine(handle: Long) = NativeBinding.nativeEngineDestroy(handle)

    override fun createPredictor(engine: Long, modelName: String, outStatus: IntArray): Long =
        NativeBinding.nativePredictorCreate(engine, modelName, outStatus)

    override fun warmPredictor(predictor: Long): Int = NativeBinding.nativePredictorWarm(predictor)

    override fun predictorSpec(predictor: Long, isInput: Boolean): LongArray =
        NativeBinding.nativePredictorSpec(predictor, isInput)

    override fun predict(predictor: Long, input: FloatArray, output: FloatArray): Int =
        NativeBinding.nativePredictorPredict(predictor, input, output)

    override fun destroyPredictor(handle: Long) = NativeBinding.nativePredictorDestroy(handle)

    override fun submit(predictor: Long, input: FloatArray, outStatus: IntArray): Long =
        NativeBinding.nativeSubmit(predictor, input, outStatus)

    override fun pollRun(run: Long, outState: IntArray): Int =
        NativeBinding.nativeRunPoll(run, outState)

    override fun waitRun(run: Long, timeoutMs: Int): Int =
        NativeBinding.nativeRunWait(run, timeoutMs)

    override fun cancelRun(run: Long): Int = NativeBinding.nativeRunCancel(run)

    override fun runResult(run: Long, output: FloatArray): Int =
        NativeBinding.nativeRunResult(run, output)

    override fun releaseRun(run: Long) = NativeBinding.nativeRunRelease(run)
}
