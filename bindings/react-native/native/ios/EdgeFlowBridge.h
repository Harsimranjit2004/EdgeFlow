// Portable C++17 helper layer for the EdgeFlow React Native model/trust/runtime bridge.
//
// Converts between plain JSON text (what crosses the RN bridge) and the frozen C ABI
// value structs (ef_model.h / ef_trust.h / ef_runtime.h). No Objective-C, no React
// headers: this header is compiled both by the iOS native module and by a host
// syntax/converter test.
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "edgeflow/edgeflow.h"

namespace edgeflow::rnbridge {

class JsonError : public std::runtime_error {
public:
  explicit JsonError(const std::string& what) : std::runtime_error(what) {}
};

class Json {
public:
  enum class Type { Null, Bool, Num, Str, Arr, Obj };

  Json() = default;
  explicit Json(bool v) : type_(Type::Bool), bool_(v) {}
  explicit Json(double v) : type_(Type::Num), num_(v) {}
  explicit Json(int64_t v) : type_(Type::Num), num_(static_cast<double>(v)), int_(v), isInt_(true) {}
  explicit Json(const char* v) : type_(Type::Str), str_(v) {}
  explicit Json(std::string v) : type_(Type::Str), str_(std::move(v)) {}

  static Json array() { Json j; j.type_ = Type::Arr; return j; }
  static Json object() { Json j; j.type_ = Type::Obj; return j; }

  Type type() const { return type_; }
  bool isNull() const { return type_ == Type::Null; }
  bool isObj() const { return type_ == Type::Obj; }
  bool isArr() const { return type_ == Type::Arr; }

  void push(Json value) {
    if (type_ != Type::Arr) throw JsonError("json: not an array");
    arr_.push_back(std::move(value));
  }
  void set(const std::string& key, Json value) {
    if (type_ != Type::Obj) throw JsonError("json: not an object");
    for (auto& kv : obj_) {
      if (kv.first == key) { kv.second = std::move(value); return; }
    }
    obj_.emplace_back(key, std::move(value));
  }
  bool has(const std::string& key) const {
    if (type_ != Type::Obj) return false;
    for (const auto& kv : obj_) if (kv.first == key) return true;
    return false;
  }
  const Json* find(const std::string& key) const {
    if (type_ != Type::Obj) return nullptr;
    for (const auto& kv : obj_) if (kv.first == key) return &kv.second;
    return nullptr;
  }
  const Json& at(size_t index) const {
    if (type_ != Type::Arr || index >= arr_.size()) throw JsonError("json: array index out of range");
    return arr_[index];
  }
  size_t size() const { return type_ == Type::Arr ? arr_.size() : (type_ == Type::Obj ? obj_.size() : 0); }
  const std::vector<Json>& items() const { return arr_; }
  const std::vector<std::pair<std::string, Json>>& entries() const { return obj_; }

  const Json& require(const std::string& key) const {
    const Json* v = find(key);
    if (v == nullptr) throw JsonError("json: missing field '" + key + "'");
    return *v;
  }

  const std::string& asString() const {
    if (type_ != Type::Str) throw JsonError("json: expected string");
    return str_;
  }
  std::string str(const std::string& key, const std::string& def = "") const {
    const Json* v = find(key);
    if (v == nullptr || v->type_ == Type::Null) return def;
    if (v->type_ != Type::Str) throw JsonError("json: field '" + key + "' must be a string");
    return v->str_;
  }
  bool boolean(const std::string& key, bool def = false) const {
    const Json* v = find(key);
    if (v == nullptr || v->type_ == Type::Null) return def;
    if (v->type_ == Type::Bool) return v->bool_;
    if (v->type_ == Type::Num) return v->num_ != 0.0;
    throw JsonError("json: field '" + key + "' must be a boolean");
  }
  int64_t i64(const std::string& key, int64_t def = 0) const {
    const Json* v = find(key);
    if (v == nullptr || v->type_ == Type::Null) return def;
    return v->asI64();
  }
  uint64_t u64(const std::string& key, uint64_t def = 0) const {
    const int64_t value = i64(key, static_cast<int64_t>(def));
    if (value < 0) throw JsonError("json: field '" + key + "' must be non-negative");
    return static_cast<uint64_t>(value);
  }
  uint32_t u32(const std::string& key, uint32_t def = 0) const {
    const uint64_t value = u64(key, def);
    if (value > 0xffffffffull) throw JsonError("json: field '" + key + "' out of range");
    return static_cast<uint32_t>(value);
  }
  double number(const std::string& key, double def = 0.0) const {
    const Json* v = find(key);
    if (v == nullptr || v->type_ == Type::Null) return def;
    if (v->type_ == Type::Num) return v->num_;
    throw JsonError("json: field '" + key + "' must be a number");
  }
  const std::vector<Json>& arrayField(const std::string& key) const {
    static const std::vector<Json> empty;
    const Json* v = find(key);
    if (v == nullptr || v->type_ == Type::Null) return empty;
    if (v->type_ != Type::Arr) throw JsonError("json: field '" + key + "' must be an array");
    return v->arr_;
  }

  int64_t asI64() const {
    if (type_ == Type::Num) {
      if (isInt_) return int_;
      if (num_ < -9.2e18 || num_ > 9.2e18) throw JsonError("json: number out of int64 range");
      return static_cast<int64_t>(num_);
    }
    throw JsonError("json: expected number");
  }
  double asNumber() const {
    if (type_ == Type::Num) return num_;
    throw JsonError("json: expected number");
  }
  bool asBool() const {
    if (type_ == Type::Bool) return bool_;
    if (type_ == Type::Num) return num_ != 0.0;
    throw JsonError("json: expected boolean");
  }

  std::string dump() const {
    std::string out;
    dumpTo(out);
    return out;
  }

