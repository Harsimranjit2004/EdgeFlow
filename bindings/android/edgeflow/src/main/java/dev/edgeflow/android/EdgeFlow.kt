package dev.edgeflow.android

import java.util.concurrent.Executor
import java.util.concurrent.atomic.AtomicBoolean

/**
 * Android facade over the public EdgeFlow C ABI (W7-A02, ADR-0011).
 *
 * Thin transport: opaque handles are owned by closeable wrappers, inputs are
 * copied for the call, outputs are copied into Kotlin arrays before the native
 * buffer is released, and blocking operations are expected to run on a worker
 * executor supplied by the caller. Facade methods never block the main thread
 * themselves and never create hidden schedulers or policies.
 */
object EdgeFlowStatus {
    const val OK = 0
    const val INVALID_ARGUMENT = 1
    const val INVALID_HANDLE = 2
    const val OUT_OF_MEMORY = 3
    const val NOT_FOUND = 4
    const val NOT_SUPPORTED = 5
    const val INVALID_STATE = 6
    const val RESOURCE_EXHAUSTED = 7
    const val CANCELLED = 8
    const val TIMEOUT = 9
    const val RUNTIME_ERROR = 10
    const val INTERNAL_ERROR = 11
    const val CONFLICT = 12
    const val PINNED = 13
    const val INTEGRITY = 14
    const val STALE = 15
    const val QUOTA = 16
    const val UNTRUSTED = 17
    const val ARCHIVE_REJECTED = 18
    const val BUSY = 19
}

/** M14-A01 canonical SDK surface v2 (separate from C ABI v1 and native runtime version). */
const val EDGEFLOW_SDK_VERSION = "2.0.0"
const val EDGEFLOW_SURFACE_VERSION = "edgeflow.sdk.surface.v2"
const val EDGEFLOW_ABI_VERSION_NUMBER = 1

data class SdkInfo(
    val sdkVersion: String,
    val abiVersion: Int,
    val surfaceVersion: String,
)

data class SdkCapability(
    val domain: String,
    val milestone: String,
    val status: String,
    val cAbi: String,
    val binding: String,
    val note: String,
)

object EdgeFlowSdk {
    val sdkVersion: String = EDGEFLOW_SDK_VERSION
    val surfaceVersion: String = EDGEFLOW_SURFACE_VERSION
    val sdkInfo: SdkInfo = SdkInfo(EDGEFLOW_SDK_VERSION, EDGEFLOW_ABI_VERSION_NUMBER, EDGEFLOW_SURFACE_VERSION)

    /** M0 is exposed in facade v2; M1-M10 C ABI is shipped but language exposure is gated. */
    fun statusName(code: Int): String = when (code) {
        EdgeFlowStatus.OK -> "ok"
        EdgeFlowStatus.INVALID_ARGUMENT -> "invalid_argument"
        EdgeFlowStatus.INVALID_HANDLE -> "invalid_handle"
        EdgeFlowStatus.OUT_OF_MEMORY -> "out_of_memory"
        EdgeFlowStatus.NOT_FOUND -> "not_found"
        EdgeFlowStatus.NOT_SUPPORTED -> "not_supported"
        EdgeFlowStatus.INVALID_STATE -> "invalid_state"
        EdgeFlowStatus.RESOURCE_EXHAUSTED -> "resource_exhausted"
        EdgeFlowStatus.CANCELLED -> "cancelled"
        EdgeFlowStatus.TIMEOUT -> "timeout"
        EdgeFlowStatus.RUNTIME_ERROR -> "runtime_error"
        EdgeFlowStatus.INTERNAL_ERROR -> "internal_error"
        EdgeFlowStatus.CONFLICT -> "conflict"
        EdgeFlowStatus.PINNED -> "pinned"
        EdgeFlowStatus.INTEGRITY -> "integrity"
        EdgeFlowStatus.STALE -> "stale"
        EdgeFlowStatus.QUOTA -> "quota"
        EdgeFlowStatus.UNTRUSTED -> "untrusted"
        EdgeFlowStatus.ARCHIVE_REJECTED -> "archive_rejected"
        EdgeFlowStatus.BUSY -> "busy"
        else -> "status_$code"
    }

