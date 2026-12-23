// M8 contracts + allowlisted operations + named predictor registry over the
// frozen C ABI (additive v1; ABI version unchanged).
//
// Contracts are immutable, versioned, bounded typed port descriptions validated
// in four ordered layers (structure, static types/shapes/layouts, runtime
// capability compatibility, instance values/outputs). Errors carry a stable
// code/layer/port/field and never include raw values. Operations are the core's
// fixed allowlist; the predictor registry resolves exact dependency pins (model
// + trust verdict + runtime snapshot + contracts + op chain) and hands off to
// the M0 predictor factory.
import { EdgeFlowError, EdgeFlowStatus } from "./types";
import {
  closedHandleError,
  decodeFloat32TensorWire,
  encodeFloat32TensorWire,
  requireRuntimeNativeModule,
} from "./sessions";
import type { Float32TensorOutput, NativeEdgeFlowRuntimeModule } from "./sessions";
import type { EdgeFlowModelRegistry, RuntimeCapabilities, TrustVerdictReport } from "./model";

export const CONTRACT_LAYER = {
  none: 0,
  structure: 1,
  staticTypes: 2,
  runtimeCompat: 3,
  instanceValues: 4,
  operation: 5,
  predictor: 6,
} as const;

export interface ContractTensor {
  readonly portName: string;
  readonly dtype: string;
  readonly layout: "nchw" | "nhwc" | "flat" | "unspecified" | number;
  readonly optionality: "required" | "optional" | "unspecified" | number;
  readonly normalization: "none" | "unit_0_1" | "unit_minus1_1" | "affine" | "unspecified" | number;
  readonly semantic:
    | "generic"
    | "image_rgb"
    | "image_gray"
    | "embedding"
    | "logits"
    | "coordinates"
    | "bool_meta"
    | "statistics"
    | "unspecified"
    | number;
  readonly quantizationBits?: number;
  readonly flags?: number;
  readonly shapeMin: number[];
  readonly shapeMax: number[];
  readonly hasBounds?: boolean;
  readonly valueMin?: number;
  readonly valueMax?: number;
}

export interface Contract {
  readonly contractId: string;
  readonly contractVersion: number;
  readonly schemaVersion?: number;
  readonly metadataNamespace?: string;
  readonly appMetadataBase64?: string;
  readonly inputs: ContractTensor[];
  readonly outputs: ContractTensor[];
}

export interface ContractError {
  readonly status: number;
  readonly layer: number;
  readonly code: number;
  readonly portIndex: number;
  readonly portName: string;
  readonly field: string;
  readonly message: string;
}

export interface ContractValidation {
  readonly valid: boolean;
  readonly status: number;
  readonly error: ContractError;
}

export interface ContractDigestResult {
  readonly status: number;
  readonly digest: string;
  readonly error: ContractError;
}

export interface ContractSerializeResult {
  readonly status: number;
  readonly text: string;
  readonly error: ContractError;
}

export interface ContractDeserializeResult {
  readonly status: number;
  readonly contract?: Contract;
  readonly error: ContractError;
}

export interface BoundValueInput {
  readonly portName: string;
  readonly present?: boolean;
  readonly layout?: ContractTensor["layout"];
  readonly tensor?: { readonly dims: number[]; readonly data: Float32Array };
}

export interface OperationInfo {
  readonly operationId: string;
  readonly operationVersion: number;
  readonly declaredCopies: number;
  readonly declaredAllocations: number;
  readonly flags: number;
}

export interface OperationDescription extends OperationInfo {
  readonly maxResourceEstimateBytes: number;
  readonly inputContract: Contract;
  readonly outputContract: Contract;
}

export interface OperationDescribeResult {
  readonly status: number;
  readonly error: ContractError;
  readonly description?: OperationDescription;
}

export interface OperationOutput extends Float32TensorOutput {
  readonly dtype: string;
  readonly rank: number;
  readonly dims: number[];
  readonly layout: string;
  readonly copies: number;
  readonly bytesAllocated: number;
  readonly estimatedBytes: number;
}

export interface OperationExecuteResult {
  readonly status: number;
  readonly error: ContractError;
  readonly output?: OperationOutput;
}

export interface InputProviderInfo {
  readonly providerId: string;
  readonly providerVersion: number;
  readonly outputContract: Contract;
}

export interface PredictorOpRef {
  readonly operationId: string;
  readonly operationVersion: number;
}

export interface PredictorSpec {
  readonly predictorId: string;
  readonly predictorVersion: number;
  readonly modelId: string;
  readonly modelVersion: number;
  readonly variant: string;
  readonly manifestDigest: string;
  readonly inputContract: Contract;
  readonly outputContract: Contract;
  readonly modelInputContract: Contract;
  readonly modelOutputContract: Contract;
  readonly providerId: string;
  readonly providerVersion: number;
  readonly preprocessOps?: PredictorOpRef[];
  readonly postprocessOps?: PredictorOpRef[];
  readonly requiredRuntimeId?: string;
  readonly requiredCapabilitySnapshotKey?: string;
}

