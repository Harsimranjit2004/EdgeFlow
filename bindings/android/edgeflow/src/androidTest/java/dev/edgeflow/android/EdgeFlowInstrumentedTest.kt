package dev.edgeflow.android

import androidx.test.ext.junit.runners.AndroidJUnit4
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith

/**
 * Instrumentation test (W7-A02): loads the packaged native libraries for the
 * device/emulator ABI and exercises the engine lifecycle through JNI using only
 * the approved C ABI surface. Emulator evidence validates packaging and bridge
 * behaviour, not physical-device memory/thermal behaviour.
 */
@RunWith(AndroidJUnit4::class)
class EdgeFlowInstrumentedTest {
    @Test
    fun nativeLibraryLoadsAndReportsVersion() {
        assertNull("native library load failed: ${EdgeFlow.loadError()}", EdgeFlow.loadError())
        assertTrue(EdgeFlow.abiVersion() > 0)
        assertTrue(EdgeFlow.version().isNotEmpty())
    }

    @Test
    fun engineLifecycleOverJni() {
        val invalid = EdgeFlow.engine(maxSessions = 0, storageRoot = "instrumented")
        assertTrue(invalid is EdgeFlowResult.Failure)
        val invalidError = (invalid as EdgeFlowResult.Failure).error
        assertEquals(EdgeFlowStatus.INVALID_ARGUMENT, invalidError.status)
        assertTrue(invalidError.message.isNotEmpty())

        val created = EdgeFlow.engine(maxSessions = 2, storageRoot = "instrumented")
        assertTrue(created is EdgeFlowResult.Success)
        val engine = (created as EdgeFlowResult.Success).value

        // Standalone core registers no executor for model names: this is the real
        // EF_NOT_FOUND path through JNI, not a fake.
        val missing = engine.createPredictor("model-not-registered")
        assertTrue(missing is EdgeFlowResult.Failure)
        assertEquals(
            EdgeFlowStatus.NOT_FOUND,
            (missing as EdgeFlowResult.Failure).error.status,
        )

        engine.close()
        engine.close()
        val closed = engine.createPredictor("model-not-registered")
        assertTrue(closed is EdgeFlowResult.Failure)
        val closedError = (closed as EdgeFlowResult.Failure).error
        assertEquals(EdgeFlowStatus.INVALID_HANDLE, closedError.status)
        assertEquals("engine is closed", closedError.message)
    }

    /** W8-A03: repeated create/error/close cycles stay clean on the emulator. */
    @Test
    fun repeatedEngineLifecycleStaysClean() {
        repeat(25) { cycle ->
            val created = EdgeFlow.engine(maxSessions = 2, storageRoot = "instrumented")
            assertTrue("cycle $cycle engine create: $created", created is EdgeFlowResult.Success)
            val engine = (created as EdgeFlowResult.Success).value

            val missing = engine.createPredictor("model-not-registered")
            assertTrue("cycle $cycle predictor failure", missing is EdgeFlowResult.Failure)
            assertEquals(
                "cycle $cycle not_found",
                EdgeFlowStatus.NOT_FOUND,
                (missing as EdgeFlowResult.Failure).error.status,
            )

            engine.close()
            engine.close()
            assertTrue("cycle $cycle engine closed", engine.isClosed)
            val afterClose = engine.createPredictor("model-not-registered")
            assertTrue("cycle $cycle closed reject", afterClose is EdgeFlowResult.Failure)
            assertEquals(
                "cycle $cycle closed status",
                EdgeFlowStatus.INVALID_HANDLE,
                (afterClose as EdgeFlowResult.Failure).error.status,
            )
        }
    }
}
