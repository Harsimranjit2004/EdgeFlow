#!/usr/bin/env python3
"""M14-A07 — offline multi-page developer website generator.

Emits static HTML pages into developer-website/ with shared local CSS/JS,
zero external runtime dependencies, semantic headings, skip link, responsive
layout, client-side search/theme/copy enhancement, and verified/proposed
labels on every code sample. Run: python3 developer-website/build.py
"""
from __future__ import annotations
from html import escape
from pathlib import Path

ROOT = Path(__file__).resolve().parent
PAGES = [
    ("index.html", "Overview", "EdgeFlow SDK v2 — on-device ML orchestration for mobile apps.",
     "overview quickstart architecture ownership async models runtime errors streaming"),
    ("quickstart.html", "Quickstart", "Install, prepare and predict in a clean development build.",
     "quickstart install react native android ios cli development build"),
    ("theory-architecture.html", "Architecture Theory", "One native core, one ABI, thin language facades.",
     "theory architecture core abi facade policy boundary layering"),
    ("theory-abi-ownership.html", "ABI & Ownership", "Opaque handles, borrowed input, owned output, exactly-once release.",
     "theory abi ownership handles buffers release double release lifetime"),
    ("theory-async-threading.html", "Async & Threading", "Keep JS and UI threads responsive with caller-owned dispatching.",
     "theory async threading executors promises queues cancellation ui thread"),
    ("theory-model-identity.html", "Model Identity & Version Pins", "Exact model/version/variant/digest pins — never latest.",
     "theory model identity version variant manifest digest pins trust"),
    ("theory-runtime-capability.html", "Runtime Capability Truthfulness", "Tri-state capabilities; unknown is never supported.",
     "theory runtime capability snapshot stale unknown unsupported backend"),
    ("theory-errors-cancellation.html", "Errors & Cancellation", "Stable status codes, typed errors, bounded cancellation.",
     "theory errors cancellation status codes timeout retry breaker"),
    ("theory-streaming-observability.html", "Streaming & Observability", "Bounded packet rings, GAP/EOS provenance, privacy-safe telemetry.",
     "theory streaming observability telemetry packets gap eos rings tokens"),
    ("react-native.html", "React Native / Expo", "TypeScript facade for custom development builds.",
     "react native expo typescript npm promise turbomodule development build"),
    ("android-kotlin.html", "Android / Kotlin", "JVM facade over JNI with closeable wrappers and executors.",
     "android kotlin jni gradle aar executor lifecycle r8"),
    ("ios-swift.html", "iOS / Swift", "SwiftPM package over the static CEdgeFlow xcframework.",
     "ios swift xcframework swiftpm dispatch queue lifecycle main actor"),
    ("c-abi.html", "C ABI", "The stable v1 low-level boundary: 151 additive exports across M0–M10.",
     "c abi headers inventory status ownership model runtime session scheduler pipeline telemetry contract reliability stream"),
    ("cli.html", "CLI & Manifest Tooling", "Validate, inspect and digest canonical manifests with stable exit codes.",
     "cli manifest validate inspect digest sha256 integrity authenticity exit codes"),
    ("examples.html", "Examples", "Workflow examples for C, TypeScript, Kotlin and Swift with labels.",
     "examples c typescript kotlin swift predict run lifecycle model"),
    ("package.html", "Package & Discovery", "Pilot npm package identity, channel status and distribution blockers.", "package npm discovery publish pilot license snapshot release"),
    ("compatibility.html", "Compatibility & Release", "Support matrix, Unverified rows, package pins and rollback policy.",
     "compatibility release support matrix unverified device android ios react native"),
    ("troubleshooting.html", "Troubleshooting", "Typed failures, load errors, stale handles and platform fixes.",
     "troubleshooting errors load error expo go stale handle timeout device"),
    ("api-surface.html", "API Surface", "SDK v2 nouns, methods, status table and gated capability rows.",
     "api surface sdk version status codes methods capability report gated"),
]
C = {}

C["index.html"] = """
<section class="hero">
  <p class="eyebrow">EdgeFlow SDK v2 · M14</p>
  <h1>One native core. Thin typed facades. Honest evidence.</h1>
  <p class="lede">EdgeFlow orchestrates on-device ML on mobile over a stable additive C ABI (v1, 151 exports). M14 ships the SDK surface contract, Android/iOS/React Native facades, manifest CLI, release gates and this offline website — with device-only claims clearly marked <strong>Unverified</strong>.</p>
  <div class="hero-actions"><a class="btn primary" href="quickstart.html">Start the quickstart</a><a class="btn" href="theory-architecture.html">Read architecture theory</a></div>
</section>
<section>
  <h2>What is verified in this repository</h2>
  <div class="grid" id="feature-grid">
    <article class="card"><span class="badge verified">Verified host</span><h3>SDK surface parity</h3><p>Canonical <code>edgeflow.sdk.surface.v2</code> audits all 151 C exports across M0–M10 and checks status codes and capability rows in TypeScript, Kotlin and Swift.</p><a href="api-surface.html">Surface map →</a></article>
    <article class="card"><span class="badge verified">Verified host</span><h3>M0 workflow facades</h3><p>Engine → predictor → run → owned output with exactly-once close, typed errors and async dispatch tested on Android JVM, macOS Swift and Node.</p><a href="examples.html">Examples →</a></article>
    <article class="card"><span class="badge verified">Verified host</span><h3>Manifest CLI</h3><p><code>edgeflow-cli</code> reuses the core canonical manifest parser/digest. JSON schema v1, stable exit codes, integrity separated from authenticity.</p><a href="cli.html">CLI guide →</a></article>
    <article class="card"><span class="badge verified">Verified host</span><h3>Packaging &amp; gates</h3><p>iOS xcframework slices expose 151 C symbols; Android AAR packages native libs; npm tests pass. Device matrices stay Unverified.</p><a href="compatibility.html">Compatibility →</a></article>
    <article class="card"><span class="badge proposed">Proposed / gated</span><h3>M1–M10 language APIs</h3><p>Model, trust, runtime, session, scheduler, pipeline, telemetry, contract, reliability and stream C ABIs are shipped and gated host-side. Language facade methods stay <strong>gated</strong> until bound and device-verified.</p><a href="api-surface.html#capabilities">Capability rows →</a></article>
    <article class="card"><span class="badge unverified">Unverified</span><h3>Physical devices</h3><p>No physical Android or iOS device was attached for M14. Simulator/emulator and host tests are not device evidence.</p><a href="compatibility.html#matrix">Support matrix →</a></article>
  </div>
</section>
<section class="split">
  <div><h2>Why the C ABI is not the app API</h2><p>The C ABI is the stable low-level boundary (opaque tokens, caller-owned structs, no exceptions, no public C++). App developers should not mirror 151 functions one-for-one. The SDK v2 facade curates: <code>EdgeFlowEngine</code>, <code>EdgeFlowPredictor</code>, <code>EdgeFlowRun</code>, typed errors and diagnostics. Advanced domains are audited, reported as gated, and never advertised as callable until bound.</p><p><a href="theory-architecture.html">Read the boundary theory →</a></p></div>
  <div><h2>Start here</h2><ol class="path"><li><a href="quickstart.html">Quickstart</a> — clean development build setup</li><li><a href="theory-abi-ownership.html">ABI &amp; ownership</a> — handles, buffers, release rules</li><li><a href="theory-model-identity.html">Model identity</a> — exact pins, trust, versions</li><li><a href="cli.html">CLI</a> — inspect and validate manifests in CI</li><li><a href="compatibility.html">Compatibility</a> — what is verified vs unverified</li></ol></div>
</section>
"""

