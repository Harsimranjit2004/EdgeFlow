/**
 * Host-side scripted implementation of the async-only NativeEdgeFlowModule
 * contract for the deterministic SDK v2 reference demo. This is NOT shipped in
 * the SDK and is NOT a device runtime: real apps call createEdgeFlow() with no
 * argument inside an Expo custom development build / React Native native module.
 */
export const RunState = { queued: 0, running: 1, completed: 2, failed: 3, cancelled: 4 };

export class MockNativeModule {
  constructor() {
    this.abiVersion = 1;
    this.version = "0.1.0-demo-mock";
    this.engineStatus = 0;
    this.predictorStatus = 0;
    this.warmStatus = 0;
    this.specStatus = 0;
    this.predictStatus = 0;
    this.submitStatus = 0;
    this.pollStatus = 0;
    this.pollState = RunState.running;
    this.waitStatus = 0;
    this.cancelStatus = 0;
    this.resultStatus = 0;
    this.lastError = "";
    this.prediction = 6.5;
    this.calls = {
      createEngine: 0, destroyEngine: 0, createPredictor: 0, warmPredictor: 0,
      predictorSpec: 0, predict: 0, submit: 0, pollRun: 0, waitRun: 0,
      cancelRun: 0, runResult: 0, releaseRun: 0, destroyPredictor: 0,
    };
    this.inputSpecPayload = { dtype: 1, rank: 2, shape: [1, 2], dataSize: 8 };
    this.outputSpecPayload = { dtype: 1, rank: 1, shape: [1], dataSize: 4 };
  }

  _rejectIf(status) {
    if (status !== 0) {
      throw { code: status, statusName: status === 17 ? "untrusted" : undefined, message: this.lastError };
    }
  }

  getConstants() { return { abiVersion: this.abiVersion, version: this.version }; }
  async createEngine() { this.calls.createEngine++; this._rejectIf(this.engineStatus); return 0x100; }
  async destroyEngine() { this.calls.destroyEngine++; }
  async createPredictor() { this.calls.createPredictor++; this._rejectIf(this.predictorStatus); return 0x200; }
  async warmPredictor() { this.calls.warmPredictor++; this._rejectIf(this.warmStatus); }
  async predictorSpec(_handle, isInput) {
    this.calls.predictorSpec++;
    this._rejectIf(this.specStatus);
    return isInput ? { ...this.inputSpecPayload } : { ...this.outputSpecPayload };
  }
  async predict() { this.calls.predict++; this._rejectIf(this.predictStatus); return new Float32Array([this.prediction]); }
  async submit() { this.calls.submit++; this._rejectIf(this.submitStatus); return 0x300; }
  async pollRun() { this.calls.pollRun++; this._rejectIf(this.pollStatus); return this.pollState; }
  async waitRun() { this.calls.waitRun++; this._rejectIf(this.waitStatus); }
  async cancelRun() { this.calls.cancelRun++; this._rejectIf(this.cancelStatus); }
  async runResult() { this.calls.runResult++; this._rejectIf(this.resultStatus); return new Float32Array([this.prediction]); }
  async releaseRun() { this.calls.releaseRun++; }
  async destroyPredictor() { this.calls.destroyPredictor++; }
}