  static Json parse(const std::string& text) {
    size_t pos = 0;
    Json value = parseValue(text, pos);
    skipWs(text, pos);
    if (pos != text.size()) throw JsonError("json: trailing characters");
    return value;
  }

private:
  Type type_ = Type::Null;
  bool bool_ = false;
  double num_ = 0.0;
  int64_t int_ = 0;
  bool isInt_ = false;
  std::string str_;
  std::vector<Json> arr_;
  std::vector<std::pair<std::string, Json>> obj_;

  static void skipWs(const std::string& t, size_t& p) {
    while (p < t.size() && (t[p] == ' ' || t[p] == '\n' || t[p] == '\r' || t[p] == '\t')) p += 1;
  }
  static Json parseValue(const std::string& t, size_t& p) {
    skipWs(t, p);
    if (p >= t.size()) throw JsonError("json: unexpected end");
    const char c = t[p];
    if (c == '{') return parseObject(t, p);
    if (c == '[') return parseArray(t, p);
    if (c == '"') return Json(parseString(t, p));
    if (c == 't') { expect(t, p, "true"); return Json(true); }
    if (c == 'f') { expect(t, p, "false"); return Json(false); }
    if (c == 'n') { expect(t, p, "null"); return Json(); }
    return parseNumber(t, p);
  }
  static void expect(const std::string& t, size_t& p, const char* lit) {
    const size_t n = std::strlen(lit);
    if (t.compare(p, n, lit) != 0) throw JsonError("json: unexpected token");
    p += n;
  }
  static std::string parseString(const std::string& t, size_t& p) {
    if (t[p] != '"') throw JsonError("json: expected string");
    p += 1;
    std::string out;
    while (p < t.size()) {
      const char c = t[p++];
      if (c == '"') return out;
      if (c != '\\') { out.push_back(c); continue; }
      if (p >= t.size()) break;
      const char e = t[p++];
      switch (e) {
        case '"': out.push_back('"'); break;
        case '\\': out.push_back('\\'); break;
        case '/': out.push_back('/'); break;
        case 'b': out.push_back('\b'); break;
        case 'f': out.push_back('\f'); break;
        case 'n': out.push_back('\n'); break;
        case 'r': out.push_back('\r'); break;
        case 't': out.push_back('\t'); break;
        case 'u': {
          if (p + 4 > t.size()) throw JsonError("json: bad unicode escape");
          unsigned code = 0;
          for (int i = 0; i < 4; ++i) {
            const char h = t[p + i];
            code <<= 4;
            if (h >= '0' && h <= '9') code |= (unsigned)(h - '0');
            else if (h >= 'a' && h <= 'f') code |= (unsigned)(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') code |= (unsigned)(h - 'A' + 10);
            else throw JsonError("json: bad unicode escape");
          }
          p += 4;
          if (code < 0x80) out.push_back((char)code);
          else if (code < 0x800) {
            out.push_back((char)(0xc0 | (code >> 6)));
            out.push_back((char)(0x80 | (code & 0x3f)));
          } else {
            out.push_back((char)(0xe0 | (code >> 12)));
            out.push_back((char)(0x80 | ((code >> 6) & 0x3f)));
            out.push_back((char)(0x80 | (code & 0x3f)));
          }
          break;
        }
        default: throw JsonError("json: bad escape");
      }
    }
    throw JsonError("json: unterminated string");
  }
  static Json parseNumber(const std::string& t, size_t& p) {
    const size_t start = p;
    bool integral = true;
    bool any = false;
    if (t[p] == '-') p += 1;
    while (p < t.size() && std::isdigit((unsigned char)t[p])) { p += 1; any = true; }
    if (p < t.size() && t[p] == '.') { integral = false; p += 1; while (p < t.size() && std::isdigit((unsigned char)t[p])) p += 1; }
    if (p < t.size() && (t[p] == 'e' || t[p] == 'E')) {
      integral = false;
      p += 1;
      if (p < t.size() && (t[p] == '+' || t[p] == '-')) p += 1;
      while (p < t.size() && std::isdigit((unsigned char)t[p])) p += 1;
    }
    if (!any) throw JsonError("json: unexpected character");
    const std::string token = t.substr(start, p - start);
    if (integral) {
      errno = 0;
      char* end = nullptr;
      const long long v = std::strtoll(token.c_str(), &end, 10);
      if (errno == 0 && end != nullptr && *end == '\0') return Json(static_cast<int64_t>(v));
    }
    return Json(std::strtod(token.c_str(), nullptr));
  }
  static Json parseArray(const std::string& t, size_t& p) {
    p += 1;
    Json out = array();
    skipWs(t, p);
    if (p < t.size() && t[p] == ']') { p += 1; return out; }
    while (true) {
      out.push(parseValue(t, p));
      skipWs(t, p);
      if (p >= t.size()) throw JsonError("json: unterminated array");
      if (t[p] == ',') { p += 1; continue; }
      if (t[p] == ']') { p += 1; return out; }
      throw JsonError("json: expected ',' or ']'");
    }
  }
  static Json parseObject(const std::string& t, size_t& p) {
    p += 1;
    Json out = object();
    skipWs(t, p);
    if (p < t.size() && t[p] == '}') { p += 1; return out; }
    while (true) {
      skipWs(t, p);
      if (p >= t.size() || t[p] != '"') throw JsonError("json: expected object key");
      const std::string key = parseString(t, p);
      skipWs(t, p);
      if (p >= t.size() || t[p] != ':') throw JsonError("json: expected ':'");
      p += 1;
      out.set(key, parseValue(t, p));
      skipWs(t, p);
      if (p >= t.size()) throw JsonError("json: unterminated object");
      if (t[p] == ',') { p += 1; continue; }
      if (t[p] == '}') { p += 1; return out; }
      throw JsonError("json: expected ',' or '}'");
    }
  }
  static void dumpString(const std::string& s, std::string& out) {
    out.push_back('"');
    for (const char c : s) {
      switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
          if ((unsigned char)c < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof buf, "\\u%04x", (unsigned)(unsigned char)c);
            out += buf;
          } else {
            out.push_back(c);
          }
      }
    }
    out.push_back('"');
  }
  void dumpTo(std::string& out) const {
    switch (type_) {
      case Type::Null: out += "null"; break;
      case Type::Bool: out += bool_ ? "true" : "false"; break;
      case Type::Num:
        if (isInt_) out += std::to_string(int_);
        else {
          char buf[40];
          std::snprintf(buf, sizeof buf, "%.17g", num_);
          out += buf;
        }
        break;
      case Type::Str: dumpString(str_, out); break;
      case Type::Arr: {
        out.push_back('[');
        for (size_t i = 0; i < arr_.size(); ++i) {
          if (i > 0) out.push_back(',');
          arr_[i].dumpTo(out);
        }
        out.push_back(']');
        break;
      }
      case Type::Obj: {
        out.push_back('{');
        for (size_t i = 0; i < obj_.size(); ++i) {
          if (i > 0) out.push_back(',');
          dumpString(obj_[i].first, out);
          out.push_back(':');
          obj_[i].second.dumpTo(out);
        }
        out.push_back('}');
        break;
      }
    }
  }
};