C["quickstart.html"] = """
<p class="lede">This quickstart uses only the verified M0 workflow exposed by the M14 facade v2. Everything else is marked <span class="badge proposed">Proposed</span> or <span class="badge unverified">Unverified</span>.</p>
<section>
<h2 id="install">1. Choose your target</h2>
<table><thead><tr><th>Target</th><th>Package</th><th>Build requirement</th><th>Evidence</th></tr></thead><tbody>
<tr><td>React Native / Expo</td><td><code>@harsimranjit/edgeflow-sdk</code> 2.0.0</td><td>Custom development build (Expo Go cannot load custom native modules)</td><td><span class="badge verified">Host tests 19/19</span></td></tr>
<tr><td>Android</td><td><code>dev.edgeflow.android</code> library</td><td>minSdk 26, JDK 17, Gradle 9.6</td><td><span class="badge verified">JVM tests</span> · <span class="badge unverified">Device</span></td></tr>
<tr><td>iOS</td><td>SwiftPM <code>EdgeFlow</code></td><td>iOS 16+, Xcode 27.3, static <code>CEdgeFlow.xcframework</code></td><td><span class="badge verified">Host 22/22</span> · <span class="badge unverified">Device</span></td></tr>
<tr><td>C</td><td><code>core/include/edgeflow/*.h</code></td><td>C11 / C++17, ABI v1</td><td><span class="badge verified">151/151</span></td></tr>
</tbody></table>
</section>
<section>
<h2 id="predict">2. Prepare and predict</h2>
<div class="sample"><div class="sample-head"><span class="badge verified">Verified — React Native host contract</span><button class="copy" type="button">Copy</button></div>
<pre><code>import { createEdgeFlow } from "@harsimranjit/edgeflow-sdk";

const edgeflow = createEdgeFlow();
if (!edgeflow.available) throw new Error(edgeflow.loadError ?? "unavailable");

const engine = await edgeflow.createEngine({ maxSessions: 4, storageRoot: "models" });
try {
  const predictor = await engine.createPredictor("tinycnn");
  try {
    await predictor.warm();
    const input = new Float32Array([1, 2, 3, 4]);
    const output = await predictor.predict(input); // copied Float32Array
    console.log(output);
  } finally {
    await predictor.close(); // exactly once; repeat close is a no-op
  }
} finally {
  await engine.close();
}</code></pre></div>
<p class="note">Standalone mobile packages register no ExecuTorch runtime in W7/M14 packages; <code>createPredictor</code> returns a typed <code>NOT_FOUND</code> error until a runtime is linked. Host tests cover the contract with scripted native modules and real C ABI host tests cover core status behavior.</p>
</section>
<section>
<h2 id="labels">3. Read the labels</h2>
<ul class="legend"><li><span class="badge verified">Verified</span> exercised by tests in this repository on host (JVM, Swift macOS, Node, C consumer).</li><li><span class="badge proposed">Proposed</span> planned or gated API; do not treat as copy/paste-ready.</li><li><span class="badge unverified">Unverified</span> requires physical device or provider evidence that was not available.</li></ul>
</section>
"""

C["theory-architecture.html"] = """
<section><p class="lede">EdgeFlow keeps one policy core and many thin transports. Facades translate values and lifecycle; they never implement a parallel registry, scheduler or fallback policy.</p>
<h2 id="layers">Layered architecture</h2>
<div class="diagram" role="img" aria-label="App layer, facade layer, C ABI v1, Core policy modules, Runtime adapters"><div class="layer">App code (TS / Kotlin / Swift)</div><div class="arrow">▼ typed calls, no C++</div><div class="layer">Facade layer — values, errors, async wrappers, handle lifetimes</div><div class="arrow">▼ opaque handles, bounded structs</div><div class="layer strong">C ABI v1 — 151 additive exports, C11/C++17 clean</div><div class="arrow">▼ ownership and policy</div><div class="layer">Core — M0 engine · M1 models · M2 trust · M3 runtime · M4 sessions · M5 scheduler · M6 pipeline · M7 telemetry · M8 contracts · M9 reliability · M10 streaming</div><div class="layer small">Private runtime adapters — ExecuTorch host slice / standalone mobile core</div></div>
</section>
<section><h2 id="rules">Non-negotiable rules</h2><ol><li><strong>The public headers are the product.</strong> No <code>core/src/</code> types or vendor types appear in them; no public C++ ABI.</li><li><strong>No exception crosses the ABI.</strong> Every export wraps in the error boundary; a success clears the last error.</li><li><strong>Handles are tokens, never pointers.</strong> Wrappers keep them private and close exactly once.</li><li><strong>Borrowed input, owned output.</strong> Caller bytes are borrowed for the call; outputs are copied into EdgeFlow-owned buffers released by one owner.</li><li><strong>Additive evolution.</strong> New fields go at the end with a struct version bump; a signature change is a soname change.</li></ol></section>
<section><h2 id="m14">Where M14 fits</h2><table><thead><tr><th>Layer</th><th>Version identity</th><th>Owner</th></tr></thead><tbody><tr><td>SDK surface / semantic facade</td><td><code>2.0.0</code> (<code>edgeflow.sdk.surface.v2</code>)</td><td>bindings + docs + release gate</td></tr><tr><td>C ABI</td><td>v1, 151 additive exports</td><td>core public headers + inventory check</td></tr><tr><td>Native runtime adapter</td><td>independent package/runtime pin (ExecuTorch 1.5.0 host)</td><td>adapter, private symbols</td></tr><tr><td>Model / contract / manifest schema</td><td>manifest v1, contract v1, etc.</td><td>core schemas</td></tr></tbody></table><p>The SDK version never silently retargets models or runtimes. Exact pins live in manifests and resolution records.</p></section>
<section><h2 id="gated">Gated capability exposure</h2><p>M1–M10 gates pass on host and their C exports are shipped, but the M14 language facades expose only the curated M0 workflow plus diagnostic constants in v2. Advanced language APIs are advertised as <code>gated</code> in the canonical capability report. This prevents an app from calling an untested binding or claiming device support without evidence.</p></section>
"""

C["theory-abi-ownership.html"] = """
<section><p class="lede">Ownership is the first thing to learn and the last thing to debug. The four rules below are enforced by core tests and mirrored by every wrapper.</p><h2 id="handles">Opaque handles</h2><ul><li>A handle (<code>ef_engine_t*</code>, <code>ef_predictor_t*</code>, <code>ef_run_t*</code>) is a map key in core — never a real object pointer and never dereferenced by a binding.</li><li>Each language wrapper owns one handle. <code>close()</code> releases it once and marks the wrapper closed locally.</li><li>Second <code>close()</code> is a no-op. Any call after close returns a local <code>INVALID_HANDLE</code> error without touching native code.</li><li>A handle from a different engine/process generation is rejected by core with a stable status, never undefined behavior.</li></ul></section>
<section><h2 id="buffers">Buffers and outputs</h2><table><thead><tr><th>Object</th><th>Owner before call</th><th>Owner after call</th><th>Release rule</th></tr></thead><tbody><tr><td>Input tensor bytes</td><td>Caller</td><td>Caller (borrowed)</td><td>Caller frees; core copies as needed</td></tr><tr><td>Prediction output <code>ef_buf_t*</code></td><td>Core returns new handle</td><td>Caller</td><td><code>ef_buf_release</code> exactly once</td></tr><tr><td>Copied JS <code>Float32Array</code> / Kotlin <code>FloatArray</code> / Swift <code>[Float]</code></td><td>Facade</td><td>App</td><td>GC/ARC; valid after predictor closes</td></tr><tr><td>Model lease</td><td>Registry</td><td>Caller lease token</td><td><code>ef_model_lease_release</code> exactly once</td></tr><tr><td>Stream payload token (M10)</td><td>Stream manager</td><td>Consumer after pop</td><td><code>ef_stream_packet_release</code> once; double release explicit</td></tr></tbody></table></section>
<section><h2 id="lifetime">Lifetime examples</h2><div class="sample"><div class="sample-head"><span class="badge verified">Verified — C ABI ownership test pattern</span></div><pre><code>ef_buf_t* out = NULL;
ef_status_t s = ef_predictor_predict(predictor, &amp;input_desc, &amp;out);
if (s == EF_OK) {
    const void* data = NULL;
    size_t size = 0;
    if (ef_buf_data(out, &amp;data, &amp;size) == EF_OK) {
        /* consume copied bytes; do not free data */
    }
    ef_buf_release(out); /* exactly one owner */
}</code></pre></div><div class="sample"><div class="sample-head"><span class="badge verified">Verified — Swift copied output survives predictor close</span></div><pre><code>let result = try predictor.predict(input: [1, 2, 3, 4]).get()
predictor.close()
// `result` is a Swift [Float] copy; closing the predictor does not invalidate it.</code></pre></div></section>
<section><h2 id="shutdown">Shutdown order</h2><ol><li>Stop issuing new work and cancel or wait owned runs.</li><li>Close runs, then predictors, then the engine (reverse creation order).</li><li>Release any retained buffers or stream payload tokens.</li><li>Do not retain handles past app teardown; closed wrappers must never be reused.</li></ol></section>
"""

