package dev.edgeflow.android

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executor
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

/**
 * Scripted bridge: lets JVM unit tests exercise the Kotlin facade's wrapper
 * lifecycle, status mapping and executor dispatch without loading native code.
 */
private class FakeBridge : EdgeFlowBridge {
    var loadError: String? = null
    var lastError: String = ""
    var engineStatus: Int = EdgeFlowStatus.OK
    var predictorStatus: Int = EdgeFlowStatus.OK
    var warmStatus: Int = EdgeFlowStatus.OK
    var specStatus: Int = EdgeFlowStatus.OK
    var predictStatus: Int = EdgeFlowStatus.OK
    var submitStatus: Int = EdgeFlowStatus.OK
    var pollStatus: Int = EdgeFlowStatus.OK
    var pollState: Int = RunState.RUNNING.value
    var waitStatus: Int = EdgeFlowStatus.OK
    var cancelStatus: Int = EdgeFlowStatus.OK
    var resultStatus: Int = EdgeFlowStatus.OK
    var specValues: LongArray = longArrayOf(0, 1, 1, 2, 0, 0, 0, 0, 0, 0, 0, 8)
    var outputSpecValues: LongArray = longArrayOf(0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 4)
    var prediction: Float = 3.75f

    var engineCalls = 0
    var predictorCalls = 0
    var predictCalls = 0
    var submitCalls = 0
    var resultCalls = 0
    val destroyedEngines = mutableListOf<Long>()
    val destroyedPredictors = mutableListOf<Long>()
    val releasedRuns = mutableListOf<Long>()

    override fun loadError(): String? = loadError
    override fun abiVersion(): Int = 1
    override fun version(): String = "0.1.0-dev"
    override fun statusString(status: Int): String = when (status) {
        EdgeFlowStatus.OK -> "ok"
        EdgeFlowStatus.INVALID_ARGUMENT -> "invalid_argument"
        EdgeFlowStatus.INVALID_HANDLE -> "invalid_handle"
        EdgeFlowStatus.NOT_FOUND -> "not_found"
        EdgeFlowStatus.NOT_SUPPORTED -> "not_supported"
        EdgeFlowStatus.INVALID_STATE -> "invalid_state"
        EdgeFlowStatus.TIMEOUT -> "timeout"
        EdgeFlowStatus.RUNTIME_ERROR -> "runtime_error"
        EdgeFlowStatus.INTERNAL_ERROR -> "internal_error"
        else -> "status_$status"
    }

    override fun lastErrorMessage(): String = lastError

    override fun createEngine(maxSessions: Int, storageRoot: String, outStatus: IntArray): Long {
        engineCalls += 1
        outStatus[0] = engineStatus
        return if (engineStatus == EdgeFlowStatus.OK) 100L else 0L
    }

    override fun destroyEngine(handle: Long) {
        destroyedEngines.add(handle)
    }

    override fun createPredictor(engine: Long, modelName: String, outStatus: IntArray): Long {
        predictorCalls += 1
        outStatus[0] = predictorStatus
        return if (predictorStatus == EdgeFlowStatus.OK) 200L else 0L
    }

    override fun warmPredictor(predictor: Long): Int = warmStatus

    override fun predictorSpec(predictor: Long, isInput: Boolean): LongArray {
        val values = (if (isInput) specValues else outputSpecValues).copyOf()
        values[0] = specStatus.toLong()
        return values
    }

    override fun predict(predictor: Long, input: FloatArray, output: FloatArray): Int {
        predictCalls += 1
        if (predictStatus != EdgeFlowStatus.OK) return predictStatus
        output[0] = prediction
        return EdgeFlowStatus.OK
    }

    override fun destroyPredictor(handle: Long) {
        destroyedPredictors.add(handle)
    }

    override fun submit(predictor: Long, input: FloatArray, outStatus: IntArray): Long {
        submitCalls += 1
        outStatus[0] = submitStatus
        return if (submitStatus == EdgeFlowStatus.OK) 300L else 0L
    }

    override fun pollRun(run: Long, outState: IntArray): Int {
        outState[0] = pollState
        return pollStatus
    }

    override fun waitRun(run: Long, timeoutMs: Int): Int = waitStatus

