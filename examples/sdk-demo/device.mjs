// Real device entry (Expo custom development build / RN native module).
// Not executed on the host: the SDK native module is not present outside a
// development build; this file documents the exact call sites an app uses.
import edgeflowSdk from "@harsimranjit2004/edgeflow-sdk";
const { createEdgeFlow, EdgeFlowError } = edgeflowSdk;

export async function runOnDevice(storageRoot = "models") {
  const edgeflow = createEdgeFlow();
  if (!edgeflow.available) throw new Error(edgeflow.loadError ?? "EdgeFlow native module unavailable");
  const engine = await edgeflow.createEngine({ maxSessions: 2, storageRoot });
  try {
    const predictor = await engine.createPredictor("tinycnn");
    try {
      await predictor.warm();
      return await predictor.predict(new Float32Array([1, 2, 3, 4]));
    } catch (error) {
      if (error instanceof EdgeFlowError) {
        console.warn("EdgeFlow typed failure", error.status, error.statusName, error.message);
      }
      throw error;
    } finally {
      await predictor.close();
    }
  } finally {
    await engine.close();
  }
}