C["theory-async-threading.html"] = """
<section><p class="lede">Long operations must never block the JS thread, Android main thread or iOS main actor. M14 facades do not create hidden schedulers; callers supply workers or use the async native method that returns a Promise.</p><h2 id="matrix">Async contract by language</h2><table><thead><tr><th>Language</th><th>Long operation dispatch</th><th>Result delivery</th><th>Cancellation</th></tr></thead><tbody><tr><td>React Native / TS</td><td>Native module worker; every method returns a Promise</td><td>Promise resolve/reject with copied values or typed errors</td><td><code>run.cancel()</code> where C ABI supports; timeout is a rejection</td></tr><tr><td>Android / Kotlin</td><td>Caller-supplied <code>Executor</code> work + callback executors</td><td>Callback on supplied executor</td><td><code>cancel()</code>; local closed checks</td></tr><tr><td>iOS / Swift</td><td>Caller-supplied <code>DispatchQueue</code> work + callback queue</td><td>Callback dispatched to callback queue</td><td><code>cancel()</code>; async wrapper never traps</td></tr><tr><td>C ABI</td><td>Caller thread or async run polling/wait</td><td>Caller polls/waits/release</td><td><code>ef_run_cancel</code>; unsupported native cancel stays explicit</td></tr></tbody></table></section>
<section><h2 id="example">Caller-owned dispatch</h2><div class="sample"><div class="sample-head"><span class="badge verified">Verified — Kotlin host test contract</span></div><pre><code>val work = Executors.newSingleThreadExecutor()
val callback = Executors.newSingleThreadExecutor()
engine.createPredictorAsync("tinycnn", work, callback) { result -&gt;
    when (result) {
        is EdgeFlowResult.Success -&gt; { /* use predictor on a worker, close in finally */ }
        is EdgeFlowResult.Failure -&gt; { /* typed error.status / statusName / message */ }
    }
}</code></pre></div><div class="sample"><div class="sample-head"><span class="badge verified">Verified — Swift async wrapper</span></div><pre><code>let work = DispatchQueue(label: "edgeflow.work")
let callback = DispatchQueue(label: "edgeflow.callback")
predictor.predictAsync(input: [1, 2], work: work, callback: callback) { result in
    // delivered on callback queue; no hidden scheduler inside EdgeFlow
}</code></pre></div></section>
<section><h2 id="races">Race rules</h2><ul><li>Closing a wrapper while a call is in flight is a last-error race; the C ABI rejects stale handles, and wrappers must not reuse closed handles.</li><li>Results already copied into Swift/Kotlin/JS values remain valid after close.</li><li>Run timeout returns <code>TIMEOUT</code> — it is a failure, never an empty success or a fake completed state.</li><li>Future M1–M10 language bindings must preserve the same worker rule; they are gated in SDK v2 until implemented and tested.</li></ul></section>
"""

C["theory-model-identity.html"] = """
<section><p class="lede">A model reference is an exact identity, not a name that resolves to “latest”. EdgeFlow separates model artifact, manifest, contract and predictor specification versions.</p><h2 id="identity">Identity fields (M1/M2/M8)</h2><table><thead><tr><th>Field</th><th>Meaning</th><th>Safety rule</th></tr></thead><tbody><tr><td><code>model_id</code>, <code>version</code>, <code>variant</code></td><td>Manifest identity dimensions</td><td>Exact pin; no fallback or silent retarget</td></tr><tr><td><code>manifest_digest</code></td><td>SHA-256 of canonical <code>edgeflow.model.manifest.v1</code> bytes</td><td>Trust verdict binds to this exact digest</td></tr><tr><td><code>artifact.sha256</code>, size, path</td><td>Content identity of installed file</td><td>Streaming integrity verification; mismatch is <code>EF_INTEGRITY</code></td></tr><tr><td><code>contract</code> version/digest</td><td>M8 typed boundary contract</td><td>Separate from model version; canonical text round-trip</td></tr><tr><td><code>predictor_id</code>, <code>predictor_version</code></td><td>M8 named predictor specification</td><td>Distinct from provider; exact dependency resolution digest</td></tr></tbody></table></section>
<section><h2 id="untrusted">Trust and integrity are different questions</h2><p>M2 answers <em>is this manifest signed by an app-pinned trusted root and fresh?</em> Integrity answers <em>do the bytes match the declared digest?</em> Neither implies the other. The CLI reports <code>authenticity=not_checked</code> and <code>integrity=unverified</code> until the corresponding work is actually run.</p><div class="sample"><div class="sample-head"><span class="badge verified">Verified — CLI output separates integrity and authenticity</span></div><pre><code>$ edgeflow-cli validate manifest --artifacts-dir dir --json
{
  "schema": "edgeflow.cli.v1",
  "manifest": "valid",
  "integrity": "manifest_and_artifacts_match",
  "authenticity": "not_checked",
  "runtime_compatibility": "unverified",
  "operator_inventory": "unknown"
}</code></pre></div></section>
<section><h2 id="pins">Version pinning checklist</h2><ul><li>Pin model id, version, variant and manifest digest together.</li><li>Pin runtime id/capability snapshot; never assume a backend exists because a device is new.</li><li>Record resolution digest for M8 predictors; no “latest” lookup after compile.</li><li>Keep manifest schemas versioned; unknown critical fields reject.</li></ul></section>
"""

C["theory-runtime-capability.html"] = """
<section><p class="lede">Runtime capability truthfulness: <strong>unknown is never supported</strong>. EdgeFlow uses tri-state capability facts and provenance-bearing snapshots.</p><h2 id="tristate">Tri-state facts</h2><table><thead><tr><th>State</th><th>Meaning</th><th>Compatibility result</th></tr></thead><tbody><tr><td><code>EF_CAPABILITY_SUPPORTED</code></td><td>Observed/confirmed supported</td><td>May pass compatibility with matching contract</td></tr><tr><td><code>EF_CAPABILITY_UNSUPPORTED</code></td><td>Confirmed unavailable</td><td>Rejected (<code>EF_NOT_SUPPORTED</code> class)</td></tr><tr><td><code>EF_CAPABILITY_UNKNOWN</code></td><td>Not probed or not exposed</td><td>Conservative rejection / probe-needed; distinct from unsupported</td></tr></tbody></table><p>The host adapter reports operator inventory unknown (probe-needed) rather than guessing. Public headers never contain ExecuTorch or vendor types.</p></section>
<section><h2 id="snapshot">Snapshots and staleness</h2><ul><li>Capability snapshots carry runtime version, configured/observed backend, precisions, ops, confidence and a canonical <code>snapshot_key</code>.</li><li>A snapshot stale against the current runtime/config fails closed with <code>EF_STALE</code>; no silent refresh with old decisions.</li><li>M8 validation checks runtime compatibility over a validated finalized snapshot without calling the adapter during preflight.</li><li>Resolved model/runtime pairs are exact pins; a changed capability snapshot changes the resolution digest.</li></ul></section>
<section><h2 id="degradation">Adaptation is explicit and bounded</h2><ol><li>M9 adaptive policy consumes provenance-bearing signals (thermal, latency, admission, memory) and proposes level changes at safe boundaries.</li><li>Unknown/stale/conflicting signals are conservative: no optimistic upshift or quality change.</li><li>Fallback ladders are declared and approved; hidden model or backend swaps are rejected by tests.</li><li>Circuit breakers are scoped and deterministic; cancellations and caller-invalid outcomes never poison shared health.</li></ol></section>
<section><h2 id="claims">What you may claim</h2><table><thead><tr><th>Claim</th><th>Evidence needed</th></tr></thead><tbody><tr><td>Host adapter capability snapshot</td><td>Host arm64 test + canonical snapshot key</td></tr><tr><td>Device backend/accelerator supported</td><td>Physical device probe + versioned evidence</td></tr><tr><td>Camera/native buffer zero-copy</td><td>Measured platform mapping/copy evidence; not claimed in M10/M14</td></tr></tbody></table></section>
"""

C["theory-errors-cancellation.html"] = """
<section><p class="lede">Every failure has a stable numeric status, canonical name and typed error object. Facades never convert failure to an empty success, and never leak private paths or model payloads in messages.</p><h2 id="status">Status codes (C ABI v1, 0–19)</h2><table><thead><tr><th>Code</th><th>Name</th><th>Typical meaning</th></tr></thead><tbody>
<tr><td>0</td><td>OK</td><td>Success; clears last error</td></tr><tr><td>1–11</td><td>INVALID_ARGUMENT … INTERNAL_ERROR</td><td>M0 core set: validation, handles, memory, state, timeout, runtime</td></tr>
<tr><td>12</td><td>CONFLICT</td><td>M1 duplicate/conflicting registration</td></tr><tr><td>13</td><td>PINNED</td><td>M1 le pinned against removal/eviction</td></tr><tr><td>14</td><td>INTEGRITY</td><td>M2 digest/size mismatch</td></tr><tr><td>15</td><td>STALE</td><td>M1/M2/M3 stale generation/epoch/snapshot</td></tr><tr><td>16</td><td>QUOTA</td><td>M1/M4/M5/M6/M9 bounded resource/attempt scope</td></tr><tr><td>17</td><td>UNTRUSTED</td><td>M2 trust verification failed</td></tr><tr><td>18</td><td>ARCHIVE_REJECTED</td><td>M2 hardened TAR rejection</td></tr><tr><td>19</td><td>BUSY</td><td>M4 session/lease concurrency bound</td></tr></tbody></table></section>
<section><h2 id="typed">Typed error mapping</h2><div class="sample"><div class="sample-head"><span class="badge verified">Verified — TypeScript / Kotlin / Swift contract</span></div><pre><code>// TypeScript
try { await facade.createEngine({ maxSessions: 1, storageRoot: "x" }); }
catch (e) { if (e instanceof EdgeFlowError) console.log(e.status, e.statusName, e.message); }

// Kotlin
when (val result = EdgeFlow.engine(4, "models")) {
    is EdgeFlowResult.Success -&gt; { /* use value */ }
    is EdgeFlowResult.Failure -&gt; println("${result.error.status} ${result.error.statusName}")
}

// Swift
switch EdgeFlow.engine(maxSessions: 4, storageRoot: "models") {
case .success(let engine): break
case .failure(let error): print(error.status, error.statusName, error.message)
}</code></pre></div><p>Local wrapper errors (closed handle, missing native module) use the same status codes and names as native errors. A native rejection payload is mapped to <code>EdgeFlowError</code>; an unknown payload becomes <code>INTERNAL_ERROR</code>, never a silent success.</p></section>
<section><h2 id="cancel">Cancellation and retries</h2><ul><li><code>run.cancel()</code> requests cancellation where C ABI semantics support it; queued cancellation is immediate, running cancellation is cooperative.</li><li>Waiting with a timeout is bounded; expiry returns <code>TIMEOUT</code>.</li><li>M9 retry decisions are bounded (attempts 1–8, deterministic capped backoff, deadline/budget guards) and never retry non-idempotent or fatal failures.</li><li>Cancellation never mutates unrelated shared state; stale callbacks are suppressed.</li><li>Call <code>close()</code> in <code>finally</code> blocks; a closed wrapper returns <code>INVALID_HANDLE</code> locally.</li></ul></section>
"""