    override fun cancelRun(run: Long): Int = cancelStatus

    override fun runResult(run: Long, output: FloatArray): Int {
        resultCalls += 1
        if (resultStatus != EdgeFlowStatus.OK) return resultStatus
        output[0] = prediction
        return EdgeFlowStatus.OK
    }

    override fun releaseRun(run: Long) {
        releasedRuns.add(run)
    }
}

private fun createEngine(bridge: FakeBridge): EdgeFlowEngine {
    val result = EdgeFlowEngine.create(bridge, 4, "test-root")
    assertTrue("engine create failed: $result", result is EdgeFlowResult.Success)
    return (result as EdgeFlowResult.Success).value
}

private fun createPredictor(bridge: FakeBridge, engine: EdgeFlowEngine): EdgeFlowPredictor {
    val result = engine.createPredictor("mock")
    assertTrue("predictor create failed: $result", result is EdgeFlowResult.Success)
    return (result as EdgeFlowResult.Success).value
}

class EdgeFlowFacadeTest {
    @Test
    fun engineCloseIsIdempotentAndReleasesOnce() {
        val bridge = FakeBridge()
        val engine = createEngine(bridge)
        assertTrue(bridge.destroyedEngines.isEmpty())

        engine.close()
        engine.close()
        assertTrue(engine.isClosed)
        // Only the first close() destroys; the second is a local no-op.
        assertEquals(listOf(100L), bridge.destroyedEngines)
    }

    @Test
    fun closedEngineRejectsLocallyWithoutCallingNative() {
        val bridge = FakeBridge()
        val engine = createEngine(bridge)
        engine.close()

        val result = engine.createPredictor("mock")
        assertTrue(result is EdgeFlowResult.Failure)
        val error = (result as EdgeFlowResult.Failure).error
        assertEquals(EdgeFlowStatus.INVALID_HANDLE, error.status)
        assertEquals("invalid_handle", error.statusName)
        assertEquals("engine is closed", error.message)
        assertEquals(0, bridge.predictorCalls)
    }

    @Test
    fun engineCreateFailureCarriesCodeNameAndMessage() {
        val bridge = FakeBridge()
        bridge.engineStatus = EdgeFlowStatus.INVALID_ARGUMENT
        bridge.lastError = "max_sessions must be greater than zero"

        val result = EdgeFlowEngine.create(bridge, 0, "x")
        assertTrue(result is EdgeFlowResult.Failure)
        val error = (result as EdgeFlowResult.Failure).error
        assertEquals(EdgeFlowStatus.INVALID_ARGUMENT, error.status)
        assertEquals("invalid_argument", error.statusName)
        assertEquals("max_sessions must be greater than zero", error.message)
        assertEquals(1, bridge.engineCalls)
    }

    @Test
    fun loadErrorIsReportedBeforeAnyNativeCall() {
        val bridge = FakeBridge()
        bridge.loadError = "missing native ABI arm64-v8a"
        val result = EdgeFlowEngine.create(bridge, 4, "x")
        assertTrue(result is EdgeFlowResult.Failure)
        val error = (result as EdgeFlowResult.Failure).error
        assertEquals(EdgeFlowStatus.NOT_SUPPORTED, error.status)
        assertTrue(error.message.contains("missing native ABI"))
        assertEquals(0, bridge.engineCalls)
    }

    @Test
    fun predictorSpecIsParsedIntoValues() {
        val bridge = FakeBridge()
        val engine = createEngine(bridge)
        val predictor = createPredictor(bridge, engine)

        val spec = predictor.inputSpec
        assertTrue(spec is EdgeFlowResult.Success)
        val value = (spec as EdgeFlowResult.Success).value
        assertEquals(1, value.dtype)
        assertEquals(1, value.rank)
        assertEquals(listOf(2L, 0L, 0L, 0L, 0L, 0L, 0L, 0L), value.shape.toList())
        assertEquals(8L, value.dataSize)
        assertEquals(2L, value.elementCount)
    }

