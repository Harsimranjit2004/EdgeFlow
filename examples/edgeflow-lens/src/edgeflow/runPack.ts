import type { TensorSpec } from "@harsimranjit/edgeflow-sdk";
import { edgeflow } from "./sdk";

export interface SampleRunResult {
  fileName: string;
  inputShape: number[];
  outputShape: number[];
  outputLength: number;
  firstValues: number[];
  warmMs: number;
  predictMs: number;
}

export async function runSampleModel(modelId: string): Promise<SampleRunResult> {
  if (!edgeflow.available) throw new Error("EdgeFlow native module unavailable");
  const fileName = `${modelId.split(".").pop()}.pte`;
  const engine = await edgeflow.createEngine({ maxSessions: 1, storageRoot: "models" });
  try {
    const predictor = await engine.createPredictor(fileName);
    try {
      const inputSpec: TensorSpec = await predictor.inputSpec();
      const outputSpec: TensorSpec = await predictor.outputSpec();
      const input = new Float32Array(Math.floor(inputSpec.dataSize / Float32Array.BYTES_PER_ELEMENT));
      for (let i = 0; i < input.length; i += 1) input[i] = ((i % 17) - 8) / 64;
      const warmStart = Date.now();
      await predictor.warm();
      const warmMs = Date.now() - warmStart;
      const start = Date.now();
      const output = await predictor.predict(input);
      const predictMs = Date.now() - start;
      return {
        fileName,
        inputShape: inputSpec.shape,
        outputShape: outputSpec.shape,
        outputLength: output.length,
        firstValues: Array.from(output.slice(0, 4)),
        warmMs,
        predictMs,
      };
    } finally {
      await predictor.close();
    }
  } finally {
    await engine.close();
  }
}