C["theory-streaming-observability.html"] = """
<section><p class="lede">M10 streaming is a modality-neutral bounded data plane over M5/M6; M7 telemetry is one-way, closed-schema and disabled by default. Neither invents time or payloads.</p><h2 id="packets">Packet and clock provenance</h2><ul><li>Separate stream/source/edge/clock identities, generation, source sequence, source timestamp and clock.</li><li>Optional monotonic mapping records method, offset, uncertainty and age. Unmapped timestamps are flagged <code>TIMESTAMP_UNAVAILABLE</code> with <code>mapped=0</code>; nothing is fabricated.</li><li>Sequence gaps are preserved in GAP metadata (<code>gap_start_sequence</code>, <code>gap_count</code>); duplicates and out-of-order packets reject explicitly.</li><li>Each payload is an EdgeFlow-owned token (<code>payload_token</code>) — never an untracked raw pointer — released exactly once.</li></ul></section>
<section><h2 id="rings">Bounded rings and backpressure</h2><table><thead><tr><th>Policy</th><th>Full behavior</th><th>Counter</th></tr></thead><tbody><tr><td>latest-only</td><td>Evict oldest unconsumed; deliver newest with GAP</td><td><code>dropped_packets</code>, <code>dropped_bytes</code>, <code>gap_*</code></td></tr><tr><td>preserve-all/reject-new</td><td>Reject new packet explicitly</td><td><code>rejected_packets</code></td></tr><tr><td>block-if-allowed</td><td>Only when producer is declared allowed to block; otherwise config rejected</td><td>bounded wait / state error</td></tr></tbody></table><p>Item and byte capacity include slot overhead; high-water marks and ownership counters are bounded. Processor poll drives a compiled M6 plan through the M5 scheduler with no per-stream worker pool.</p></section>
<section><h2 id="telemetry">Observability boundaries</h2><ul><li>Closed schema v1 with fixed event/reason codes and typed fixed fields only; no raw inputs, outputs, tensors, prompts, embeddings, paths or user identifiers.</li><li>Disabled by default with early-return hooks; bounded ring overwrite-oldest with explicit drop/overflow/sampling counters.</li><li>Pull export only — no callbacks into inference owners, no network calls, no blocking decisions.</li><li>Histograms report p50/p95 upper bounds only with ≥20 samples and provenance labels; small samples warn explicitly.</li></ul></section>
<section><h2 id="example">Stream usage example</h2><div class="sample"><div class="sample-head"><span class="badge proposed">Proposed — M10 language facade gated; C ABI verified host-side</span></div><pre><code>// M10 C ABI is shipped and host-tested; language SDK facade binding is gated.
// Never call stream methods from a platform camera callback while holding UI locks.
// See core/include/edgeflow/ef_stream.h and the M10 gate evidence.</code></pre></div></section>
"""

C["react-native.html"] = """
<section><p class="lede"><code>@harsimranjit/edgeflow-sdk</code> 2.0.0 is a typed async-only facade over the approved C ABI. It is transport and typing only; all policy remains in core.</p><h2 id="what">What is in the package</h2><table><thead><tr><th>Path</th><th>Role</th></tr></thead><tbody><tr><td><code>src/types.ts</code></td><td>Status codes 0–19, <code>EdgeFlowError</code>, <code>TensorSpec</code>, <code>RunState</code>, native module contract, SDK capability types</td></tr><tr><td><code>src/native.ts</code></td><td>Default TurboModule/NativeModule lookup; returns null outside RN / in Expo Go</td></tr><tr><td><code>src/index.ts</code></td><td><code>createEdgeFlow</code>, engine/predictor/run classes, <code>SDK_VERSION</code>, <code>CAPABILITY_REPORT</code></td></tr><tr><td><code>test/edgeflow.test.ts</code></td><td>19 host tests over a scripted native module</td></tr></tbody></table></section>
<section><h2 id="usage">Usage (verified M0 workflow)</h2><div class="sample"><div class="sample-head"><span class="badge verified">Verified — host contract tests</span></div><pre><code>import { createEdgeFlow, EdgeFlowError, CAPABILITY_REPORT } from "@harsimranjit/edgeflow-sdk";

const edgeflow = createEdgeFlow();
if (!edgeflow.available) {
  console.warn(edgeflow.loadError); // Expo Go or missing custom dev build
} else {
  console.log(edgeflow.sdkInfo); // { sdkVersion: "2.0.0", abiVersion: 1, ... }
  console.log(edgeflow.capabilityReport()); // 11 rows; M1-M10 gated
  const engine = await edgeflow.createEngine({ maxSessions: 4, storageRoot: "models" });
  try {
    const predictor = await engine.createPredictor("tinycnn");
    try {
      await predictor.warm();
      const output = await predictor.predict(new Float32Array([1, 2]));
      void output; // copied Float32Array
    } finally { await predictor.close(); }
  } finally { await engine.close(); }
}</code></pre></div></section>
<section><h2 id="expo">Expo and development builds</h2><ul><li>Expo Go cannot load arbitrary custom native modules. Use a custom development build / prebuild with the EdgeFlow native module.</li><li>The native module contract is async-only: every method returns a Promise, and long work runs on a native worker.</li><li>New Architecture / TurboModule shape is <strong>proposed</strong> until the native module target is generated for a development build; legacy <code>NativeModules</code> bridge is selectable later.</li><li>No development build was produced or device-run in this environment — <span class="badge unverified">Unverified</span>.</li></ul></section>
<section><h2 id="lifecycle">Lifecycle &amp; events</h2><ol><li>Wrap every predictor/run in <code>try/finally</code> with <code>await close()</code>.</li><li>Repeated close is a no-op; calls on a closed wrapper reject locally with <code>invalid_handle</code>.</li><li>Unmount/hot-reload must close all handles; do not retain hidden handles in hooks.</li><li>Events in SDK v2 are pull-based diagnostics; no callback subscription surface is shipped.</li></ol></section>
"""