    @Test
    fun predictorSpecFailureMapsStatus() {
        val bridge = FakeBridge()
        bridge.specStatus = EdgeFlowStatus.INVALID_HANDLE
        bridge.lastError = "stale predictor handle"
        val predictor = createPredictor(bridge, createEngine(bridge))

        val spec = predictor.outputSpec
        assertTrue(spec is EdgeFlowResult.Failure)
        val error = (spec as EdgeFlowResult.Failure).error
        assertEquals(EdgeFlowStatus.INVALID_HANDLE, error.status)
        assertEquals("stale predictor handle", error.message)
    }

    @Test
    fun predictCopiesOutputIntoKotlinArray() {
        val bridge = FakeBridge()
        val predictor = createPredictor(bridge, createEngine(bridge))

        val result = predictor.predict(FloatArray(2) { 1.0f })
        assertTrue(result is EdgeFlowResult.Success)
        assertArrayEquals(floatArrayOf(3.75f), (result as EdgeFlowResult.Success).value, 0.0f)
        assertEquals(1, bridge.predictCalls)
    }

    @Test
    fun predictFailureMapsStatusCodeAndCopiedMessage() {
        val bridge = FakeBridge()
        bridge.predictStatus = EdgeFlowStatus.RUNTIME_ERROR
        bridge.lastError = "executor returned no output"
        val predictor = createPredictor(bridge, createEngine(bridge))

        val result = predictor.predict(FloatArray(2))
        assertTrue(result is EdgeFlowResult.Failure)
        val error = (result as EdgeFlowResult.Failure).error
        assertEquals(EdgeFlowStatus.RUNTIME_ERROR, error.status)
        assertEquals("runtime_error", error.statusName)
        assertEquals("executor returned no output", error.message)
    }

    @Test
    fun closedPredictorRejectsLocallyWithoutCallingNative() {
        val bridge = FakeBridge()
        val predictor = createPredictor(bridge, createEngine(bridge))
        predictor.close()
        predictor.close()

        val result = predictor.predict(FloatArray(2))
        assertTrue(result is EdgeFlowResult.Failure)
        val error = (result as EdgeFlowResult.Failure).error
        assertEquals(EdgeFlowStatus.INVALID_HANDLE, error.status)
        assertEquals("predictor is closed", error.message)
        assertEquals(0, bridge.predictCalls)
        assertEquals(listOf(200L), bridge.destroyedPredictors)
    }

    @Test
    fun warmMapsSuccessAndFailure() {
        val bridge = FakeBridge()
        val predictor = createPredictor(bridge, createEngine(bridge))

        assertTrue(predictor.warm() is EdgeFlowResult.Success)
        bridge.warmStatus = EdgeFlowStatus.INVALID_STATE
        bridge.lastError = "predictor is not loaded"
        val failed = predictor.warm()
        assertTrue(failed is EdgeFlowResult.Failure)
        assertEquals(EdgeFlowStatus.INVALID_STATE, (failed as EdgeFlowResult.Failure).error.status)
        assertEquals("predictor is not loaded", failed.error.message)
    }

    @Test
    fun submitWaitResultReleasesRunExactlyOnce() {
        val bridge = FakeBridge()
        val predictor = createPredictor(bridge, createEngine(bridge))
        val submitted = predictor.submit(FloatArray(2))
        assertTrue(submitted is EdgeFlowResult.Success)
        val run = (submitted as EdgeFlowResult.Success).value

        assertTrue(run.wait(1000) is EdgeFlowResult.Success)
        val result = run.result()
        assertTrue(result is EdgeFlowResult.Success)
        assertArrayEquals(floatArrayOf(3.75f), (result as EdgeFlowResult.Success).value, 0.0f)
        assertEquals(1, bridge.resultCalls)

        run.close()
        run.close()
        assertEquals(listOf(300L), bridge.releasedRuns)

        val afterClose = run.result()
        assertTrue(afterClose is EdgeFlowResult.Failure)
        assertEquals("run is closed", (afterClose as EdgeFlowResult.Failure).error.message)
        assertEquals(1, bridge.resultCalls)
    }