// ---------------------------------------------------------------------------
// Encoding helpers
// ---------------------------------------------------------------------------

inline std::string toHex(const uint8_t* data, size_t size) {
  static const char* kHex = "0123456789abcdef";
  std::string out;
  out.reserve(size * 2);
  for (size_t i = 0; i < size; ++i) {
    out.push_back(kHex[(data[i] >> 4) & 0xf]);
    out.push_back(kHex[data[i] & 0xf]);
  }
  return out;
}

inline int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

inline std::vector<uint8_t> fromHex(const std::string& text, const char* what) {
  if (text.size() % 2 != 0) throw JsonError(std::string(what) + ": odd-length hex");
  std::vector<uint8_t> out(text.size() / 2);
  for (size_t i = 0; i < out.size(); ++i) {
    const int hi = hexNibble(text[i * 2]);
    const int lo = hexNibble(text[i * 2 + 1]);
    if (hi < 0 || lo < 0) throw JsonError(std::string(what) + ": invalid hex");
    out[i] = static_cast<uint8_t>((hi << 4) | lo);
  }
  return out;
}

inline std::vector<uint8_t> fromBase64(const std::string& text, const char* what) {
  static const char* kB64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string clean;
  for (const char c : text) {
    if (c == '=' || c == '\n' || c == '\r' || c == ' ') continue;
    clean.push_back(c);
  }
  if (clean.size() % 4 == 1) throw JsonError(std::string(what) + ": invalid base64");
  std::vector<uint8_t> out;
  int buffer = 0, bits = 0;
  for (const char c : clean) {
    const char* pos = std::strchr(kB64, c);
    if (pos == nullptr) throw JsonError(std::string(what) + ": invalid base64");
    buffer = (buffer << 6) | static_cast<int>(pos - kB64);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push_back(static_cast<uint8_t>((buffer >> bits) & 0xff));
    }
  }
  return out;
}

inline std::string toBase64(const uint8_t* data, size_t size) {
  static const char* kB64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  for (size_t i = 0; i < size; i += 3) {
    const int b0 = data[i];
    const int b1 = i + 1 < size ? data[i + 1] : 0;
    const int b2 = i + 2 < size ? data[i + 2] : 0;
    out.push_back(kB64[b0 >> 2]);
    out.push_back(kB64[((b0 & 3) << 4) | (b1 >> 4)]);
    out.push_back(i + 1 < size ? kB64[((b1 & 15) << 2) | (b2 >> 6)] : '=');
    out.push_back(i + 2 < size ? kB64[b2 & 63] : '=');
  }
  return out;
}

inline void copyFixed(char* dest, size_t destSize, const std::string& src) {
  if (destSize == 0) return;
  const size_t n = std::min(src.size(), destSize - 1);
  std::memcpy(dest, src.data(), n);
  dest[n] = '\0';
}

// ---------------------------------------------------------------------------
// ABI value struct convters
// ---------------------------------------------------------------------------

inline ef_dtype_t dtypeFromJson(const Json& value) {
  if (value.type() == Json::Type::Num) return static_cast<ef_dtype_t>(value.asI64());
  if (value.type() == Json::Type::Str) {
    const std::string& s = value.asString();
    if (s == "float32" || s == "f32") return EF_DTYPE_FLOAT32;
    if (s == "float16" || s == "f16") return EF_DTYPE_FLOAT16;
    if (s == "int8") return EF_DTYPE_INT8;
    if (s == "uint8") return EF_DTYPE_UINT8;
    if (s == "int32") return EF_DTYPE_INT32;
    if (s == "int64") return EF_DTYPE_INT64;
    if (s == "bool") return EF_DTYPE_BOOL;
    throw JsonError("unknown dtype '" + s + "'");
  }
  throw JsonError("dtype must be a string or number");
}

inline const char* dtypeName(ef_dtype_t dtype) {
  switch (dtype) {
    case EF_DTYPE_FLOAT32: return "float32";
    case EF_DTYPE_FLOAT16: return "float16";
    case EF_DTYPE_INT8: return "int8";
    case EF_DTYPE_UINT8: return "uint8";
    case EF_DTYPE_INT32: return "int32";
    case EF_DTYPE_INT64: return "int64";
    case EF_DTYPE_BOOL: return "bool";
    default: return "unknown";
  }
}

