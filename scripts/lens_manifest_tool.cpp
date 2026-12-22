// Small host helper used by scripts/generate_lens_trust_asset.py.
//
// Links the real EdgeFlow core so the canonical manifest digest / signed payload and
// the M2 trust verification match on-device behaviour exactly.
//
//   lens_manifest_tool payload <manifest.json> <publisherId> <metadataVersion> <rollbackEpoch> <issuedAt> <expiresAt>
//   lens_manifest_tool verify  <signed.json> <rootKeys.json> <nowUnix> <storageRoot>
#include "EdgeFlowBridge.h"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

using namespace edgeflow::rnbridge;

static std::string readFile(const char* path) {
  std::ifstream in(path);
  if (!in) throw std::runtime_error(std::string("cannot open ") + path);
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

int main(int argc, char** argv) {
  try {
    if (argc < 2) throw std::runtime_error("usage: lens_manifest_tool payload|verify ...");
    const std::string mode = argv[1];
    if (mode == "payload") {
      if (argc < 8) throw std::runtime_error("payload needs 6 arguments");
      const Json manifestJson = Json::parse(readFile(argv[2]));
      ParsedManifest manifest(manifestJson);
      char digest[EF_MODEL_DIGEST_HEX + 1] = {0};
      ef_status_t st = ef_model_manifest_digest(manifest.get(), digest, sizeof digest);
      if (st != EF_OK) throw std::runtime_error(std::string("manifest digest failed: ") + ef_status_string(st));
      ef_signed_manifest_t envelope;
      std::memset(&envelope, 0, sizeof envelope);
      envelope.struct_size = sizeof envelope;
      envelope.struct_version = EF_TRUST_SIGNED_MANIFEST_VERSION;
      envelope.manifest = manifest.get();
      copyFixed(envelope.publisher_id, sizeof envelope.publisher_id, argv[3]);
      envelope.metadata_version = std::strtoull(argv[4], nullptr, 10);
      envelope.rollback_epoch = std::strtoull(argv[5], nullptr, 10);
      envelope.issued_at_unix = std::strtoll(argv[6], nullptr, 10);
      envelope.expires_at_unix = std::strtoll(argv[7], nullptr, 10);
      ef_trust_signature_t signature;
      std::memset(&signature, 0, sizeof signature);
      signature.struct_size = sizeof signature;
      signature.struct_version = EF_TRUST_SIGNATURE_VERSION;
      signature.algorithm = "ed25519";
      copyFixed(signature.key_id, sizeof signature.key_id, "lens-dev-1");
      envelope.signatures = &signature;
      envelope.signature_count = 1;
      char payload[8192];
      size_t needed = 0;
      st = ef_trust_signed_payload(&envelope, payload, sizeof payload, &needed);
      if (st != EF_OK) throw std::runtime_error(std::string("signed payload failed: ") + ef_status_string(st));
      Json out = Json::object();
      out.set("manifestDigest", Json(digest));
      out.set("payloadBase64", Json(toBase64(reinterpret_cast<const uint8_t*>(payload), needed)));
      std::cout << out.dump() << "\n";
      return 0;
    }
    if (mode == "verify") {
      if (argc < 6) throw std::runtime_error("verify needs 4 arguments");
      const Json signedJson = Json::parse(readFile(argv[2]));
      const Json keysJson = Json::parse(readFile(argv[3]));
      const int64_t nowUnix = std::strtoll(argv[4], nullptr, 10);
      ParsedSignedManifest signedManifest(signedJson);
      ParsedTrustKeys keys(keysJson);
      ef_trust_store_config_t config;
      std::memset(&config, 0, sizeof config);
      config.struct_size = sizeof config;
      config.struct_version = EF_TRUST_STORE_CONFIG_VERSION;
      config.storage_root = argv[5];
      config.keys = keys.data();
      config.key_count = keys.count();
      config.min_signatures = 1;
      ef_trust_store_t* store = nullptr;
      ef_status_t st = ef_trust_store_create(&config, &store);
      if (st != EF_OK) throw std::runtime_error(std::string("trust store create failed: ") + ef_status_string(st));
      ef_trust_verdict_report_t report;
      std::memset(&report, 0, sizeof report);
      report.struct_size = sizeof report;
      report.struct_version = EF_TRUST_VERDICT_VERSION;
      st = ef_trust_verify_manifest(store, signedManifest.get(), nowUnix, &report);
      ef_trust_store_destroy(store);
      if (st != EF_OK) throw std::runtime_error(std::string("verify failed: ") + ef_status_string(st));
      std::cout << trustVerdictJson(report).dump() << "\n";
      return 0;
    }
    throw std::runtime_error("unknown mode");
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }
}