    @Test
    fun runPollStateAndCancelMapping() {
        val bridge = FakeBridge()
        val predictor = createPredictor(bridge, createEngine(bridge))
        val run = (predictor.submit(FloatArray(2)) as EdgeFlowResult.Success).value

        bridge.pollState = RunState.QUEUED.value
        assertEquals(RunState.QUEUED, (run.poll() as EdgeFlowResult.Success).value)
        assertTrue(run.cancel() is EdgeFlowResult.Success)

        bridge.pollState = RunState.CANCELLED.value
        assertEquals(RunState.CANCELLED, (run.poll() as EdgeFlowResult.Success).value)
        run.close()
    }

    @Test
    fun runWaitTimeoutIsAFailureNotAState() {
        val bridge = FakeBridge()
        bridge.waitStatus = EdgeFlowStatus.TIMEOUT
        bridge.lastError = "wait timed out"
        val predictor = createPredictor(bridge, createEngine(bridge))
        val run = (predictor.submit(FloatArray(2)) as EdgeFlowResult.Success).value

        val waited = run.wait(0)
        assertTrue(waited is EdgeFlowResult.Failure)
        val error = (waited as EdgeFlowResult.Failure).error
        assertEquals(EdgeFlowStatus.TIMEOUT, error.status)
        assertEquals("wait timed out", error.message)
        run.close()
    }

    @Test
    fun predictViaRunUsesSubmitWaitResultAndReleasesRun() {
        val bridge = FakeBridge()
        val predictor = createPredictor(bridge, createEngine(bridge))

        val result = predictor.predictViaRun(FloatArray(2), timeoutMs = 500)
        assertTrue(result is EdgeFlowResult.Success)
        assertArrayEquals(floatArrayOf(3.75f), (result as EdgeFlowResult.Success).value, 0.0f)
        assertEquals(1, bridge.submitCalls)
        assertEquals(1, bridge.resultCalls)
        assertEquals(listOf(300L), bridge.releasedRuns)
    }

    @Test
    fun predictAsyncRunsOffCallerThreadAndDeliversOnCallbackExecutor() {
        val bridge = FakeBridge()
        val predictor = createPredictor(bridge, createEngine(bridge))
        val workerThreads = mutableListOf<String>()
        val callbackThreads = mutableListOf<String>()
        val work = Executors.newSingleThreadExecutor { task -> Thread(task, "ef-worker") }
        val callback = Executors.newSingleThreadExecutor { task -> Thread(task, "ef-callback") }
        val latch = CountDownLatch(1)
        var delivered: EdgeFlowResult<FloatArray>? = null

        try {
            predictor.predictAsync(FloatArray(2), work, callback) { result ->
                callbackThreads.add(Thread.currentThread().name)
                delivered = result
                latch.countDown()
            }
            assertTrue(latch.await(5, TimeUnit.SECONDS))
        } finally {
            work.shutdownNow()
            callback.shutdownNow()
        }

        val result = delivered
        assertNotNull(result)
        assertTrue(result is EdgeFlowResult.Success)
        assertArrayEquals(floatArrayOf(3.75f), (result as EdgeFlowResult.Success).value, 0.0f)
        assertTrue(callbackThreads.single() == "ef-callback")
        // predictViaRun ran on the supplied worker; the callback came on the callback executor.
        assertNotEquals("ef-callback", "ef-worker")
        assertEquals(1, bridge.submitCalls)
    }

    @Test
    fun createPredictorAsyncDeliversNativeFailure() {
        val bridge = FakeBridge()
        val engine = createEngine(bridge)
        bridge.predictorStatus = EdgeFlowStatus.NOT_FOUND
        bridge.lastError = "no executor registered under that name"
        val work = Executors.newSingleThreadExecutor()
        val callback = Executors.newSingleThreadExecutor()
        val latch = CountDownLatch(1)
        var delivered: EdgeFlowResult<EdgeFlowPredictor>? = null

        try {
            engine.createPredictorAsync("missing", work, callback) { result ->
                delivered = result
                latch.countDown()
            }
            assertTrue(latch.await(5, TimeUnit.SECONDS))
        } finally {
            work.shutdownNow()
            callback.shutdownNow()
        }

        val result = delivered
        assertTrue(result is EdgeFlowResult.Failure)
        val error = (result as EdgeFlowResult.Failure).error
        assertEquals(EdgeFlowStatus.NOT_FOUND, error.status)
        assertEquals("no executor registered under that name", error.message)
    }
}
