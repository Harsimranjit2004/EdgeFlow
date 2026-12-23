// Host tests for the M8 contract / operation / predictor-registry facade.
import test from "node:test";
import assert from "node:assert/strict";
import {
  CONTRACT_LAYER,
  EdgeFlowError,
  EdgeFlowStatus,
  contractDeserialize,
  contractDigest,
  contractSerialize,
  contractValidate,
  contractValidateValues,
  openPredictorRegistry,
  operationDescribe,
  operationExecute,
  operationList,
  predictorSpecDeserialize,
  predictorSpecSerialize,
} from "../src/index";
import type {
  Contract,
  EdgeFlowModelRegistry,
  NativeEdgeFlowRuntimeModule,
  PredictorResolution,
  PredictorSpec,
} from "../src/index";

const TENSOR = {
  portName: "frame",
  dtype: "float32",
  layout: "nhwc" as const,
  optionality: "required" as const,
  normalization: "unit_0_1" as const,
  semantic: "image_rgb" as const,
  shapeMin: [1, 192, 192, 4],
  shapeMax: [1, 192, 192, 4],
};

const CONTRACT: Contract = {
  contractId: "lens.facemesh.input",
  contractVersion: 1,
  schemaVersion: 1,
  inputs: [TENSOR],
  outputs: [],
};

const DRIVER_SPEC_CONTRACT: Contract = {
  contractId: "lens.driver.out",
  contractVersion: 1,
  inputs: [{ ...TENSOR, portName: "x", layout: "flat", semantic: "statistics", normalization: "none", shapeMin: [2], shapeMax: [2] }],
  outputs: [],
};

const SPEC: PredictorSpec = {
  predictorId: "lens.facemesh.predictor",
  predictorVersion: 1,
  modelId: "org.edgeflow.facemesh",
  modelVersion: 1,
  variant: "fp32",
  manifestDigest: "1a7c".repeat(16),
  inputContract: DRIVER_SPEC_CONTRACT,
  outputContract: DRIVER_SPEC_CONTRACT,
  modelInputContract: DRIVER_SPEC_CONTRACT,
  modelOutputContract: DRIVER_SPEC_CONTRACT,
  providerId: "lens.camera",
  providerVersion: 1,
};

const RESOLUTION: PredictorResolution = {
  predictorId: "lens.facemesh.predictor",
  predictorVersion: 1,
  modelId: "org.edgeflow.facemesh",
  modelVersion: 1,
  variant: "fp32",
  manifestDigest: "1a7c".repeat(16),
  artifactSha256: "01a6".repeat(16),
  artifactBytes: 2470068,
  modelState: 5,
  modelVerdict: 2,
  trusted: true,
  trustMetadataDigest: "bb".repeat(32),
  trustKeyId: "lens-dev-1",
  providerId: "lens.camera",
  providerVersion: 1,
  inputContractDigest: "cc".repeat(32),
  outputContractDigest: "dd".repeat(32),
  modelInputContractDigest: "ee".repeat(32),
  modelOutputContractDigest: "ff".repeat(32),
  preprocessOps: [],
  postprocessOps: [],
  resolutionDigest: "11".repeat(32),
  runtimeResolution: {
    modelId: "org.edgeflow.facemesh",
    version: 1,
    variant: "fp32",
    manifestDigest: "1a7c".repeat(16),
    artifactSha256: "01a6".repeat(16),
    artifactBytes: 2470068,
    runtimeId: "executorch",
    runtimeVersion: "1.5.0",
    buildId: "test",
    snapshotKey: "4fd2".repeat(16),
    state: 5,
    verdict: 2,
    reasons: 0,
    detail: "",
  },
};