C["android-kotlin.html"] = """
<section><p class="lede">The Android library packages the standalone EdgeFlow core + JNI bridge and a thin Kotlin facade. No ExecuTorch or C++ types cross into app code.</p><h2 id="package">Package layout</h2><table><thead><tr><th>Path</th><th>Role</th></tr></thead><tbody><tr><td><code>bindings/android/edgeflow/src/main/java/dev/edgeflow/android/EdgeFlow.kt</code></td><td>Public facade: status codes, typed results, engine/predictor/run wrappers, SDK v2 constants &amp; capability report</td></tr><tr><td><code>NativeBinding.kt</code></td><td>Internal JNI declarations; fakeable bridge for JVM tests</td></tr><tr><td><code>src/main/cpp/edgeflow_jni.cpp</code></td><td>Thin JNI transport mapping only approved <code>ef_*</code> functions</td></tr><tr><td><code>build-native.sh</code></td><td>Builds core + JNI with Android NDK for arm64-v8a / x86_64</td></tr><tr><td><code>EdgeFlowFacadeTest.kt</code>, <code>EdgeFlowSdkTest.kt</code></td><td>JVM unit tests (fake bridge) incl. M14 surface parity</td></tr></tbody></table></section>
<section><h2 id="usage">Usage (verified M0 workflow)</h2><div class="sample"><div class="sample-head"><span class="badge verified">Verified — Android JVM host tests</span></div><pre><code>when (val engineResult = EdgeFlow.engine(maxSessions = 4, storageRoot = "models")) {
    is EdgeFlowResult.Success -&gt; {
        val engine = engineResult.value
        try {
            val predictorResult = engine.createPredictor("tinycnn")
            if (predictorResult is EdgeFlowResult.Success) {
                val predictor = predictorResult.value
                try {
                    predictor.warm()
                    val output = predictor.predict(floatArrayOf(1f, 2f))
                } finally { predictor.close() }
            }
        } finally { engine.close() }
    }
    is EdgeFlowResult.Failure -&gt; println(engineResult.error.statusName)
}

// Async: supply executors; never call predict on the Android main thread.
engine.createPredictorAsync("tinycnn", work, callback) { result -&gt; /* callback executor */ }</code></pre></div></section>
<section><h2 id="toolchain">Toolchain and constraints</h2><ul><li>minSdk 26, compileSdk 36, JDK 17, Gradle 9.6.0, AGP 9.5.1, NDK 27.1.12297006.</li><li>Supported packaged ABIs: arm64-v8a and x86_64; 32-bit ABIs are not packaged or verified.</li><li>R8/consumer rules preserve JNI method names; see <code>consumer-rules.pro</code>.</li><li>Minification, dependency conflicts and native library load failure must be tested in a clean consumer app; native load failure maps to <code>NOT_SUPPORTED</code> with an actionable message.</li><li>File I/O and model loading run on caller-supplied worker executors.</li></ul><p><span class="badge unverified">Unverified</span> Physical Android device, thermal/memory, real runtime model inference; emulator runs from W8 are not M14 device evidence.</p></section>
"""

C["ios-swift.html"] = """
<section><p class="lede">The Swift package exposes typed values, closeable wrappers and async dispatch over the static <code>CEdgeFlow.xcframework</code>. No C++ or vendor types appear in Swift.</p><h2 id="package">Package layout</h2><table><thead><tr><th>Path</th><th>Role</th></tr></thead><tbody><tr><td><code>Sources/EdgeFlow/EdgeFlow.swift</code></td><td>Facade, status constants 0–19, <code>EdgeFlowSdk</code>, typed errors/results</td></tr><tr><td><code>Tests/EdgeFlowTests/</code></td><td>22 host tests incl. real C ABI status strings and M14 surface parity</td></tr><tr><td><code>Artifacts/CEdgeFlow.xcframework</code></td><td>Generated macOS arm64, iOS simulator arm64, iOS device arm64 static frameworks (151 <code>ef_*</code> symbols)</td></tr><tr><td><code>build-frameworks.sh</code></td><td>Reproducible standalone-core framework builder</td></tr></tbody></table></section>
<section><h2 id="usage">Usage (verified M0 workflow)</h2><div class="sample"><div class="sample-head"><span class="badge verified">Verified — Swift host tests</span></div><pre><code>switch EdgeFlow.engine(maxSessions: 4, storageRoot: "models") {
case .failure(let error):
    print(error.statusName, error.message)
case .success(let engine):
    defer { engine.close() }
    if case .success(let predictor) = engine.createPredictor(modelName: "tinycnn") {
        defer { predictor.close() }
        _ = predictor.warm()
        let result = predictor.predict(input: [1, 2])
        if case .success(let output) = result { print(output) } // copied [Float]
    }
}

// Async wrapper uses caller-supplied DispatchQueues.
predictor.predictAsync(input: [1, 2], work: workQueue, callback: callbackQueue) { result in
    // callbackQueue delivery; no hidden scheduler in EdgeFlow
}</code></pre></div></section>
<section><h2 id="platform">Lifecycle &amp; packaging notes</h2><ul><li>Minimum iOS 16 / macOS 13; Xcode 27.3, Swift 6.4.4 (Swift 5 language mode).</li><li>Outputs are copied into Swift arrays before <code>ef_buf_release</code>; closing a predictor does not invalidate a returned result.</li><li>Explicit <code>close()</code> is primary; deinit fallback releases once if the caller forgets.</li><li>No raw native pointers escape to Swift; handles are opaque <code>OpaquePointer</code> values kept private by wrappers.</li><li>Simulator and device evidence must be reported separately; no simulator-as-device claim.</li></ul><p><span class="badge unverified">Unverified</span> Physical iPhone run, real ExecuTorch runtime in package, backend/accelerator claims, and device performance; M14 host tests exercise contract and real C ABI status strings only.</p></section>
"""

C["c-abi.html"] = """
<section><p class="lede">The C ABI is the product boundary: C11 and C++17 clean public headers, 151 additive exports across M0–M10, ABI v1 unchanged. Language facades call only approved exports and never expose internal or vendor types.</p><h2 id="headers">Public headers and domains</h2><table><thead><tr><th>Header</th><th>Milestone</th><th>Exports</th><th>App-facing status</th></tr></thead><tbody>
<tr><td><code>ef_core.h</code>, <code>ef_engine.h</code>, <code>ef_predictor.h</code>, <code>ef_run.h</code>, <code>ef_buf.h</code></td><td>M0</td><td>21</td><td><span class="badge verified">Facade v2 verified</span></td></tr>
<tr><td><code>ef_model.h</code></td><td>M1</td><td>26</td><td><span class="badge proposed">Gated in language facade</span></td></tr>
<tr><td><code>ef_trust.h</code> (+ signed import)</td><td>M2</td><td>10</td><td><span class="badge proposed">Gated</span></td></tr>
<tr><td><code>ef_runtime.h</code></td><td>M3</td><td>6</td><td><span class="badge proposed">Gated</span></td></tr>
<tr><td><code>ef_session.h</code></td><td>M4</td><td>16</td><td><span class="badge proposed">Gated</span></td></tr>
<tr><td><code>ef_scheduler.h</code></td><td>M5</td><td>9</td><td><span class="badge proposed">Gated</span></td></tr>
<tr><td><code>ef_pipeline.h</code></td><td>M6</td><td>4</td><td><span class="badge proposed">Gated</span></td></tr>
<tr><td><code>ef_telemetry.h</code></td><td>M7</td><td>9</td><td><span class="badge proposed">Gated</span></td></tr>
<tr><td><code>ef_contract.h</code></td><td>M8</td><td>20</td><td><span class="badge proposed">Gated</span></td></tr>
<tr><td><code>ef_reliability.h</code></td><td>M9</td><td>12</td><td><span class="badge proposed">Gated</span></td></tr>
<tr><td><code>ef_stream.h</code></td><td>M10</td><td>18</td><td><span class="badge proposed">Gated</span></td></tr>
</tbody></table><p>Inventory check: <code>python3 scripts/check_public_abi.py</code> → 151 approved functions match headers.</p></section>
<section><h2 id="example">Minimal C consumer</h2><div class="sample"><div class="sample-head"><span class="badge verified">Verified — clean C consumer compile/run in M14 gate</span></div><pre><code>#include &lt;edgeflow/edgeflow.h&gt;
#include &lt;stdio.h&gt;

int main(void) {
    printf("abi=%u version=%s busy=%s\n", ef_abi_version(), ef_version(),
           ef_status_string(EF_BUSY));
    ef_engine_t* engine = NULL;
    ef_engine_config_t cfg = {0};
    cfg.struct_size = sizeof cfg;
    cfg.struct_version = EF_ENGINE_CONFIG_VERSION;
    cfg.max_sessions = 2;
    cfg.storage_root = "models";
    if (ef_engine_create(&amp;cfg, &amp;engine) != EF_OK) {
        fprintf(stderr, "%s\n", ef_last_error_message());
        return 1;
    }
    ef_engine_destroy(engine);
    return 0;
}</code></pre></div></section>
<section><h2 id="rules">Rules for native callers</h2><ul><li>Initialize <code>struct_size</code> and <code>struct_version</code> on every versioned struct.</li><li>Handles are tokens; never dereference them. Destroy/release exactly once.</li><li>Inputs are borrowed for the call; outputs are EdgeFlow-owned and released by the caller.</li><li>Every export clears the last error on success; check the returned status, not stale messages.</li><li>No exception crosses the ABI; no public C++ ABI or vendor types.</li></ul></section>
"""