inline void parseTensorContract(const Json& j, ef_model_tensor_contract_t* out) {
  std::memset(out, 0, sizeof *out);
  out->struct_size = sizeof *out;
  out->struct_version = EF_MODEL_TENSOR_CONTRACT_VERSION;
  out->dtype = dtypeFromJson(j.require("dtype"));
  const Json* rank = j.find("rank");
  const Json* dims = j.find("dims");
  if (dims == nullptr) dims = j.find("shape");
  if (dims == nullptr || !dims->isArr()) throw JsonError("tensor contract: missing dims");
  const size_t count = dims->size();
  if (count == 0 || count > EF_MAX_TENSOR_RANK) throw JsonError("tensor contract: invalid rank");
  out->rank = static_cast<uint32_t>(count);
  if (rank != nullptr) {
    const uint32_t declared = rank->asI64();
    if (declared != count) throw JsonError("tensor contract: rank does not match dims length");
  }
  for (size_t i = 0; i < count; ++i) out->dimensions[i] = static_cast<uint32_t>(dims->at(i).asI64());
  out->flags = j.u32("flags", 0);
}

inline Json tensorContractJson(const ef_model_tensor_contract_t& contract) {
  Json out = Json::object();
  out.set("dtype", Json(dtypeName(contract.dtype)));
  out.set("rank", Json(static_cast<int64_t>(contract.rank)));
  Json dims = Json::array();
  const uint32_t rank = std::min<uint32_t>(contract.rank, EF_MAX_TENSOR_RANK);
  for (uint32_t i = 0; i < rank; ++i) dims.push(Json(static_cast<int64_t>(contract.dimensions[i])));
  out.set("dims", dims);
  return out;
}

inline std::string jsonStringList(const char* const* list, size_t count) {
  Json array = Json::array();
  for (size_t i = 0; i < count; ++i) array.push(Json(list[i] != nullptr ? list[i] : ""));
  return array.dump();
}

// Parses an ef_model_manifest_t from JSON while owning every string the struct points to.
class ParsedManifest {
public:
  explicit ParsedManifest(const Json& j) {
    manifest_.struct_size = sizeof manifest_;
    manifest_.struct_version = EF_MODEL_MANIFEST_VERSION;
    manifest_.schema_version = j.u32("schemaVersion", EF_MODEL_MANIFEST_SCHEMA_VERSION);
    manifest_.model_id = keep(j.require("modelId").asString().c_str(), "modelId");
    manifest_.version = j.require("version").asI64();
    manifest_.variant = keep(j.str("variant", "default"), "variant");
    manifest_.precision = keep(j.str("precision", "fp32"), "precision");
    manifest_.backend = keep(j.str("backend", ""), "backend");
    manifest_.quality = keep(j.str("quality", ""), "quality");
    manifest_.license = keep(j.str("license", ""), "license");
    manifest_.sbom_ref = keep(j.str("sbomRef", ""), "sbomRef");

    const auto& artifacts = j.arrayField("artifacts");
    if (artifacts.empty() || artifacts.size() > EF_MODEL_MAX_ARTIFACTS) {
      throw JsonError("manifest: artifacts must contain 1..4 entries");
    }
    artifacts_.resize(artifacts.size());
    for (size_t i = 0; i < artifacts.size(); ++i) {
      const Json& a = artifacts[i];
      ef_model_artifact_t& dst = artifacts_[i];
      std::memset(&dst, 0, sizeof dst);
      dst.struct_size = sizeof dst;
      dst.struct_version = EF_MODEL_ARTIFACT_VERSION;
      dst.path = keep(a.require("path").asString().c_str(), "artifact.path");
      dst.size_bytes = a.u64("sizeBytes", 0);
      const std::string sha = a.require("sha256").asString();
      if (sha.size() != EF_MODEL_DIGEST_HEX) throw JsonError("manifest: artifact sha256 must be 64 hex chars");
      copyFixed(dst.sha256, sizeof dst.sha256, sha);
      dst.flags = a.u32("flags", 0);
    }
    manifest_.artifacts = artifacts_.data();
    manifest_.artifact_count = static_cast<uint32_t>(artifacts_.size());

    parseTensorContract(j.require("input"), &input_);
    parseTensorContract(j.require("output"), &output_);
    manifest_.input = input_;
    manifest_.output = output_;

    const Json& cj = j.require("constraints");
    constraints_.struct_size = sizeof constraints_;
    constraints_.struct_version = EF_MODEL_CONSTRAINTS_VERSION;
    constraints_.format = keep(cj.str("format", "pte"), "constraints.format");
    constraints_.min_abi_version = cj.u32("minAbiVersion", 1);
    const Json* rv = cj.find("runtime");
    if (rv != nullptr && rv->isObj()) {
      constraints_.min_runtime_major = rv->u32("major", 0);
      constraints_.min_runtime_minor = rv->u32("minor", 0);
      constraints_.min_runtime_patch = rv->u32("patch", 0);
    } else {
      constraints_.min_runtime_major = cj.u32("minRuntimeMajor", 0);
      constraints_.min_runtime_minor = cj.u32("minRuntimeMinor", 0);
      constraints_.min_runtime_patch = cj.u32("minRuntimePatch", 0);
    }
    constraints_.runtime_id = keep(cj.str("runtimeId", ""), "constraints.runtimeId");
    constraints_.required_precision = keep(cj.str("requiredPrecision", ""), "constraints.requiredPrecision");
    constraints_.required_backend = keep(cj.str("requiredBackend", ""), "constraints.requiredBackend");
    const auto& ops = cj.arrayField("requiredOps");
    if (ops.size() > EF_MODEL_MAX_REQUIRED_OPS) throw JsonError("manifest: too many requiredOps");
    for (const Json& op : ops) required_ops_.push_back(keep(op.asString(), "constraints.requiredOps"));
    for (size_t i = 0; i < required_ops_.size(); ++i) constraints_.required_ops[i] = required_ops_[i];
    constraints_.required_op_count = static_cast<uint32_t>(required_ops_.size());
    constraints_.required_capabilities = cj.u64("requiredCapabilities", 0);
    constraints_.flags = cj.u32("flags", 0);
    manifest_.constraints = constraints_;
  }