function makeFake() {
  const calls: Array<{ method: string; args: unknown[] }> = [];
  const destroyed: number[] = [];
  let createFails = false;
  const record = (method: string, args: unknown[]) => calls.push({ method, args });
  const outBytes = Buffer.from(new Float32Array([1.25, 2.5]).buffer);
  const ok = { status: 0, error: { status: 0, layer: 0, code: 0, portIndex: -1, portName: "", field: "", message: "" } };
  const raw = {
    contractValidate: async (contractJson: string) => {
      record("contractValidate", [contractJson]);
      return JSON.stringify({ valid: true, ...ok });
    },
    contractDigest: async (contractJson: string) => {
      record("contractDigest", [contractJson]);
      return JSON.stringify({ ...ok, digest: "aa".repeat(32) });
    },
    contractSerialize: async (contractJson: string) => {
      record("contractSerialize", [contractJson]);
      return JSON.stringify({ ...ok, text: "edgeflow.contract.v1\ncontract_id=lens.facemesh.input\n" });
    },
    contractDeserialize: async (text: string) => {
      record("contractDeserialize", [text]);
      return JSON.stringify({ ...ok, contract: CONTRACT });
    },
    contractValidateRuntime: async (contractJson: string, capabilitiesJson: string) => {
      record("contractValidateRuntime", [contractJson, capabilitiesJson]);
      return JSON.stringify({ valid: true, ...ok });
    },
    contractValidateValues: async (contractJson: string, valuesJson: string, outputsMode: boolean) => {
      record("contractValidateValues", [contractJson, valuesJson, outputsMode]);
      return JSON.stringify({
        valid: false,
        status: 1,
        error: { status: 1, layer: CONTRACT_LAYER.instanceValues, code: 32, portIndex: 0, portName: "frame", field: "tensor.shape", message: "shape mismatch" },
      });
    },
    operationList: async () => {
      record("operationList", []);
      return JSON.stringify({
        operations: [
          { operationId: "layout_nhwc_to_nchw_normalize", operationVersion: 1, declaredCopies: 1, declaredAllocations: 1, flags: 1 },
        ],
      });
    },
    operationDescribe: async (id: string, version: number) => {
      record("operationDescribe", [id, version]);
      return JSON.stringify({
        ...ok,
        description: {
          operationId: id,
          operationVersion: version,
          declaredCopies: 1,
          declaredAllocations: 1,
          maxResourceEstimateBytes: 4294967296,
          flags: 1,
          inputContract: DRIVER_SPEC_CONTRACT,
          outputContract: DRIVER_SPEC_CONTRACT,
        },
      });
    },
    operationExecute: async (id: string, version: number, inputsJson: string, outputContractJson: string | null) => {
      record("operationExecute", [id, version, inputsJson, outputContractJson]);
      return JSON.stringify({
        ...ok,
        output: {
          dtype: "float32",
          rank: 1,
          dims: [2],
          layout: "flat",
          byteLength: outBytes.length,
          copies: 1,
          bytesAllocated: 8,
          estimatedBytes: 8,
          dataBase64: outBytes.toString("base64"),
        },
      });
    },
    predictorRegistryCreate: async () => {
      record("predictorRegistryCreate", []);
      if (createFails) {
        return JSON.stringify({ status: 2, error: { status: 2, layer: CONTRACT_LAYER.predictor, code: 52, portIndex: -1, portName: "", field: "predictor", message: "registry create failed" }, registry: 0 });
      }
      return "1001";
    },
    predictorRegistryDestroy: async (registry: number) => {
      record("predictorRegistryDestroy", [registry]);
      destroyed.push(registry);
    },
    predictorRegistryRegisterProvider: async (registry: number, providerJson: string) => {
      record("predictorRegistryRegisterProvider", [registry, providerJson]);
      return JSON.stringify(ok);
    },
    predictorRegistryRegisterSpec: async (registry: number, specJson: string) => {
      record("predictorRegistryRegisterSpec", [registry, specJson]);
      return JSON.stringify(ok);
    },
    predictorRegistryLookup: async (registry: number, id: string, version: number) => {
      record("predictorRegistryLookup", [registry, id, version]);
      return JSON.stringify({ ...ok, spec: SPEC });
    },
    predictorRegistryList: async (registry: number) => {
      record("predictorRegistryList", [registry]);
      return JSON.stringify({ predictors: [{ predictorId: SPEC.predictorId, predictorVersion: 1, flags: 0 }] });
    },
    predictorResolve: async (registry: number, id: string, version: number, modelRegistry: number, caps: string | null, verdict: string | null) => {
      record("predictorResolve", [registry, id, version, modelRegistry, caps, verdict]);
      return JSON.stringify({ ...ok, resolution: RESOLUTION });
    },
    predictorCreateFromResolution: async (engine: number, modelRegistry: number, resolutionJson: string) => {
      record("predictorCreateFromResolution", [engine, modelRegistry, resolutionJson]);
      return JSON.stringify({ ...ok, predictor: 9001 });
    },
    predictorSpecSerialize: async (specJson: string) => {
      record("predictorSpecSerialize", [specJson]);
      return JSON.stringify({ ...ok, text: "edgeflow.predictor.spec.v1\n" });
    },
    predictorSpecDeserialize: async (text: string) => {
      record("predictorSpecDeserialize", [text]);
      return JSON.stringify({ ...ok, spec: SPEC });
    },
  };
  return {
    native: raw as unknown as NativeEdgeFlowRuntimeModule,
    calls,
    destroyed,
    setCreateFails: (value: boolean) => {
      createFails = value;
    },
  };
}

