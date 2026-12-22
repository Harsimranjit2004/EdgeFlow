// M14-A06 — EdgeFlow CLI and manifest tooling (reuses core canonical manifest
// parser/digest and SHA-256 implementation; no parallel manifest source of truth,
// no download/install/run side effects, no hash-as-authenticity claim).
#include "model/model_manifest.h"
#include "model/sha256.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {
using edgeflow::model::ManifestData;

struct Options {
    std::string command;
    std::string manifest;
    std::string artifacts_dir;
    bool json = false;
    bool require_installable = false;
};

const char* kSchema = "edgeflow.cli.v1";

void usage() {
    std::fprintf(stderr,
        "edgeflow-cli (M14, schema edgeflow.cli.v1)\n"
        "usage: edgeflow-cli <validate|inspect|digest> <manifest-file> [options]\n"
        "  --artifacts-dir DIR   verify declared artifact size/sha256 relative to DIR\n"
        "  --require-installable exit 5 if manifest declares multiple artifacts (M1 limit)\n"
        "  --json                stable machine-readable output (schema %s)\n"
        "exit codes: 0 ok/unverified facts reported; 2 usage; 3 invalid manifest; 4 artifact size/digest mismatch; 5 unsupported multi-artifact install; 6 I/O error\n", kSchema);
}

std::string json_escape(const std::string& text) {
    std::string out;
    for (char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            default: if (static_cast<unsigned char>(c) < 0x20) out += '?'; else out += c;
        }
    }
    return out;
}

bool read_file(const std::string& path, std::string* out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    *out = ss.str();
    return true;
}

std::string artifact_path(const std::string& base, const std::string& rel) {
    if (base.empty()) return rel;
    if (base.back() == '/') return base + rel;
    return base + "/" + rel;
}

struct Report {
    bool valid = false;
    bool artifacts_checked = false;
    bool artifacts_ok = true;
    std::string error;
    std::string digest;
    ManifestData data;
    std::vector<std::string> artifact_errors;
};
}  // namespace