  const ef_model_manifest_t* get() const { return &manifest_; }

private:
  const char* keep(const std::string& value, const char* what) {
    if (value.size() > 256) throw JsonError(std::string("manifest: ") + what + " too long");
    strings_.push_back(value);
    return strings_.back().c_str();
  }

  std::deque<std::string> strings_;
  std::vector<ef_model_artifact_t> artifacts_;
  std::vector<const char*> required_ops_;
  ef_model_tensor_contract_t input_{};
  ef_model_tensor_contract_t output_{};
  ef_model_constraints_t constraints_{};
  ef_model_manifest_t manifest_{};
};

// Parses ef_capability_snapshot_t (M1 compatibility input) from JSON.
class ParsedSnapshot {
public:
  explicit ParsedSnapshot(const Json& j) {
    snapshot_.struct_size = sizeof snapshot_;
    snapshot_.struct_version = EF_MODEL_CAPABILITY_SNAPSHOT_VERSION;
    snapshot_.runtime_id = keep(j.str("runtimeId", "unknown"));
    snapshot_.runtime_abi_version = j.u32("runtimeAbiVersion", 1);
    const Json* rv = j.find("runtimeVersion");
    if (rv != nullptr && rv->isObj()) {
      snapshot_.runtime_major = rv->u32("major", 0);
      snapshot_.runtime_minor = rv->u32("minor", 0);
      snapshot_.runtime_patch = rv->u32("patch", 0);
    } else {
      snapshot_.runtime_major = j.u32("runtimeMajor", 0);
      snapshot_.runtime_minor = j.u32("runtimeMinor", 0);
      snapshot_.runtime_patch = j.u32("runtimePatch", 0);
    }
    snapshot_.source = keep(j.str("source", ""));
    snapshot_.confidence = j.u32("confidence", 100);
    for (const Json& v : j.arrayField("supportedFormats")) formats_.push_back(keep(v.asString()));
    for (size_t i = 0; i < formats_.size() && i < EF_MODEL_MAX_SNAPSHOT_FORMATS; ++i) snapshot_.supported_formats[i] = formats_[i];
    snapshot_.supported_format_count = static_cast<uint32_t>(std::min<size_t>(formats_.size(), EF_MODEL_MAX_SNAPSHOT_FORMATS));
    for (const Json& v : j.arrayField("supportedPrecisions")) precisions_.push_back(keep(v.asString()));
    for (size_t i = 0; i < precisions_.size() && i < EF_MODEL_MAX_SNAPSHOT_PRECISIONS; ++i) snapshot_.supported_precisions[i] = precisions_[i];
    snapshot_.supported_precision_count = static_cast<uint32_t>(std::min<size_t>(precisions_.size(), EF_MODEL_MAX_SNAPSHOT_PRECISIONS));
    for (const Json& v : j.arrayField("supportedOps")) ops_.push_back(keep(v.asString()));
    for (size_t i = 0; i < ops_.size() && i < EF_MODEL_MAX_SNAPSHOT_OPS; ++i) snapshot_.supported_ops[i] = ops_[i];
    snapshot_.supported_op_count = static_cast<uint32_t>(std::min<size_t>(ops_.size(), EF_MODEL_MAX_SNAPSHOT_OPS));
    const auto& caps = j.arrayField("capabilityState");
    for (size_t i = 0; i < caps.size() && i < EF_MODEL_CAPABILITY_COUNT; ++i) {
      snapshot_.capability_state[i] = static_cast<uint8_t>(caps[i].asI64());
    }
    snapshot_.has_expected_io = j.boolean("hasExpectedIo", false) ? 1u : 0u;
    const Json* input = j.find("expectedInput");
    const Json* output = j.find("expectedOutput");
    if (input != nullptr && input->isObj()) parseTensorContract(*input, &input_);
    if (output != nullptr && output->isObj()) parseTensorContract(*output, &output_);
    snapshot_.expected_input = input_;
    snapshot_.expected_output = output_;
    snapshot_.flags = j.u32("flags", 0);
  }

  const ef_capability_snapshot_t* get() const { return &snapshot_; }

private:
  const char* keep(const std::string& v) { strings_.push_back(v); return strings_.back().c_str(); }
  std::deque<std::string> strings_;
  std::vector<const char*> formats_;
  std::vector<const char*> precisions_;
  std::vector<const char*> ops_;
  ef_model_tensor_contract_t input_{};
  ef_model_tensor_contract_t output_{};
  ef_capability_snapshot_t snapshot_{};
};