export interface PredictorInfo {
  readonly predictorId: string;
  readonly predictorVersion: number;
  readonly flags: number;
}

export interface PredictorResolution {
  readonly predictorId: string;
  readonly predictorVersion: number;
  readonly modelId: string;
  readonly modelVersion: number;
  readonly variant: string;
  readonly manifestDigest: string;
  readonly artifactSha256: string;
  readonly artifactBytes: number;
  readonly modelState: number;
  readonly modelVerdict: number;
  readonly trusted: boolean;
  readonly trustMetadataDigest: string;
  readonly trustKeyId: string;
  readonly providerId: string;
  readonly providerVersion: number;
  readonly inputContractDigest: string;
  readonly outputContractDigest: string;
  readonly modelInputContractDigest: string;
  readonly modelOutputContractDigest: string;
  readonly preprocessOps: PredictorOpRef[];
  readonly postprocessOps: PredictorOpRef[];
  readonly resolutionDigest: string;
  readonly runtimeResolution: {
    readonly modelId: string;
    readonly version: number;
    readonly variant: string;
    readonly manifestDigest: string;
    readonly artifactSha256: string;
    readonly artifactBytes: number;
    readonly runtimeId: string;
    readonly runtimeVersion: string;
    readonly buildId: string;
    readonly snapshotKey: string;
    readonly state: number;
    readonly verdict: number;
    readonly reasons: number;
    readonly detail: string;
  };
}

export interface ContractStatusResult {
  readonly status: number;
  readonly error: ContractError;
}

export interface PredictorSpecStatusResult extends ContractStatusResult {
  readonly spec?: PredictorSpec;
}

export interface PredictorResolveResult extends ContractStatusResult {
  readonly resolution?: PredictorResolution;
}

export interface PredictorCreateResult extends ContractStatusResult {
  readonly predictor: number;
}

export interface PredictorSpecTextResult extends ContractStatusResult {
  readonly text: string;
}

function boundValuesWire(values: BoundValueInput[]): unknown[] {
  return values.map((value) => {
    if (value.present === false || !value.tensor) {
      return { portName: value.portName, present: false };
    }
    const wire = JSON.parse(encodeFloat32TensorWire({ dims: value.tensor.dims, data: value.tensor.data })) as {
      dtype: string;
      dims: number[];
      dataBase64: string;
    };
    return {
      portName: value.portName,
      present: true,
      layout: value.layout ?? "flat",
      tensor: wire,
    };
  });
}