int main(int argc, char** argv) {
    Options opt;
    std::vector<std::string> positional;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--json") opt.json = true;
        else if (arg == "--require-installable") opt.require_installable = true;
        else if (arg == "--artifacts-dir") {
            if (i + 1 >= argc) { usage(); return 2; }
            opt.artifacts_dir = argv[++i];
        } else if (arg == "--help" || arg == "-h") { usage(); return 0; }
        else if (!arg.empty() && arg[0] == '-') {
            std::fprintf(stderr, "unknown option: %s\n", arg.c_str()); usage(); return 2;
        } else positional.push_back(arg);
    }
    if (positional.size() != 2) { usage(); return 2; }
    opt.command = positional[0];
    opt.manifest = positional[1];
    if (opt.command != "validate" && opt.command != "inspect" && opt.command != "digest") {
        usage(); return 2;
    }
    std::string bytes;
    if (!read_file(opt.manifest, &bytes)) {
        if (opt.json) {
            std::printf("{\"schema\":\"%s\",\"command\":\"%s\",\"ok\":false,\"exit_code\":6,"
                        "\"error\":\"cannot read manifest file\"}\n",
                        kSchema, opt.command.c_str());
        } else {
            std::fprintf(stderr, "error[io]: cannot read manifest file\n");
        }
        return 6;
    }
    Report report;
    std::string parse_error;
    ef_status_t status = edgeflow::model::parse_canonical_manifest(bytes, &report.data, &parse_error);
    if (status != EF_OK) {
        const int code = 3;
        if (opt.json) {
            std::printf("{\"schema\":\"%s\",\"command\":\"%s\",\"ok\":false,\"exit_code\":%d,"
                        "\"error\":\"%s\",\"integrity\":\"unverified\",\"authenticity\":\"not_checked\","
                        "\"runtime_compatibility\":\"unverified\",\"operator_inventory\":\"unknown\"}\n",
                        kSchema, opt.command.c_str(), code, json_escape(parse_error).c_str());
        } else {
            std::printf("manifest=invalid\nerror=%s\nintegrity=unverified\nauthenticity=not_checked\n"
                        "runtime_compatibility=unverified\noperator_inventory=unknown\n",
                        parse_error.c_str());
        }
        return code;
    }
    report.valid = true;
    report.digest = report.data.digest;
    report.artifacts_checked = !opt.artifacts_dir.empty();
    if (report.artifacts_checked) {
        for (const auto& a : report.data.artifacts) {
            const std::string path = artifact_path(opt.artifacts_dir, a.path);
            std::string actual_hash;
            std::uint64_t actual_size = 0;
            if (!edgeflow::model::sha256_file(path, &actual_hash, &actual_size)) {
                report.artifacts_ok = false;
                report.artifact_errors.push_back("artifact unreadable: " + a.path);
                continue;
            }
            if (actual_size != a.size_bytes) {
                report.artifacts_ok = false;
                report.artifact_errors.push_back("artifact size mismatch: " + a.path);
            } else if (actual_hash != a.sha256) {
                report.artifacts_ok = false;
                report.artifact_errors.push_back("artifact digest mismatch: " + a.path);
            }
        }
    }
    const bool multi = report.data.artifacts.size() > 1;
    const bool unsupported = opt.require_installable && multi;
    int exit_code = 0;
    if (report.artifacts_checked && !report.artifacts_ok) exit_code = 4;
    else if (unsupported) exit_code = 5;
    const std::string integrity = !report.artifacts_checked
        ? "unverified"
        : (report.artifacts_ok ? "manifest_and_artifacts_match" : "mismatch");
    const char* compat = "unverified";
    const char* ops = "unknown";
    const char* authenticity = "not_checked";
    const char* install = multi ? "unsupported_multi_artifact" : "supported_single_artifact";
    if (opt.json) {
        std::printf("{\"schema\":\"%s\",\"command\":\"%s\",\"ok\":%s,\"exit_code\":%d,"
                    "\"manifest\":\"valid\",\"model_id\":\"%s\",\"version\":%lld,"
                    "\"variant\":\"%s\",\"precision\":\"%s\",\"format\":\"%s\","
                    "\"artifact_count\":%u,\"manifest_digest\":\"%s\","
                    "\"artifact_verification\":\"%s\",\"integrity\":\"%s\","
                    "\"authenticity\":\"%s\",\"publisher_trust\":\"%s\","
                    "\"runtime_compatibility\":\"%s\",\"operator_inventory\":\"%s\","
                    "\"install_support\":\"%s\",\"required_ops\":[",
                    kSchema, opt.command.c_str(), exit_code == 0 ? "true" : "false", exit_code,
                    json_escape(report.data.model_id).c_str(), (long long)report.data.version,
                    json_escape(report.data.variant).c_str(),
                    json_escape(report.data.precision).c_str(),
                    json_escape(report.data.format).c_str(),
                    static_cast<unsigned>(report.data.artifacts.size()),
                    report.digest.c_str(), report.artifacts_checked ? "checked" : "not_checked",
                    integrity.c_str(), authenticity, authenticity, compat, ops, install);
        for (size_t i = 0; i < report.data.required_ops.size(); ++i) {
            std::printf("%s\"%s\"", i ? "," : "", json_escape(report.data.required_ops[i]).c_str());
        }
        std::printf("],\"artifacts\":[");
        for (size_t i = 0; i < report.data.artifacts.size(); ++i) {
            const auto& a = report.data.artifacts[i];
            std::printf("%s{\"path\":\"%s\",\"size_bytes\":%llu,\"sha256\":\"%s\"}",
                        i ? "," : "", json_escape(a.path).c_str(),
                        (unsigned long long)a.size_bytes, a.sha256.c_str());
        }
        std::printf("],\"artifact_errors\":[");
        for (size_t i = 0; i < report.artifact_errors.size(); ++i) {
            std::printf("%s\"%s\"", i ? "," : "", json_escape(report.artifact_errors[i]).c_str());
        }
        std::printf("]}\n");
    } else {
        std::printf("manifest=valid\nmodel_id=%s\nversion=%lld\nvariant=%s\nprecision=%s\nformat=%s\n"
                    "artifact_count=%u\nmanifest_digest=%s\nartifact_verification=%s\nintegrity=%s\n"
                    "authenticity=%s\nruntime_compatibility=%s\noperator_inventory=%s\n"
                    "install_support=%s\n",
                    report.data.model_id.c_str(), (long long)report.data.version,
                    report.data.variant.c_str(), report.data.precision.c_str(),
                    report.data.format.c_str(),
                    static_cast<unsigned>(report.data.artifacts.size()), report.digest.c_str(),
                    report.artifacts_checked ? "checked" : "not_checked", integrity.c_str(),
                    authenticity, compat, ops, install);
        for (const auto& e : report.artifact_errors) std::printf("artifact_error=%s\n", e.c_str());
        if (unsupported) std::printf("error=multi-artifact install unsupported by M1\n");
    }
    return exit_code;
}