// ef_runtime_capabilities_t (M3) <-> JSON.
class ParsedRuntimeCapabilities {
public:
  explicit ParsedRuntimeCapabilities(const Json& j) {
    caps_.struct_size = sizeof caps_;
    caps_.struct_version = EF_RUNTIME_CAPABILITIES_VERSION;
    copyFixed(caps_.runtime_id, sizeof caps_.runtime_id, j.str("runtimeId", ""));
    copyFixed(caps_.runtime_version, sizeof caps_.runtime_version, j.str("runtimeVersion", ""));
    copyFixed(caps_.build_id, sizeof caps_.build_id, j.str("buildId", ""));
    copyFixed(caps_.report_version, sizeof caps_.report_version, j.str("reportVersion", ""));
    caps_.runtime_abi_version = j.u32("runtimeAbiVersion", 1);
    const Json* rv = j.find("version");
    if (rv != nullptr && rv->isObj()) {
      caps_.runtime_major = rv->u32("major", 0);
      caps_.runtime_minor = rv->u32("minor", 0);
      caps_.runtime_patch = rv->u32("patch", 0);
    } else {
      caps_.runtime_major = j.u32("runtimeMajor", 0);
      caps_.runtime_minor = j.u32("runtimeMinor", 0);
      caps_.runtime_patch = j.u32("runtimePatch", 0);
    }
    copyFixed(caps_.source, sizeof caps_.source, j.str("source", ""));
    caps_.confidence = j.u32("confidence", 0);
    copyFixed(caps_.snapshot_key, sizeof caps_.snapshot_key, j.str("snapshotKey", ""));
    for (const Json& v : j.arrayField("supportedFormats")) {
      if (caps_.supported_format_count >= EF_RUNTIME_MAX_FORMATS) throw JsonError("runtime capabilities: too many formats");
      copyFixed(caps_.supported_formats[caps_.supported_format_count++], EF_RUNTIME_FORMAT_MAX + 1, v.asString());
    }
    for (const Json& v : j.arrayField("supportedPrecisions")) {
      if (caps_.supported_precision_count >= EF_RUNTIME_MAX_PRECISIONS) throw JsonError("runtime capabilities: too many precisions");
      copyFixed(caps_.supported_precisions[caps_.supported_precision_count++], EF_RUNTIME_PRECISION_MAX + 16 + 1, v.asString());
    }
    for (const Json& v : j.arrayField("supportedDtypes")) {
      if (caps_.supported_dtype_count >= EF_RUNTIME_MAX_DTYPES) throw JsonError("runtime capabilities: too many dtypes");
      caps_.supported_dtypes[caps_.supported_dtype_count++] = dtypeFromJson(v);
    }
    caps_.operator_inventory_known = j.boolean("operatorInventoryKnown", false) ? 1u : 0u;
    for (const Json& v : j.arrayField("supportedOps")) {
      if (caps_.supported_op_count >= EF_RUNTIME_MAX_OPS) throw JsonError("runtime capabilities: too many ops");
      copyFixed(caps_.supported_ops[caps_.supported_op_count++], EF_RUNTIME_OP_MAX + 1, v.asString());
    }
    const auto& states = j.arrayField("capabilityState");
    for (size_t i = 0; i < states.size() && i < EF_MODEL_CAPABILITY_COUNT; ++i) {
      caps_.capability_state[i] = static_cast<uint8_t>(states[i].asI64());
    }
    copyFixed(caps_.configured_backend, sizeof caps_.configured_backend, j.str("configuredBackend", ""));
    copyFixed(caps_.observed_backend, sizeof caps_.observed_backend, j.str("observedBackend", "unknown"));
    caps_.flags = j.u32("flags", 0);
  }

  const ef_runtime_capabilities_t* get() const { return &caps_; }

private:
  ef_runtime_capabilities_t caps_{};
};

inline Json runtimeCapabilitiesJson(const ef_runtime_capabilities_t& c) {
  Json out = Json::object();
  out.set("runtimeId", Json(c.runtime_id));
  out.set("runtimeVersion", Json(c.runtime_version));
  out.set("buildId", Json(c.build_id));
  out.set("reportVersion", Json(c.report_version));
  out.set("runtimeAbiVersion", Json(static_cast<int64_t>(c.runtime_abi_version)));
  Json version = Json::object();
  version.set("major", Json(static_cast<int64_t>(c.runtime_major)));
  version.set("minor", Json(static_cast<int64_t>(c.runtime_minor)));
  version.set("patch", Json(static_cast<int64_t>(c.runtime_patch)));
  out.set("version", version);
  out.set("source", Json(c.source));
  out.set("confidence", Json(static_cast<int64_t>(c.confidence)));
  out.set("snapshotKey", Json(c.snapshot_key));
  auto list = [&](const char* key, auto getter, uint32_t count) {
    Json a = Json::array();
    for (uint32_t i = 0; i < count; ++i) a.push(Json(getter(i)));
    out.set(key, a);
  };
  list("supportedFormats", [&](uint32_t i) { return std::string(c.supported_formats[i]); }, c.supported_format_count);
  list("supportedPrecisions", [&](uint32_t i) { return std::string(c.supported_precisions[i]); }, c.supported_precision_count);
  list("supportedDtypes", [&](uint32_t i) { return std::string(dtypeName(c.supported_dtypes[i])); }, c.supported_dtype_count);
  out.set("operatorInventoryKnown", Json(c.operator_inventory_known != 0));
  list("supportedOps", [&](uint32_t i) { return std::string(c.supported_ops[i]); }, c.supported_op_count);
  Json states = Json::array();
  for (int i = 0; i < EF_MODEL_CAPABILITY_COUNT; ++i) states.push(Json(static_cast<int64_t>(c.capability_state[i])));
  out.set("capabilityState", states);
  out.set("configuredBackend", Json(c.configured_backend));
  out.set("observedBackend", Json(c.observed_backend));
  return out;
}

// ef_trust_key_t / ef_trust_store_config_t
class ParsedTrustKeys {
public:
  ParsedTrustKeys(const Json& array) {
    for (const Json& k : array.items()) {
      ef_trust_key_t key;
      std::memset(&key, 0, sizeof key);
      key.struct_size = sizeof key;
      key.struct_version = EF_TRUST_KEY_VERSION;
      copyFixed(key.publisher_id, sizeof key.publisher_id, k.require("publisherId").asString());
      copyFixed(key.key_id, sizeof key.key_id, k.require("keyId").asString());
      algorithms_.push_back(keep(k.str("algorithm", "ed25519")));
      key.algorithm = algorithms_.back();
      const std::vector<uint8_t> pub = fromHex(k.require("publicKey").asString(), "publicKey");
      if (pub.size() != EF_TRUST_PUBLIC_KEY_SIZE) throw JsonError("trust key: publicKey must be 32 bytes hex");
      std::memcpy(key.public_key, pub.data(), EF_TRUST_PUBLIC_KEY_SIZE);
      const std::string state = k.str("keyState", "active");
      key.key_state = state == "revoked" || state == "2" ? EF_TRUST_KEY_REVOKED : EF_TRUST_KEY_ACTIVE;
      key.flags = k.u32("flags", 0);
      keys_.push_back(key);
    }
  }