    val capabilityReport: List<SdkCapability> = listOf(
        SdkCapability("core", "M0", "verified", "verified", "verified", "Curated engine/predictor/run/buffer workflow."),
        SdkCapability("models", "M1", "gated", "verified", "gated", "Native C ABI shipped; language facade deferred."),
        SdkCapability("trust", "M2", "gated", "verified", "gated", "Native C ABI shipped; language facade deferred."),
        SdkCapability("runtime", "M3", "gated", "verified", "gated", "Native C ABI shipped; language facade deferred."),
        SdkCapability("sessions", "M4", "gated", "verified", "gated", "Native C ABI shipped; language facade deferred."),
        SdkCapability("scheduler", "M5", "gated", "verified", "gated", "Native C ABI shipped; language facade deferred."),
        SdkCapability("pipeline", "M6", "gated", "verified", "gated", "Native C ABI shipped; language facade deferred."),
        SdkCapability("telemetry", "M7", "gated", "verified", "gated", "Native C ABI shipped; language facade deferred."),
        SdkCapability("contracts_predictor", "M8", "gated", "verified", "gated", "Native C ABI shipped; language facade deferred."),
        SdkCapability("reliability", "M9", "gated", "verified", "gated", "Native C ABI shipped; language facade deferred."),
        SdkCapability("streaming", "M10", "gated", "verified", "gated", "Native C ABI shipped; language facade deferred."),
    )
}

data class EdgeFlowError(
    val status: Int,
    val statusName: String,
    val message: String,
)

sealed class EdgeFlowResult<out T> {
    data class Success<T>(val value: T) : EdgeFlowResult<T>()
    data class Failure(val error: EdgeFlowError) : EdgeFlowResult<Nothing>()
}

data class TensorSpec(
    val dtype: Int,
    val rank: Int,
    val shape: LongArray,
    val dataSize: Long,
) {
    val elementCount: Long get() = dataSize / Float.SIZE_BYTES.toLong()

    override fun equals(other: Any?): Boolean {
        if (this === other) return true
        if (other !is TensorSpec) return false
        return dtype == other.dtype && rank == other.rank && dataSize == other.dataSize &&
            shape.contentEquals(other.shape)
    }

    override fun hashCode(): Int {
        var result = dtype
        result = 31 * result + rank
        result = 31 * result + dataSize.hashCode()
        result = 31 * result + shape.contentHashCode()
        return result
    }
}

enum class RunState(val value: Int) {
    QUEUED(0),
    RUNNING(1),
    COMPLETED(2),
    FAILED(3),
    CANCELLED(4),
    ;

    companion object {
        fun from(value: Int): RunState? = entries.firstOrNull { it.value == value }
    }
}

/** Entry point: version info and engine creation. */
object EdgeFlow {
    internal var bridge: EdgeFlowBridge = JniEdgeFlowBridge()

    fun abiVersion(): Int = bridge.abiVersion()

    fun version(): String = bridge.version()

    /** The load failure message when the native libraries cannot be loaded for this ABI. */
    fun loadError(): String? = bridge.loadError()

    fun isAvailable(): Boolean = loadError() == null

    fun engine(maxSessions: Int, storageRoot: String): EdgeFlowResult<EdgeFlowEngine> =
        EdgeFlowEngine.create(bridge, maxSessions, storageRoot)
}

internal fun failure(bridge: EdgeFlowBridge, status: Int): EdgeFlowResult.Failure {
    val name = bridge.statusString(status)
    val message = bridge.lastErrorMessage().ifEmpty { name }
    return EdgeFlowResult.Failure(EdgeFlowError(status, name, message))
}

internal fun closedFailure(bridge: EdgeFlowBridge, what: String): EdgeFlowResult.Failure =
    EdgeFlowResult.Failure(
        EdgeFlowError(
            status = EdgeFlowStatus.INVALID_HANDLE,
            statusName = bridge.statusString(EdgeFlowStatus.INVALID_HANDLE),
            message = "$what is closed",
        ),
    )

internal fun loadFailure(bridge: EdgeFlowBridge, message: String): EdgeFlowResult.Failure =
    EdgeFlowResult.Failure(
        EdgeFlowError(
            status = EdgeFlowStatus.NOT_SUPPORTED,
            statusName = bridge.statusString(EdgeFlowStatus.NOT_SUPPORTED),
            message = message,
        ),
    )

internal fun internalFailure(bridge: EdgeFlowBridge, error: Throwable): EdgeFlowResult.Failure =
    EdgeFlowResult.Failure(
        EdgeFlowError(
            status = EdgeFlowStatus.INTERNAL_ERROR,
            statusName = bridge.statusString(EdgeFlowStatus.INTERNAL_ERROR),
            message = error.message ?: "unexpected facade failure",
        ),
    )