C["cli.html"] = """
<section><p class="lede"><code>edgeflow-cli</code> is a host tool that reuses core's canonical manifest parser and SHA-256 implementation. It never installs, downloads or executes models by default.</p><h2 id="commands">Commands</h2><table><thead><tr><th>Command</th><th>Purpose</th><th>Side effects</th></tr></thead><tbody><tr><td><code>validate &lt;manifest&gt; [--artifacts-dir DIR]</code></td><td>Strict canonical manifest validation; optional artifact size/SHA-256 verification</td><td>Read-only</td></tr><tr><td><code>inspect &lt;manifest&gt;</code></td><td>Structured manifest report (model id, version, variant, digest, ops, artifacts)</td><td>Read-only</td></tr><tr><td><code>digest &lt;manifest&gt;</code></td><td>Canonical manifest digest (SHA-256 of canonical bytes)</td><td>Read-only</td></tr></tbody></table><p>Flags: <code>--json</code> emits stable schema <code>edgeflow.cli.v1</code>; <code>--require-installable</code> exits 5 for multi-artifact manifests (M1 install supports single artifact).</p></section>
<section><h2 id="exit">Stable exit codes</h2><table><thead><tr><th>Code</th><th>Meaning</th></tr></thead><tbody><tr><td>0</td><td>Command succeeded; unverified facts are reported honestly (integrity/authenticity/runtime compatibility may remain unverified/unknown)</td></tr><tr><td>2</td><td>Usage error</td></tr><tr><td>3</td><td>Manifest invalid (non-canonical, malformed, unknown critical key, bounds)</td></tr><tr><td>4</td><td>Artifact unreadable or size/SHA-256 mismatch</td></tr><tr><td>5</td><td>Unsupported multi-artifact install (<code>--require-installable</code>)</td></tr><tr><td>6</td><td>I/O error reading manifest</td></tr></tbody></table></section>
<section><h2 id="example">Machine output example</h2><div class="sample"><div class="sample-head"><span class="badge verified">Verified — M14 CLI fixture test</span></div><pre><code>$ ./build/edgeflow_cli validate tests/fixtures/m14/valid.manifest \\
    --artifacts-dir tests/fixtures/m14 --json
{
  "schema": "edgeflow.cli.v1",
  "manifest": "valid",
  "model_id": "m14.tinycnn",
  "manifest_digest": "0910641bf72688745500b9bb08a54eff78c551ac44e2d608ee2930717ea496d8",
  "integrity": "manifest_and_artifacts_match",
  "authenticity": "not_checked",
  "publisher_trust": "not_checked",
  "runtime_compatibility": "unverified",
  "operator_inventory": "unknown",
  "install_support": "supported_single_artifact"
}</code></pre></div><p>Integrity and authenticity are separate fields. Hash agreement never claims publisher authenticity; unknown operator inventory never prints “compatible”.</p></section>
<section><h2 id="ci">CI usage</h2><div class="sample"><div class="sample-head"><span class="badge verified">Verified — exit-code handling pattern</span></div><pre><code>set -e
./build/edgeflow_cli validate model.manifest --artifacts-dir artifacts --json &gt; report.json
# exit 0: valid (check integrity/runtime fields before promoting)
# exit 3/4/5: fail the job; do not parse a success from partial output
</code></pre></div></section>
"""

C["examples.html"] = """
<section><p class="lede">Copy-ready examples exist only for the verified M0 workflow. Advanced domain snippets are marked proposed and must not be treated as final language API.</p><h2 id="ts">TypeScript — predict via run with timeout</h2><div class="sample"><div class="sample-head"><span class="badge verified">Verified — host contract tests</span></div><pre><code>const predictor = await engine.createPredictor("tinycnn");
const run = await predictor.submit(new Float32Array([1.5, 2.25]));
try {
  await run.wait(5_000);          // timeout → typed TIMEOUT rejection
  const output = await run.result(); // copied Float32Array
  console.log(output.length);
} finally {
  await run.close(); // exactly once; repeated close no-op
}</code></pre></div></section>
<section><h2 id="kotlin">Kotlin — worker dispatch and owned output</h2><div class="sample"><div class="sample-head"><span class="badge verified">Verified — Android JVM tests</span></div><pre><code>val work = Executors.newSingleThreadExecutor()
work.execute {
    val result = predictor.predict(floatArrayOf(1f, 2f))
    if (result is EdgeFlowResult.Success) {
        val output: FloatArray = result.value // copied before native buffer released
        println(output.size)
    }
}</code></pre></div></section>
<section><h2 id="swift">Swift — result survives predictor close</h2><div class="sample"><div class="sample-head"><span class="badge verified">Verified — Swift host tests</span></div><pre><code>let output: [Float]
switch predictor.predict(input: [1, 2, 3, 4]) {
case .success(let values): output = values
case .failure(let error): throw error
}
predictor.close()
// output is a Swift copy; still valid after predictor.close()</code></pre></div></section>
<section><h2 id="c">C — engine lifecycle and error message</h2><div class="sample"><div class="sample-head"><span class="badge verified">Verified — clean C consumer</span></div><pre><code>ef_engine_t* engine = NULL;
ef_status_t st = ef_engine_create(&amp;cfg, &amp;engine);
if (st != EF_OK) {
    fprintf(stderr, "engine create failed: %s (%s)\n",
            ef_status_string(st), ef_last_error_message());
}</code></pre></div></section>
<section><h2 id="models">Advanced model/trust/pipeline/stream examples</h2><div class="sample"><div class="sample-head"><span class="badge proposed">Proposed — native C ABI shipped, language facade gated</span></div><pre><code>// Not a copy/paste-ready app facade. See docs/curriculum/m1..m10 and
// core/include/edgeflow/*.h for verified C ABI contracts and tests.
// Language binding exposure is reported as gated in SDK v2 capability rows.</code></pre></div><p>See <a href="api-surface.html">API Surface</a> for the exact M0 workflow methods and gated domains. The C ABI remains available to native integrators with the ownership rules in <a href="theory-abi-ownership.html">ABI &amp; Ownership</a>.</p></section>
"""


C["package.html"] = """
<section><p class="lede">Public discovery and distribution status for the EdgeFlow SDK v2 host-verified pilot. Nothing on this page means “published” unless the channel status explicitly says so.</p><h2 id="npm">npm package (published pilot)</h2><table><thead><tr><th>Property</th><th>Value</th><th>Status</th></tr></thead><tbody><tr><td>Package name</td><td><code>@harsimranjit/edgeflow-sdk</code></td><td><span class="badge verified">Published — @harsimranjit scope</span></td></tr><tr><td>Version</td><td><code>2.0.0</code> (SDK surface v2; C ABI remains v1)</td><td><span class="badge verified">Built and audited locally</span></td></tr><tr><td>License</td><td><code>MIT</code> — repository LICENSE added (Copyright 2026 Harsimranjit Singh)</td><td><span class="badge verified">Owner-approved MIT</span></td></tr><tr><td>Registry publication</td><td><a href="https://www.npmjs.com/package/@harsimranjit/edgeflow-sdk">npmjs.com/package/@harsimranjit/edgeflow-sdk</a> v2.0.0 (verified clean install)</td><td><span class="badge verified">Published on npm</span></td></tr><tr><td>Tarball contents</td><td>README, package.json, <code>dist/src/*.js</code>, <code>dist/src/*.d.ts</code> only</td><td><span class="badge verified">Host audited</span></td></tr><tr><td>Publish workflow</td><td><code>.github/workflows/publish-npm.yml</code> (manual confirmation + protected environment + provenance)</td><td><span class="badge proposed">Prepared for future versions; trusted publisher not yet configured</span></td></tr></tbody></table></section>
<section><h2 id="channels">Channel inventory</h2><table><thead><tr><th>Channel</th><th>Artifact</th><th>Status</th></tr></thead><tbody><tr><td>GitHub Pages docs</td><td>Static 19-page site built by <code>python3 developer-website/build.py</code></td><td><span class="badge proposed">Workflow prepared; deployment not enabled</span></td></tr><tr><td>GitHub Release</td><td><code>sdk-v2.0.0</code> tag notes + checksums + npm tarball + source archive</td><td><span class="badge proposed">Workflow prepared; tag/release not created</span></td></tr><tr><td>Android Maven/AAR</td><td><code>dev.edgeflow.android</code> local AAR only</td><td><span class="badge unverified">Device gates incomplete — do not publish</span></td></tr><tr><td>iOS SwiftPM/CocoaPods</td><td>Local xcframework + SwiftPM package only</td><td><span class="badge unverified">Device gates incomplete — do not publish</span></td></tr></tbody></table></section>
<section><h2 id="install">Install preview (proposed)</h2><div class="sample"><div class="sample-head"><span class="badge verified">Published — @harsimranjit/edgeflow-sdk@2.0.0 (pilot)</span><button class="copy" type="button">Copy</button></div>
<pre><code># Published pilot package:
npm install @harsimranjit/edgeflow-sdk@2.0.0

# Local pilot verification before publication:
cd bindings/react-native &amp;&amp; npm ci &amp;&amp; npm test</code></pre></div></section>
<section><h2 id="missing">Missing device and release checks</h2><ul><li>Physical Android and iOS device runs (M14/M10 device rows remain <strong>Unverified</strong>).</li><li>Expo custom development build / React Native native module target and M14 simulator/emulator runs.</li><li>R8/minification device validation, registry publication and clean remote consumer resolution.</li><li>Manual browser and screen-reader review of this website (automated static checks only).</li><li>trusted-publisher configuration for future workflow publishes (first manual publish approved with security key); protected approval variables/environments for workflows.</li><li>M1–M10 language facade methods remain gated; zero-copy, M11–M13 and Flutter/Unity/Python targets are out of scope.</li></ul><p>See <a href="../docs/releases/README.md">release docs</a> in the repository (not served on this site) and <a href="compatibility.html">Compatibility &amp; Release</a>.</p></section>
"""