  const ef_trust_key_t* data() const { return keys_.empty() ? nullptr : keys_.data(); }
  uint32_t count() const { return static_cast<uint32_t>(keys_.size()); }

private:
  const char* keep(const std::string& v) { strings_.push_back(v); return strings_.back().c_str(); }
  std::deque<std::string> strings_;
  std::vector<const char*> algorithms_;
  std::vector<ef_trust_key_t> keys_;
};

// ef_signed_manifest_t (M2) from JSON; owns the manifest + signature storage.
class ParsedSignedManifest {
public:
  explicit ParsedSignedManifest(const Json& j)
      : manifest_(j.require("manifest")) {
    signed_.struct_size = sizeof signed_;
    signed_.struct_version = EF_TRUST_SIGNED_MANIFEST_VERSION;
    signed_.manifest = manifest_.get();
    copyFixed(signed_.publisher_id, sizeof signed_.publisher_id, j.require("publisherId").asString());
    signed_.metadata_version = j.u64("metadataVersion", 0);
    signed_.rollback_epoch = j.u64("rollbackEpoch", 0);
    signed_.issued_at_unix = j.i64("issuedAt", 0);
    signed_.expires_at_unix = j.i64("expiresAt", 0);
    const auto& signatures = j.arrayField("signatures");
    if (signatures.empty() || signatures.size() > EF_TRUST_MAX_SIGNATURES) {
      throw JsonError("signed manifest: signatures must contain 1..8 entries");
    }
    signatures_.resize(signatures.size());
    for (size_t i = 0; i < signatures.size(); ++i) {
      const Json& s = signatures[i];
      ef_trust_signature_t& dst = signatures_[i];
      std::memset(&dst, 0, sizeof dst);
      dst.struct_size = sizeof dst;
      dst.struct_version = EF_TRUST_SIGNATURE_VERSION;
      copyFixed(dst.key_id, sizeof dst.key_id, s.require("keyId").asString());
      algorithms_.push_back(keep(s.str("algorithm", "ed25519")));
      dst.algorithm = algorithms_.back();
      const Json& sigValue = s.require("signature");
      const std::vector<uint8_t> sig = s.str("encoding", "hex") == "base64"
          ? fromBase64(sigValue.asString(), "signature")
          : fromHex(sigValue.asString(), "signature");
      if (sig.size() != EF_TRUST_SIGNATURE_SIZE) throw JsonError("signed manifest: signature must be 64 bytes");
      std::memcpy(dst.signature, sig.data(), EF_TRUST_SIGNATURE_SIZE);
      dst.flags = s.u32("flags", 0);
    }
    signed_.signatures = signatures_.data();
    signed_.signature_count = static_cast<uint32_t>(signatures_.size());
    signed_.flags = j.u32("flags", 0);
  }

  const ef_signed_manifest_t* get() const { return &signed_; }

private:
  const char* keep(const std::string& v) { strings_.push_back(v); return strings_.back().c_str(); }
  std::deque<std::string> strings_;
  std::vector<const char*> algorithms_;
  ParsedManifest manifest_;
  std::vector<ef_trust_signature_t> signatures_;
  ef_signed_manifest_t signed_{};
};

// ef_runtime_resolution_t (M3) from JSON.
class ParsedResolution {
public:
  explicit ParsedResolution(const Json& j) {
    resolution_.struct_size = sizeof resolution_;
    resolution_.struct_version = EF_RUNTIME_RESOLUTION_VERSION;
    copyFixed(resolution_.model_id, sizeof resolution_.model_id, j.require("modelId").asString());
    resolution_.version = j.i64("version", 0);
    copyFixed(resolution_.variant, sizeof resolution_.variant, j.str("variant", "default"));
    copyFixed(resolution_.manifest_digest, sizeof resolution_.manifest_digest, j.require("manifestDigest").asString());
    copyFixed(resolution_.artifact_sha256, sizeof resolution_.artifact_sha256, j.require("artifactSha256").asString());
    resolution_.artifact_bytes = j.u64("artifactBytes", 0);
    copyFixed(resolution_.runtime_id, sizeof resolution_.runtime_id, j.require("runtimeId").asString());
    copyFixed(resolution_.runtime_version, sizeof resolution_.runtime_version, j.str("runtimeVersion", ""));
    copyFixed(resolution_.build_id, sizeof resolution_.build_id, j.str("buildId", ""));
    copyFixed(resolution_.snapshot_key, sizeof resolution_.snapshot_key, j.str("snapshotKey", ""));
    resolution_.state = static_cast<ef_model_state_t>(j.i64("state", 0));
    resolution_.verdict = static_cast<ef_model_verdict_t>(j.i64("verdict", 0));
    resolution_.reasons = j.u32("reasons", 0);
    copyFixed(resolution_.detail, sizeof resolution_.detail, j.str("detail", ""));
    resolution_.flags = j.u32("flags", 0);
  }

  const ef_runtime_resolution_t* get() const { return &resolution_; }

private:
  ef_runtime_resolution_t resolution_{};
};

// ---------------------------------------------------------------------------
// Out-struct -> JSON helpers
// ---------------------------------------------------------------------------

inline Json recordJson(const ef_model_record_t& r) {
  Json out = Json::object();
  out.set("modelId", Json(r.model_id));
  out.set("version", Json(r.version));
  out.set("variant", Json(r.variant));
  out.set("manifestDigest", Json(r.manifest_digest));
  out.set("artifactSha256", Json(r.artifact_sha256));
  out.set("artifactBytes", Json(static_cast<double>(r.artifact_bytes)));
  out.set("artifactCount", Json(static_cast<int64_t>(r.artifact_count)));
  out.set("state", Json(static_cast<int64_t>(r.state)));
  out.set("active", Json(r.active != 0));
  out.set("activeGeneration", Json(static_cast<double>(r.active_generation)));
  out.set("precision", Json(r.precision));
  out.set("backend", Json(r.backend));
  out.set("quality", Json(r.quality));
  return out;
}

