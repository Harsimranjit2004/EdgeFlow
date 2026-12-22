import http from "node:http";
import fs from "node:fs";
import path from "node:path";
import crypto from "node:crypto";
import { fileURLToPath } from "node:url";
const root = path.dirname(fileURLToPath(import.meta.url));
const modelsDir = path.join(root, "models");
const sha = (f) => crypto.createHash("sha256").update(fs.readFileSync(f)).digest("hex");
const stat = (id) => { const f = path.join(modelsDir, `${id}.pte`); return fs.existsSync(f) ? { size: fs.statSync(f).size, sha256: sha(f) } : null; };
const mk = (id, meta) => { const s = stat(id); return s ? { modelId: `org.edgeflow.${id}`, version: "1.0.0", status: "available", artifactSize: s.size, sha256: s.sha256, downloadUrl: `/v1/models/${id}/download`, format: "executorch.pte", ...meta } : { modelId: `org.edgeflow.${id}`, version: "1.0.0", status: "export_required", downloadUrl: null, format: "executorch.pte", ...meta }; };
const lic = (spdx, name) => ({ spdx, name });
const rt = { minOs: "17.0", runtime: "executortch-1.5.0", supportedBackends: ["cpu"] };
const base = { quantization: "float32", runtimeRequirements: rt, backendCompatibility: ["cpu"], dependencies: [] };
const catalog = [
  mk("facemesh", { ...base, displayName: "Face Mesh", description: "468-point face landmarks for AR filters", task: "face_landmarks", input: { dtype: "float32", shape: [1, 3, 192, 192], layout: "NCHW", colorOrder: "RGB", normalization: "[0,1]", dimensions: [192, 192] }, output: { dtype: "float32", shape: [1, 1405], layout: "468*(x,y,z)+presence" }, license: lic("Apache-2.0", "Google MediaPipe weights; PyTorch port Apache-2.0") }),
  mk("tinycnn", { ...base, displayName: "TinyCNN smoke model", description: "Small synthetic 10-class classifier for SDK smoke checks", task: "scene_classification", input: { dtype: "float32", shape: [1, 3, 32, 32], layout: "NCHW", dimensions: [32, 32] }, output: { dtype: "float32", shape: [1, 10] }, license: lic("MIT", "EdgeFlow synthetic fixture") }),
  mk("deeplabv3_mobilenet_v3", { ...base, displayName: "DeepLabV3 Background", description: "Person/background segmentation quality baseline", task: "person_segmentation", input: { dtype: "float32", shape: [1, 3, 520, 520], layout: "NCHW", dimensions: [520, 520] }, output: { dtype: "float32", shape: [1, 21, 520, 520] }, license: lic("BSD-3-Clause", "torchvision DeepLabV3 MobileNetV3-Large") }),
  mk("lraspp_mobilenet_v3", { ...base, displayName: "LRASPP Background Lite", description: "Faster live-blur segmentation candidate (export pending)", task: "person_segmentation", input: { dtype: "float32", shape: [1, 3, 520, 520], layout: "NCHW", dimensions: [520, 520] }, output: { dtype: "float32", shape: [1, 21, 520, 520] }, license: lic("BSD-3-Clause", "torchvision LRASPP MobileNetV3-Large") }),
  mk("ssdlite320_mobilenet_v3", { ...base, displayName: "SSDLite Detector", description: "COCO object/person detection (export pending)", task: "object_detection", input: { dtype: "float32", shape: [1, 3, 320, 320], layout: "NCHW", dimensions: [320, 320] }, output: { dtype: "float32", shape: "boxes,scores,labels" }, license: lic("BSD-3-Clause", "torchvision SSDLite320 MobileNetV3-Large") }),
  mk("mobilenet_v3_small", { ...base, displayName: "MobileNetV3 Scene Small", description: "Lightweight scene classifier (export pending)", task: "scene_classification", input: { dtype: "float32", shape: [1, 3, 224, 224], layout: "NCHW", dimensions: [224, 224] }, output: { dtype: "float32", shape: [1, 1000] }, license: lic("BSD-3-Clause", "torchvision MobileNetV3-Small") }),
];
const workflows = [
  { id: "face-ar", name: "AR Face Filters", steps: ["facemesh"], status: "available" },
  { id: "portrait-blur", name: "Portrait Background", steps: ["facemesh", "lraspp_mobilenet_v3"], status: "platform_native_or_export_required" },
  { id: "smart-capture", name: "Smart Capture", steps: ["facemesh", "ssdlite320_mobilenet_v3", "mobilenet_v3_small"], status: "export_required" },
];
const send = (res, code, body) => { res.writeHead(code, { "Content-Type": "application/json" }); res.end(JSON.stringify(body, null, 2)); };
http.createServer((req, res) => {
  const u = new URL(req.url, "http://localhost");
  if (req.method !== "GET") return send(res, 405, { error: "method_not_allowed" });
  if (u.pathname === "/v1/health") return send(res, 200, { status: "ok", service: "edgeflow-lens-mock-catalog", models: catalog.length });
  if (u.pathname === "/v1/models") return send(res, 200, { models: catalog });
  if (u.pathname === "/v1/workflows") return send(res, 200, { workflows });
  let m = u.pathname.match(/^\/v1\/models\/([a-z0-9_]+)$/);
  if (m) { const x = catalog.find((c) => c.modelId === `org.edgeflow.${m[1]}`); return x ? send(res, 200, x) : send(res, 404, { error: "not_found" }); }
  m = u.pathname.match(/^\/v1\/models\/([a-z0-9_]+)\/download$/);
  if (m) { const f = path.join(modelsDir, `${m[1]}.pte`); if (!fs.existsSync(f)) return send(res, 404, { error: "artifact_not_exported" }); const data = fs.readFileSync(f); res.writeHead(200, { "Content-Type": "application/octet-stream", "Content-Length": data.length, "X-Model-SHA256": sha(f) }); return res.end(data); }
  return send(res, 404, { error: "not_found" });
}).listen(Number(process.env.PORT || 8787), "127.0.0.1", () => console.log("mock catalog on http://127.0.0.1:8787"));