C["compatibility.html"] = """
<section><p class="lede">Support means “exercised with evidence in this repository.” Host, simulator/emulator and physical-device rows are never conflated.</p><h2 id="matrix">M14 support matrix</h2><table><thead><tr><th>Target</th><th>Package / version</th><th>Host evidence</th><th>Device evidence</th><th>Status</th></tr></thead><tbody>
<tr><td>SDK surface / type parity</td><td><code>surface.v2</code>, SDK <code>2.0.0</code></td><td><span class="badge verified">151/151 audit; parity checker</span></td><td>n/a</td><td>Verified host</td></tr>
<tr><td>C ABI</td><td>v1, 151 exports</td><td><span class="badge verified">inventory + full ctest</span></td><td>n/a</td><td>Verified host</td></tr>
<tr><td>React Native / TS</td><td><code>@harsimranjit/edgeflow-sdk</code> 2.0.0</td><td><span class="badge verified">19/19 host tests</span></td><td><span class="badge unverified">None</span></td><td>Host verified</td></tr>
<tr><td>Android / Kotlin</td><td><code>dev.edgeflow.android</code></td><td><span class="badge verified">JVM unit tests (fake bridge)</span></td><td><span class="badge unverified">No physical device</span></td><td>Host verified</td></tr>
<tr><td>iOS / Swift</td><td>SwiftPM <code>EdgeFlow</code> 2.0.0</td><td><span class="badge verified">22/22 macOS host tests; 151-symbol xcframework slices</span></td><td><span class="badge unverified">No physical device</span></td><td>Host verified</td></tr>
<tr><td>CLI</td><td><code>edgeflow.cli.v1</code></td><td><span class="badge verified">fixtures + core parser parity</span></td><td>n/a</td><td>Verified host</td></tr>
<tr><td>M1–M10 language APIs</td><td>SDK v2 gated rows</td><td>C ABI gates pass host</td><td>n/a</td><td><span class="badge proposed">Gated / not exposed</span></td></tr>
<tr><td>Physical Android / iOS devices</td><td>—</td><td>n/a</td><td><span class="badge unverified">Not executed</span></td><td>Unverified</td></tr>
</tbody></table></section>
<section><h2 id="pins">Version pins</h2><table><thead><tr><th>Component</th><th>Pin</th></tr></thead><tbody><tr><td>SDK / facade</td><td>2.0.0, <code>edgeflow.sdk.surface.v2</code></td></tr><tr><td>C ABI</td><td>v1, 151 additive exports, unchanged frozen M0 set</td></tr><tr><td>Android toolchain</td><td>Gradle 9.6.0 · AGP 9.5.1 · JDK 17 · NDK 27.1.12297006 · minSdk 26 · compileSdk 36</td></tr><tr><td>iOS toolchain</td><td>Xcode 27.3 · Swift 6.4.4 (Swift 5 mode) · iOS 16 deployment · SwiftPM 5.9 manifest</td></tr><tr><td>RN / TS</td><td>Node 25.8.2 · TypeScript 6.0.3 · <code>@types/node</code> 26.6.12 · peer <code>react-native &gt;= 0.76</code></td></tr><tr><td>Host runtime</td><td>macOS 26 arm64; ExecuTorch host checkout commit <code>985c1cec</code>, version 1.5.0 (host slice only)</td></tr></tbody></table></section>
<section><h2 id="release">Release &amp; rollback policy</h2><ul><li>SDK semver is independent of C ABI v1, schema versions and native runtime package version; all are listed in <code>bindings/release/sdk-manifest.json</code>.</li><li>Additive-only within SDK v2; deprecations need a minor cycle and docs update before removal.</li><li>Known-bad/yanked versions are recorded with reason and replacement; rollback means re-installing the previous exact package version and keeping manifests/runtime pins unchanged.</li><li>Any missing slice, ABI/symbol mismatch, checksum mismatch, or unsupported combination fails that matrix row clearly — never silently omit native functionality.</li><li>Release blocker: any claim of device support without physical-device evidence, false compatibility statement, UI-thread blocking, or type parity drift.</li></ul></section>
"""

C["troubleshooting.html"] = """
<section><p class="lede">Start with the typed error: status code, canonical status name, message. Never swallow failures into empty results.</p><h2 id="common">Common failures</h2><table><thead><tr><th>Symptom</th><th>Cause</th><th>Fix</th></tr></thead><tbody>
<tr><td><code>NOT_SUPPORTED</code> from <code>createEdgeFlow()</code></td><td>Running in Expo Go or missing native module / ABI binary</td><td>Create a custom development build; verify package native libs for ABI (arm64-v8a / x86_64)</td></tr>
<tr><td><code>INVALID_HANDLE</code> “engine/predictor/run is closed”</td><td>Wrapper closed, double use after close</td><td>Do not reuse closed wrappers; close exactly once in reverse order</td></tr>
<tr><td><code>NOT_FOUND</code> on <code>createPredictor</code></td><td>Standalone mobile core has no runtime registered / model not installed</td><td>Link a runtime adapter and install a trusted model; host adapter is not a device runtime claim</td></tr>
<tr><td><code>TIMEOUT</code> from <code>run.wait</code></td><td>Bounded wait expired or cancellation requested</td><td>Treat as failure, cancel/release run, retry only bounded idempotent operations via M9 policy</td></tr>
<tr><td>CLI exit 3</td><td>Manifest malformed, non-canonical ordering, unknown critical key</td><td>Regenerate the canonical manifest with core; keep <code>opt.*</code> extensions out of canonical bytes</td></tr>
<tr><td>CLI exit 4</td><td>Artifact size or SHA-256 mismatch</td><td>Re-export/re-file the artifact; do not bypass integrity</td></tr>
<tr><td>CLI exit 5</td><td>Multi-artifact manifest with <code>--require-installable</code></td><td>M1 supports single-artifact install; split or adjust manifest</td></tr>
<tr><td>Framework module missing <code>edgeflow/ef_model.h</code></td><td>Old xcframework headers/mixed include roots</td><td>Rebuild xcframework with current headers via <code>bindings/ios/build-frameworks.sh</code></td></tr>
</tbody></table></section>
<section><h2 id="typed">Typed error example</h2><div class="sample"><div class="sample-head"><span class="badge verified">Verified — contract behavior</span></div><pre><code>// Always branch on the typed status; success clears core last-error.
try {
  const out = await predictor.predict(input);
  void out;
} catch (error) {
  if (error instanceof EdgeFlowError) {
    console.error(error.status, error.statusName, error.message);
  }
}</code></pre></div></section>
<section><h2 id="support">When to collect diagnostics</h2><ol><li>Record SDK version, C ABI version, platform/ABI, package checksum and runtime pin (never secrets/model payloads).</li><li>Capture CLI JSON report with schema <code>edgeflow.cli.v1</code>.</li><li>For stream/reliability issues, capture bounded IDs/reason codes and counters; never capture raw frames or inputs.</li><li>If a claim depends on physical hardware, mark it Unverified until device evidence exists.</li></ol></section>
"""