/** Closeable owner of one `ef_engine_t` handle. */
class EdgeFlowEngine private constructor(
    internal val bridge: EdgeFlowBridge,
    private var handle: Long,
) : AutoCloseable {
    private val closed = AtomicBoolean(false)

    val isClosed: Boolean get() = closed.get()

    fun createPredictor(modelName: String): EdgeFlowResult<EdgeFlowPredictor> {
        bridge.loadError()?.let { return loadFailure(bridge, it) }
        if (closed.get()) return closedFailure(bridge, "engine")
        val status = IntArray(1)
        val predictorHandle = bridge.createPredictor(handle, modelName, status)
        if (predictorHandle == 0L) return failure(bridge, status[0])
        return EdgeFlowResult.Success(EdgeFlowPredictor(bridge, predictorHandle))
    }

    /** Runs [createPredictor] on [work]; [onResult] is delivered on [callback]. */
    fun createPredictorAsync(
        modelName: String,
        work: Executor,
        callback: Executor,
        onResult: (EdgeFlowResult<EdgeFlowPredictor>) -> Unit,
    ) {
        work.execute {
            val result = try {
                createPredictor(modelName)
            } catch (error: Throwable) {
                internalFailure(bridge, error)
            }
            callback.execute { onResult(result) }
        }
    }

    override fun close() {
        if (closed.compareAndSet(false, true)) {
            bridge.destroyEngine(handle)
            handle = 0L
        }
    }

    companion object {
        internal fun create(
            bridge: EdgeFlowBridge,
            maxSessions: Int,
            storageRoot: String,
        ): EdgeFlowResult<EdgeFlowEngine> {
            bridge.loadError()?.let { return loadFailure(bridge, it) }
            val status = IntArray(1)
            val handle = bridge.createEngine(maxSessions, storageRoot, status)
            if (handle == 0L) return failure(bridge, status[0])
            return EdgeFlowResult.Success(EdgeFlowEngine(bridge, handle))
        }
    }
}

/** Closeable owner of one `ef_predictor_t` handle. */
class EdgeFlowPredictor internal constructor(
    internal val bridge: EdgeFlowBridge,
    private var handle: Long,
) : AutoCloseable {
    private val closed = AtomicBoolean(false)

    val isClosed: Boolean get() = closed.get()

    val inputSpec: EdgeFlowResult<TensorSpec> get() = spec(isInput = true)

    val outputSpec: EdgeFlowResult<TensorSpec> get() = spec(isInput = false)

    private fun spec(isInput: Boolean): EdgeFlowResult<TensorSpec> {
        if (closed.get()) return closedFailure(bridge, "predictor")
        val values = bridge.predictorSpec(handle, isInput)
        val status = values[0].toInt()
        if (status != EdgeFlowStatus.OK) return failure(bridge, status)
        val shape = LongArray(8) { index -> values[3 + index] }
        return EdgeFlowResult.Success(
            TensorSpec(values[1].toInt(), values[2].toInt(), shape, values[11]),
        )
    }

    fun warm(): EdgeFlowResult<Unit> {
        if (closed.get()) return closedFailure(bridge, "predictor")
        val status = bridge.warmPredictor(handle)
        if (status != EdgeFlowStatus.OK) return failure(bridge, status)
        return EdgeFlowResult.Success(Unit)
    }

    fun warmAsync(
        work: Executor,
        callback: Executor,
        onResult: (EdgeFlowResult<Unit>) -> Unit,
    ) {
        work.execute {
            val result = try {
                warm()
            } catch (error: Throwable) {
                internalFailure(bridge, error)
            }
            callback.execute { onResult(result) }
        }
    }

    /** Synchronous prediction on the calling thread — call from a worker, never the UI thread. */
    fun predict(input: FloatArray): EdgeFlowResult<FloatArray> {
        if (closed.get()) return closedFailure(bridge, "predictor")
        val outputSpec = when (val specResult = outputSpec) {
            is EdgeFlowResult.Failure -> return specResult
            is EdgeFlowResult.Success -> specResult.value
        }
        val output = allocateOutput(outputSpec) ?: return internalFailure(
            bridge,
            IllegalArgumentException("output contract size is invalid: ${outputSpec.dataSize} bytes"),
        )
        val status = bridge.predict(handle, input, output)
        if (status != EdgeFlowStatus.OK) return failure(bridge, status)
        return EdgeFlowResult.Success(output)
    }

    fun submit(input: FloatArray): EdgeFlowResult<EdgeFlowRun> {
        if (closed.get()) return closedFailure(bridge, "predictor")
        val outputSpec = when (val specResult = outputSpec) {
            is EdgeFlowResult.Failure -> return specResult
            is EdgeFlowResult.Success -> specResult.value
        }
        val elements = outputSpec.elementCount
        if (elements < 0 || elements > Int.MAX_VALUE) {
            return internalFailure(bridge, IllegalArgumentException("output contract size is invalid"))
        }
        val status = IntArray(1)
        val runHandle = bridge.submit(handle, input, status)
        if (runHandle == 0L) return failure(bridge, status[0])
        return EdgeFlowResult.Success(EdgeFlowRun(bridge, runHandle, elements.toInt()))
    }

    /**
     * Runs submit -> wait -> result on [work] (blocking wait stays on the worker)
     * and delivers the copied output on [callback].
     */
    fun predictAsync(
        input: FloatArray,
        work: Executor,
        callback: Executor,
        onResult: (EdgeFlowResult<FloatArray>) -> Unit,
    ) {
        work.execute {
            val result = try {
                predictViaRun(input)
            } catch (error: Throwable) {
                internalFailure(bridge, error)
            }
            callback.execute { onResult(result) }
        }
    }

    /** Submit, wait (on the calling thread), copy the result and release — use from a worker. */
    fun predictViaRun(input: FloatArray, timeoutMs: Int = DEFAULT_TIMEOUT_MS): EdgeFlowResult<FloatArray> {
        val run = when (val submitted = submit(input)) {
            is EdgeFlowResult.Failure -> return submitted
            is EdgeFlowResult.Success -> submitted.value
        }
        return run.use { edgeRun -> edgeRun.awaitResult(timeoutMs) }
    }

    override fun close() {
        if (closed.compareAndSet(false, true)) {
            bridge.destroyPredictor(handle)
            handle = 0L
        }
    }

    private fun allocateOutput(outputSpec: TensorSpec): FloatArray? {
        val elements = outputSpec.elementCount
        if (elements < 0 || elements > Int.MAX_VALUE) return null
        return FloatArray(elements.toInt())
    }

    companion object {
        const val DEFAULT_TIMEOUT_MS: Int = 30_000
    }
}