inline Json compatibilityJson(const ef_model_compatibility_result_t& r) {
  Json out = Json::object();
  out.set("modelId", Json(r.model_id));
  out.set("version", Json(r.version));
  out.set("variant", Json(r.variant));
  out.set("manifestDigest", Json(r.manifest_digest));
  out.set("state", Json(static_cast<int64_t>(r.state)));
  out.set("verdict", Json(static_cast<int64_t>(r.verdict)));
  out.set("reasons", Json(static_cast<int64_t>(r.reasons)));
  out.set("detail", Json(r.detail));
  out.set("source", Json(r.source));
  out.set("confidence", Json(static_cast<int64_t>(r.confidence)));
  out.set("precision", Json(r.precision));
  out.set("backend", Json(r.backend));
  out.set("quality", Json(r.quality));
  return out;
}

inline Json cacheStatsJson(const ef_model_cache_stats_t& s) {
  Json out = Json::object();
  out.set("quotaBytes", Json(static_cast<double>(s.quota_bytes)));
  out.set("uniqueBytes", Json(static_cast<double>(s.unique_bytes)));
  out.set("evictableBytes", Json(static_cast<double>(s.evictable_bytes)));
  out.set("orphanBlobBytes", Json(static_cast<double>(s.orphan_blob_bytes)));
  out.set("totalRecords", Json(static_cast<double>(s.total_records)));
  out.set("installedRecords", Json(static_cast<double>(s.installed_records)));
  out.set("pinnedRecords", Json(static_cast<double>(s.pinned_records)));
  out.set("evictableRecords", Json(static_cast<double>(s.evictable_records)));
  out.set("orphanBlobs", Json(static_cast<double>(s.orphan_blobs)));
  return out;
}

inline Json reconcileJson(const ef_model_reconcile_report_t& r) {
  Json out = Json::object();
  out.set("transientRecovered", Json(static_cast<int64_t>(r.transient_recovered)));
  out.set("integrityQuarantined", Json(static_cast<int64_t>(r.integrity_quarantined)));
  out.set("quarantinedTotal", Json(static_cast<int64_t>(r.quarantined_total)));
  out.set("activePointersCleared", Json(static_cast<int64_t>(r.active_pointers_cleared)));
  out.set("orphanStagingRemoved", Json(static_cast<int64_t>(r.orphan_staging_removed)));
  out.set("orphanBlobsFound", Json(static_cast<int64_t>(r.orphan_blobs_found)));
  out.set("corruptMetadata", Json(static_cast<int64_t>(r.corrupt_metadata)));
  return out;
}

inline Json trustVerdictJson(const ef_trust_verdict_report_t& v) {
  Json out = Json::object();
  out.set("verdict", Json(static_cast<int64_t>(v.verdict)));
  out.set("publisherId", Json(v.publisher_id));
  out.set("keyId", Json(v.key_id));
  out.set("manifestDigest", Json(v.manifest_digest));
  out.set("metadataDigest", Json(v.metadata_digest));
  out.set("metadataVersion", Json(static_cast<double>(v.metadata_version)));
  out.set("rollbackEpoch", Json(static_cast<double>(v.rollback_epoch)));
  out.set("issuedAt", Json(static_cast<double>(v.issued_at_unix)));
  out.set("expiresAt", Json(static_cast<double>(v.expires_at_unix)));
  out.set("validSignatures", Json(static_cast<int64_t>(v.valid_signatures)));
  out.set("requiredSignatures", Json(static_cast<int64_t>(v.required_signatures)));
  out.set("reason", Json(v.reason));
  return out;
}

inline Json trustStateJson(const ef_trust_state_t& s) {
  Json out = Json::object();
  out.set("publisherId", Json(s.publisher_id));
  out.set("metadataVersion", Json(static_cast<double>(s.metadata_version)));
  out.set("rollbackEpoch", Json(static_cast<double>(s.rollback_epoch)));
  out.set("lastObservedTime", Json(static_cast<double>(s.last_observed_time)));
  out.set("metadataDigest", Json(s.metadata_digest));
  return out;
}

inline Json integrityJson(const ef_integrity_result_t& r) {
  Json out = Json::object();
  out.set("expectedSize", Json(static_cast<double>(r.expected_size)));
  out.set("actualSize", Json(static_cast<double>(r.actual_size)));
  out.set("expectedSha256", Json(r.expected_sha256));
  out.set("actualSha256", Json(r.actual_sha256));
  out.set("verified", Json(r.verified != 0));
  return out;
}

inline Json resolutionJson(const ef_runtime_resolution_t& r) {
  Json out = Json::object();
  out.set("modelId", Json(r.model_id));
  out.set("version", Json(r.version));
  out.set("variant", Json(r.variant));
  out.set("manifestDigest", Json(r.manifest_digest));
  out.set("artifactSha256", Json(r.artifact_sha256));
  out.set("artifactBytes", Json(static_cast<double>(r.artifact_bytes)));
  out.set("runtimeId", Json(r.runtime_id));
  out.set("runtimeVersion", Json(r.runtime_version));
  out.set("buildId", Json(r.build_id));
  out.set("snapshotKey", Json(r.snapshot_key));
  out.set("state", Json(static_cast<int64_t>(r.state)));
  out.set("verdict", Json(static_cast<int64_t>(r.verdict)));
  out.set("reasons", Json(static_cast<int64_t>(r.reasons)));
  out.set("detail", Json(r.detail));
  return out;
}

}  // namespace edgeflow::rnbridge