C["api-surface.html"] = """
<section><p class="lede">The canonical surface is <code>bindings/contract/public-surface.v2.json</code> (<code>edgeflow.sdk.surface.v2</code>, SDK <code>2.0.0</code>). It audits every C export and defines the curated facade.</p><h2 id="nouns">Public nouns</h2><table><thead><tr><th>Noun</th><th>Role</th><th>Exposed in v2</th></tr></thead><tbody><tr><td><code>EdgeFlow</code> / facade</td><td>Entry point, version, load state, engine creation, sdkInfo, capabilityReport</td><td><span class="badge verified">Verified</span></td></tr><tr><td><code>EdgeFlowEngine</code></td><td>Lifecycle owner; creates predictors</td><td><span class="badge verified">Verified</span></td></tr><tr><td><code>EdgeFlowPredictor</code></td><td>Specs, warm, predict, submit</td><td><span class="badge verified">Verified</span></td></tr><tr><td><code>EdgeFlowRun</code></td><td>Async execution poll/wait/cancel/result/release</td><td><span class="badge verified">Verified</span></td></tr><tr><td><code>EdgeFlowError</code>, <code>EdgeFlowResult</code></td><td>Typed status mapping (0–19)</td><td><span class="badge verified">Verified</span></td></tr><tr><td><code>SdkInfo</code>, <code>SdkCapability</code></td><td>Version pins and capability rows</td><td><span class="badge verified">Verified</span></td></tr><tr><td>Model/Trust/Runtime/Session/Scheduler/Pipeline/Telemetry/Contract/Reliability/Stream</td><td>Advanced C ABI domains</td><td><span class="badge proposed">Gated</span></td></tr></tbody></table></section>
<section><h2 id="methods">Facade methods and C mappings</h2><table><thead><tr><th>Facade method family</th><th>C export mapping</th><th>Tests</th></tr></thead><tbody><tr><td>abiVersion / version / loadError</td><td><code>ef_abi_version</code>, <code>ef_version</code>, loader state</td><td>TS/Kotlin/Swift host</td></tr><tr><td>createEngine / engine.close</td><td><code>ef_engine_create</code>, <code>ef_engine_destroy</code></td><td>all three facades</td></tr><tr><td>createPredictor / warm / specs</td><td><code>ef_predictor_create</code>, <code>ef_predictor_warm</code>, <code>ef_predictor_input_spec</code>, <code>ef_predictor_output_spec</code></td><td>all three + Swift C ABI</td></tr><tr><td>predict</td><td><code>ef_predictor_predict</code> + <code>ef_buf_data</code>/<code>ef_buf_release</code></td><td>all three</td></tr><tr><td>submit / run.*</td><td><code>ef_predictor_submit</code>, <code>ef_run_poll</code>, <code>ef_run_wait</code>, <code>ef_run_cancel</code>, <code>ef_run_result</code>, <code>ef_run_release</code></td><td>all three</td></tr><tr><td>sdkVersion / capabilityReport</td><td>canonical surface constants (no hidden policy)</td><td>M14 SDK tests</td></tr></tbody></table></section>
<section><h2 id="capabilities">Capability rows (11 domains)</h2><table><thead><tr><th>Domain</th><th>Milestone</th><th>C ABI</th><th>Language binding</th><th>Status</th></tr></thead><tbody>
<tr><td>core</td><td>M0</td><td>verified</td><td>verified</td><td><span class="badge verified">verified</span></td></tr>
<tr><td>models</td><td>M1</td><td>verified</td><td>gated</td><td><span class="badge proposed">gated</span></td></tr>
<tr><td>trust</td><td>M2</td><td>verified</td><td>gated</td><td><span class="badge proposed">gated</span></td></tr>
<tr><td>runtime</td><td>M3</td><td>verified</td><td>gated</td><td><span class="badge proposed">gated</span></td></tr>
<tr><td>sessions</td><td>M4</td><td>verified</td><td>gated</td><td><span class="badge proposed">gated</span></td></tr>
<tr><td>scheduler</td><td>M5</td><td>verified</td><td>gated</td><td><span class="badge proposed">gated</span></td></tr>
<tr><td>pipeline</td><td>M6</td><td>verified</td><td>gated</td><td><span class="badge proposed">gated</span></td></tr>
<tr><td>telemetry</td><td>M7</td><td>verified</td><td>gated</td><td><span class="badge proposed">gated</span></td></tr>
<tr><td>contracts_predictor</td><td>M8</td><td>verified</td><td>gated</td><td><span class="badge proposed">gated</span></td></tr>
<tr><td>reliability</td><td>M9</td><td>verified</td><td>gated</td><td><span class="badge proposed">gated</span></td></tr>
<tr><td>streaming</td><td>M10</td><td>verified</td><td>gated</td><td><span class="badge proposed">gated</span></td></tr>
</tbody></table></section>
<section><h2 id="status">Status code table</h2><div class="sample"><div class="sample-head"><span class="badge verified">Verified — parity across all three facades and C enum</span></div><pre><code>0 OK · 1 INVALID_ARGUMENT · 2 INVALID_HANDLE · 3 OUT_OF_MEMORY · 4 NOT_FOUND
5 NOT_SUPPORTED · 6 INVALID_STATE · 7 RESOURCE_EXHAUSTED · 8 CANCELLED · 9 TIMEOUT
10 RUNTIME_ERROR · 11 INTERNAL_ERROR · 12 CONFLICT · 13 PINNED · 14 INTEGRITY
15 STALE · 16 QUOTA · 17 UNTRUSTED · 18 ARCHIVE_REJECTED · 19 BUSY</code></pre></div><p>Language naming maps to canonical codes: TypeScript camelCase keys in <code>EdgeFlowStatus</code> and snake_case names via <code>statusNameFor</code>; Kotlin <code>EdgeFlowStatus.*</code>; Swift <code>EdgeFlowStatus.*</code>.</p></section>
<section><h2 id="semver">Facade evolution</h2><ul><li>SDK 2.0.0 is additive-only within v2. C ABI remains v1 unchanged.</li><li>Deferred/gated domains must stay absent from callable APIs until bound and tested; unknown/unverified rows stay visible.</li><li>No raw pointers, no public C++ ABI, no duplicate core policy in facades.</li></ul></section>
"""

BASE_URL = "https://harsimranjit2004.github.io/EdgeFlow/"

def render(filename: str, title: str, lede: str, keywords: str, body: str) -> str:
    if "<h1" not in body:
        body = f'<h1>{escape(title)}</h1>\n{body}'
    import re as _re
    def _add_copy(match):
        head = match.group(0)
        if "class=\"copy\"" in head:
            return head
        return head.replace("</div>", '<button class="copy" type="button">Copy</button></div>', 1)
    body = _re.sub(r'<div class="sample-head">.*?</div>', _add_copy, body, flags=_re.S)
    nav = []
    for fname, label, _, _ in PAGES:
        cur = ' aria-current="page"' if fname == filename else ""
        nav.append(f'<a href="{fname}"{cur}>{escape(label)}</a>')
    nav_html = "\n".join(nav)
    return f"""<!doctype html>
<html lang="en" data-theme="dark">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="description" content="{escape(lede)}">
<meta name="keywords" content="{escape(keywords)}">
<meta property="og:title" content="{escape(title)} — EdgeFlow SDK v2">
<meta property="og:description" content="{escape(lede)}">
<meta property="og:type" content="website">
<meta property="og:url" content="{escape(BASE_URL)}{filename}">
<meta name="theme-color" content="#0e1116">
<link rel="canonical" href="{escape(BASE_URL)}{filename}">
<title>{escape(title)} — EdgeFlow SDK v2</title>
<link rel="stylesheet" href="assets/site.css">
</head>
<body>
<a class="skip-link" href="#main">Skip to content</a>
<header class="site-header">
  <div class="brand"><a href="index.html"><span class="logo" aria-hidden="true">EF</span> EdgeFlow SDK <span class="ver">v2.0.0</span></a></div>
  <button id="theme-toggle" type="button" aria-label="Toggle color theme">Theme</button>
</header>
<div class="layout">
  <nav class="sidebar" aria-label="Site navigation">
    <label class="search-label" for="site-search">Filter pages</label>
    <input id="site-search" type="search" placeholder="Search docs…" autocomplete="off">
    <div class="nav-links" id="nav-links">
{nav_html}
    </div>
    <p class="nav-note">Offline docs · no external runtime · <span class="badge verified">Verified</span> / <span class="badge proposed">Proposed</span> / <span class="badge unverified">Unverified</span></p>
  </nav>
  <main id="main" class="content" tabindex="-1">
    <p class="crumbs"><a href="index.html">Docs</a> / {escape(title)}</p>
    <div class="pilot-banner" role="note"><strong>Host-verified SDK v2 pilot</strong> — not a universal mobile release. Missing device checks: physical Android/iOS device runs, Expo custom development build / React Native native module, M14 simulator/emulator runs, R8/minification device validation, real ExecuTorch mobile runtime, manual browser/screen-reader review. M1–M10 language facade methods are gated.</div>
{body}
    <footer class="site-footer"><p>EdgeFlow SDK v2 pilot · C ABI v1 (151 exports) · package <code>@harsimranjit/edgeflow-sdk</code> proposed and not yet published. Physical-device rows are Unverified. No secrets, raw model inputs or outputs belong in docs or evidence. <a href="package.html">Package &amp; discovery</a></p></footer>
  </main>
</div>
<script src="assets/site.js" defer></script>
</body>
</html>
"""

def main() -> None:
    for filename, title, lede, keywords in PAGES:
        body = C[filename]
        html = render(filename, title, lede, keywords, body)
        (ROOT / filename).write_text(html)
    urls = "".join(f"  <url><loc>{BASE_URL}{f}</loc></url>\n" for f, *_ in PAGES)
    (ROOT / "sitemap.xml").write_text(f'<?xml version="1.0" encoding="UTF-8"?>\n<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n{urls}</urlset>\n')
    (ROOT / "robots.txt").write_text(f"User-agent: *\nAllow: /\nSitemap: {BASE_URL}sitemap.xml\n")
    (ROOT / ".nojekyll").write_text("")
    print(f"wrote {len(PAGES)} pages + sitemap/robots/.nojekyll to {ROOT}")

if __name__ == "__main__":
    main()