export async function contractValidate(
  contract: Contract,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<ContractValidation> {
  return JSON.parse(await requireRuntimeNativeModule(native).contractValidate(JSON.stringify(contract))) as ContractValidation;
}

export async function contractDigest(
  contract: Contract,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<ContractDigestResult> {
  return JSON.parse(await requireRuntimeNativeModule(native).contractDigest(JSON.stringify(contract))) as ContractDigestResult;
}

export async function contractSerialize(
  contract: Contract,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<ContractSerializeResult> {
  return JSON.parse(await requireRuntimeNativeModule(native).contractSerialize(JSON.stringify(contract))) as ContractSerializeResult;
}

export async function contractDeserialize(
  text: string,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<ContractDeserializeResult> {
  return JSON.parse(await requireRuntimeNativeModule(native).contractDeserialize(text)) as ContractDeserializeResult;
}

export async function contractValidateRuntime(
  contract: Contract,
  capabilities: RuntimeCapabilities,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<ContractValidation> {
  return JSON.parse(
    await requireRuntimeNativeModule(native).contractValidateRuntime(
      JSON.stringify(contract),
      JSON.stringify(capabilities),
    ),
  ) as ContractValidation;
}

export async function contractValidateValues(
  contract: Contract,
  values: BoundValueInput[],
  options: { outputsMode?: boolean } = {},
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<ContractValidation> {
  return JSON.parse(
    await requireRuntimeNativeModule(native).contractValidateValues(
      JSON.stringify(contract),
      JSON.stringify(boundValuesWire(values)),
      options.outputsMode === true,
    ),
  ) as ContractValidation;
}

export async function operationList(
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<{ operations: OperationInfo[] }> {
  return JSON.parse(await requireRuntimeNativeModule(native).operationList()) as { operations: OperationInfo[] };
}

export async function operationDescribe(
  operationId: string,
  operationVersion: number,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<OperationDescribeResult> {
  return JSON.parse(
    await requireRuntimeNativeModule(native).operationDescribe(operationId, operationVersion),
  ) as OperationDescribeResult;
}

export async function operationExecute(
  operationId: string,
  operationVersion: number,
  inputs: BoundValueInput[],
  requiredOutputContract?: Contract,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<OperationExecuteResult> {
  const raw = JSON.parse(
    await requireRuntimeNativeModule(native).operationExecute(
      operationId,
      operationVersion,
      JSON.stringify(boundValuesWire(inputs)),
      requiredOutputContract ? JSON.stringify(requiredOutputContract) : null,
    ),
  ) as OperationExecuteResult & {
    output?: OperationOutput & { dataBase64?: string; byteLength?: number };
  };
  if (!raw.output) return { status: raw.status, error: raw.error };
  const { dataBase64, byteLength, ...meta } = raw.output;
  const data = dataBase64 ? decodeFloat32TensorWire(JSON.stringify({ dataBase64, byteLength: byteLength ?? 0 })).data : new Float32Array(0);
  return {
    status: raw.status,
    error: raw.error,
    output: { ...meta, data, byteLength: byteLength ?? 0 },
  };
}

/** Closeable owner of one named M8 predictor registry. */
export class EdgeFlowPredictorRegistry {
  private handleValue: number | null;
  private readonly native: NativeEdgeFlowRuntimeModule;

  constructor(native: NativeEdgeFlowRuntimeModule, handle: number) {
    this.native = native;
    this.handleValue = handle;
  }

  get isClosed(): boolean {
    return this.handleValue === null;
  }

  private handle(): number {
    if (this.handleValue === null) throw closedHandleError("predictor registry");
    return this.handleValue;
  }

  async registerProvider(provider: InputProviderInfo): Promise<ContractStatusResult> {
    return JSON.parse(
      await this.native.predictorRegistryRegisterProvider(this.handle(), JSON.stringify(provider)),
    ) as ContractStatusResult;
  }

  async registerSpec(spec: PredictorSpec): Promise<ContractStatusResult> {
    return JSON.parse(
      await this.native.predictorRegistryRegisterSpec(this.handle(), JSON.stringify(spec)),
    ) as ContractStatusResult;
  }

  async lookup(predictorId: string, predictorVersion: number): Promise<PredictorSpecStatusResult> {
    return JSON.parse(
      await this.native.predictorRegistryLookup(this.handle(), predictorId, predictorVersion),
    ) as PredictorSpecStatusResult;
  }

  async list(): Promise<{ predictors: PredictorInfo[] }> {
    return JSON.parse(await this.native.predictorRegistryList(this.handle())) as { predictors: PredictorInfo[] };
  }

  async resolve(options: {
    readonly predictorId: string;
    readonly predictorVersion: number;
    readonly modelRegistry: EdgeFlowModelRegistry;
    readonly capabilities?: RuntimeCapabilities;
    readonly trustVerdict?: TrustVerdictReport;
  }): Promise<PredictorResolveResult> {
    return JSON.parse(
      await this.native.predictorResolve(
        this.handle(),
        options.predictorId,
        options.predictorVersion,
        options.modelRegistry.handle,
        options.capabilities ? JSON.stringify(options.capabilities) : null,
        options.trustVerdict ? JSON.stringify(options.trustVerdict) : null,
      ),
    ) as PredictorResolveResult;
  }

  /** M0 factory handoff; returns the raw predictor token usable with EdgeFlowModule predict calls. */
  async createPredictor(
    engineToken: number,
    modelRegistry: EdgeFlowModelRegistry,
    resolution: PredictorResolution,
  ): Promise<PredictorCreateResult> {
    return JSON.parse(
      await this.native.predictorCreateFromResolution(
        engineToken,
        modelRegistry.handle,
        JSON.stringify(resolution),
      ),
    ) as PredictorCreateResult;
  }

  async close(): Promise<void> {
    const current = this.handleValue;
    if (current === null) return;
    this.handleValue = null;
    await this.native.predictorRegistryDestroy(current);
  }
}

export async function openPredictorRegistry(
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<EdgeFlowPredictorRegistry> {
  const module = requireRuntimeNativeModule(native);
  const raw = JSON.parse(await module.predictorRegistryCreate()) as
    | number
    | { readonly status: number; readonly error: ContractError; readonly registry: number };
  if (typeof raw === "number") {
    if (raw === 0) {
      throw new EdgeFlowError(EdgeFlowStatus.internalError, "internal_error", "predictor registry create returned no handle");
    }
    return new EdgeFlowPredictorRegistry(module, raw);
  }
  throw new EdgeFlowError(raw.status, "contract_error", raw.error?.message ?? "predictor registry create failed");
}

export async function predictorSpecSerialize(
  spec: PredictorSpec,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<PredictorSpecTextResult> {
  return JSON.parse(
    await requireRuntimeNativeModule(native).predictorSpecSerialize(JSON.stringify(spec)),
  ) as PredictorSpecTextResult;
}

export async function predictorSpecDeserialize(
  text: string,
  native?: NativeEdgeFlowRuntimeModule | null,
): Promise<PredictorSpecStatusResult> {
  return JSON.parse(
    await requireRuntimeNativeModule(native).predictorSpecDeserialize(text),
  ) as PredictorSpecStatusResult;
}
