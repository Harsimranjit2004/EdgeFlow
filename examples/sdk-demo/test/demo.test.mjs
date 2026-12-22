import test from "node:test";
import assert from "node:assert/strict";
import { runDemo } from "../demo.mjs";

test("reference demo exercises every SDK v2 public value/method with truthful gated rows", async () => {
  const summary = await runDemo({ silent: true });
  assert.equal(summary.complete, true);
  assert.equal(summary.version.sdk, "2.0.0");
  assert.equal(summary.version.abi, 1);
  assert.equal(summary.capabilities.length, 11);
  assert.equal(summary.capabilities[0], "M0:verified");
  assert.deepEqual(summary.capabilities.slice(1), [
    "M1:gated", "M2:gated", "M3:gated", "M4:gated", "M5:gated",
    "M6:gated", "M7:gated", "M8:gated", "M9:gated", "M10:gated",
  ]);
  assert.equal(summary.statuses.length, 20);
  assert.ok(summary.log.some((line) => line.startsWith("typed-error:17:untrusted")));
  assert.ok(summary.log.some((line) => line.startsWith("typed-error:9:timeout")));
  assert.ok(summary.log.some((line) => line.includes("missing-native-module")));
  assert.ok(summary.log.some((line) => line.includes("DEMO_OK")));
  assert.ok(summary.methods.length >= 20);
});
