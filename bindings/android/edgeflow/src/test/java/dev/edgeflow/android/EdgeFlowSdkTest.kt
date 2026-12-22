package dev.edgeflow.android

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class EdgeFlowSdkTest {
    @Test
    fun sdkInfoAndCapabilityReportAreTruthful() {
        assertEquals("2.0.0", EDGEFLOW_SDK_VERSION)
        assertEquals("edgeflow.sdk.surface.v2", EDGEFLOW_SURFACE_VERSION)
        assertEquals(1, EDGEFLOW_ABI_VERSION_NUMBER)
        assertEquals("2.0.0", EdgeFlowSdk.sdkInfo.sdkVersion)
        assertEquals(1, EdgeFlowSdk.sdkInfo.abiVersion)
        val report = EdgeFlowSdk.capabilityReport
        assertEquals(11, report.size)
        assertEquals(
            listOf("M0", "M1", "M2", "M3", "M4", "M5", "M6", "M7", "M8", "M9", "M10"),
            report.map { it.milestone },
        )
        assertEquals("verified", report[0].status)
        for (row in report.drop(1)) {
            assertEquals("gated", row.status)
            assertEquals("verified", row.cAbi)
            assertEquals("gated", row.binding)
            assertTrue(row.note.contains("deferred"))
        }
    }

    @Test
    fun additiveStatusConstantsMatchCanonicalCodes() {
        assertEquals(12, EdgeFlowStatus.CONFLICT)
        assertEquals(13, EdgeFlowStatus.PINNED)
        assertEquals(14, EdgeFlowStatus.INTEGRITY)
        assertEquals(15, EdgeFlowStatus.STALE)
        assertEquals(16, EdgeFlowStatus.QUOTA)
        assertEquals(17, EdgeFlowStatus.UNTRUSTED)
        assertEquals(18, EdgeFlowStatus.ARCHIVE_REJECTED)
        assertEquals(19, EdgeFlowStatus.BUSY)
        assertEquals(
            listOf("conflict", "pinned", "integrity", "stale", "quota", "untrusted", "archive_rejected", "busy"),
            listOf(12, 13, 14, 15, 16, 17, 18, 19).map { EdgeFlowSdk.statusName(it) },
        )
    }
}