/** Closeable owner of one `ef_run_t` handle returned by `ef_predictor_submit`. */
class EdgeFlowRun internal constructor(
    internal val bridge: EdgeFlowBridge,
    private var handle: Long,
    private val outputElements: Int,
) : AutoCloseable {
    private val closed = AtomicBoolean(false)

    val isClosed: Boolean get() = closed.get()

    fun poll(): EdgeFlowResult<RunState> {
        if (closed.get()) return closedFailure(bridge, "run")
        val state = IntArray(1)
        val status = bridge.pollRun(handle, state)
        if (status != EdgeFlowStatus.OK) return failure(bridge, status)
        val parsed = RunState.from(state[0])
            ?: return internalFailure(bridge, IllegalStateException("unknown run state ${state[0]}"))
        return EdgeFlowResult.Success(parsed)
    }

    /** Blocks the calling thread until terminal state or timeout — never call on the UI thread. */
    fun wait(timeoutMs: Int): EdgeFlowResult<Unit> {
        if (closed.get()) return closedFailure(bridge, "run")
        val status = bridge.waitRun(handle, timeoutMs)
        if (status != EdgeFlowStatus.OK) return failure(bridge, status)
        return EdgeFlowResult.Success(Unit)
    }

    fun cancel(): EdgeFlowResult<Unit> {
        if (closed.get()) return closedFailure(bridge, "run")
        val status = bridge.cancelRun(handle)
        if (status != EdgeFlowStatus.OK) return failure(bridge, status)
        return EdgeFlowResult.Success(Unit)
    }

    fun result(): EdgeFlowResult<FloatArray> {
        if (closed.get()) return closedFailure(bridge, "run")
        val output = FloatArray(outputElements)
        val status = bridge.runResult(handle, output)
        if (status != EdgeFlowStatus.OK) return failure(bridge, status)
        return EdgeFlowResult.Success(output)
    }

    internal fun awaitResult(timeoutMs: Int): EdgeFlowResult<FloatArray> {
        when (val waited = wait(timeoutMs)) {
            is EdgeFlowResult.Failure -> return waited
            is EdgeFlowResult.Success -> Unit
        }
        return result()
    }

    override fun close() {
        if (closed.compareAndSet(false, true)) {
            bridge.releaseRun(handle)
            handle = 0L
        }
    }
}