test("M8 contracts: validate, digest, serialize/deserialize, values validation with layer errors", async () => {
  const f = makeFake();
  const valid = await contractValidate(CONTRACT, f.native);
  assert.equal(valid.valid, true);
  assert.equal((JSON.parse(f.calls[0].args[0] as string) as Contract).contractId, "lens.facemesh.input");

  assert.equal((await contractDigest(CONTRACT, f.native)).digest, "aa".repeat(32));
  const serialized = await contractSerialize(CONTRACT, f.native);
  assert.match(serialized.text, /edgeflow\.contract\.v1/);
  const roundtrip = await contractDeserialize(serialized.text, f.native);
  assert.equal(roundtrip.contract?.contractId, "lens.facemesh.input");

  const values = await contractValidateValues(
    CONTRACT,
    [{ portName: "frame", layout: "nhwc", tensor: { dims: [2], data: new Float32Array([1, 2]) } }],
    {},
    f.native,
  );
  assert.equal(values.valid, false);
  assert.equal(values.error.layer, CONTRACT_LAYER.instanceValues);
  assert.equal(values.error.code, 32);
  assert.equal(values.error.portName, "frame");
  const call = f.calls.find((c) => c.method === "contractValidateValues")!;
  const wire = JSON.parse(call.args[1] as string) as Array<{ tensor: { dtype: string; dataBase64: string } }>;
  assert.equal(wire[0].tensor.dtype, "float32");
  assert.equal(call.args[2], false);
});

test("M8 operations: list, describe and execute with decoded float32 output", async () => {
  const f = makeFake();
  const listed = await operationList(f.native);
  assert.equal(listed.operations[0].operationId, "layout_nhwc_to_nchw_normalize");
  const described = await operationDescribe("scale_bias", 1, f.native);
  assert.equal(described.description?.declaredCopies, 1);
  const executed = await operationExecute(
    "scale_bias",
    1,
    [{ portName: "x", layout: "flat", tensor: { dims: [2], data: new Float32Array([1, 1]) } }],
    undefined,
    f.native,
  );
  assert.equal(executed.status, 0);
  assert.ok(executed.output);
  assert.ok(Math.abs(executed.output.data[0] - 1.25) < 1e-6);
  assert.ok(Math.abs(executed.output.data[1] - 2.5) < 1e-6);
  assert.equal(executed.output.copies, 1);
  assert.equal(executed.output.layout, "flat");
});

test("M8 predictor registry: register provider/spec, lookup, resolve, factory handoff and close", async () => {
  const f = makeFake();
  const registry = await openPredictorRegistry(f.native);
  const providerResult = await registry.registerProvider({
    providerId: "lens.camera",
    providerVersion: 1,
    outputContract: CONTRACT,
  });
  assert.equal(providerResult.status, 0);
  assert.equal((await registry.registerSpec(SPEC)).status, 0);
  const lookup = await registry.lookup("lens.facemesh.predictor", 1);
  assert.equal(lookup.spec?.predictorId, "lens.facemesh.predictor");
  assert.deepEqual((await registry.list()).predictors.map((p) => p.predictorId), ["lens.facemesh.predictor"]);
  const modelRegistry = { handle: 101 } as unknown as EdgeFlowModelRegistry;
  const resolved = await registry.resolve({ predictorId: "lens.facemesh.predictor", predictorVersion: 1, modelRegistry });
  assert.equal(resolved.status, 0);
  assert.equal(resolved.resolution?.resolutionDigest, "11".repeat(32));
  assert.equal(resolved.resolution?.runtimeResolution.snapshotKey, "4fd2".repeat(16));
  const resolveCall = f.calls.find((c) => c.method === "predictorResolve")!;
  assert.equal(resolveCall.args[3], 101);
  assert.equal(resolveCall.args[4], null);
  assert.equal(resolveCall.args[5], null);

  const created = await registry.createPredictor(700, modelRegistry, resolved.resolution!);
  assert.equal(created.predictor, 9001);
  const createCall = f.calls.find((c) => c.method === "predictorCreateFromResolution")!;
  assert.equal(createCall.args[0], 700);
  assert.equal(createCall.args[1], 101);
  assert.equal((JSON.parse(createCall.args[2] as string) as PredictorResolution).resolutionDigest, "11".repeat(32));

  assert.match((await predictorSpecSerialize(SPEC, f.native)).text, /edgeflow\.predictor\.spec\.v1/);
  assert.equal((await predictorSpecDeserialize("x", f.native)).spec?.predictorId, "lens.facemesh.predictor");

  await registry.close();
  await registry.close();
  assert.deepEqual(f.destroyed, [1001]);
  await assert.rejects(
    () => registry.list(),
    (error: unknown) => error instanceof EdgeFlowError && error.status === EdgeFlowStatus.invalidHandle,
  );
});

test("M8 predictor registry create failure surfaces a typed error", async () => {
  const f = makeFake();
  f.setCreateFails(true);
  await assert.rejects(
    () => openPredictorRegistry(f.native),
    (error: unknown) => error instanceof EdgeFlowError && error.status === 2 && error.message === "registry create failed",
  );
});
