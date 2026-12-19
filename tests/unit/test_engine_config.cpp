#include "engine/engine_config.h"
#include "error/exception_boundary.h"

#include <cstring>
#include <iostream>
#include <string>
#include <type_traits>

static_assert(std::is_standard_layout<ef_engine_config_t>::value,
              "Engine configuration must remain standard-layout");
static_assert(offsetof(ef_engine_config_t, struct_size) == 0,
              "C++ config struct_size offset changed");
static_assert(offsetof(ef_engine_config_t, struct_version) == sizeof(std::uint32_t),
              "C++ config version offset changed");
static_assert(offsetof(ef_engine_config_t, max_sessions) == 2 * sizeof(std::uint32_t),
              "C++ config max_sessions offset changed");

namespace {

ef_engine_config_t valid_config(const char* root) {
    return ef_engine_config_t{
        sizeof(ef_engine_config_t),
        EF_ENGINE_CONFIG_VERSION,
        4,
        root,
        0,
    };
}

bool parse_fails_without_changing_output(
    const ef_engine_config_t* input,
    ef_status_t expected
) {
    edgeflow::EngineConfig output{77, "keep this value", 9};
    const ef_status_t actual = edgeflow::parse_engine_config(input, output);
    return actual == expected && output.max_sessions == 77 &&
        output.storage_root == "keep this value" && output.flags == 9;
}

}  // namespace

int main() {
    char caller_storage[] = "./models";
    ef_engine_config_t input = valid_config(caller_storage);
    edgeflow::EngineConfig output;

    if (edgeflow::parse_engine_config(&input, output) != EF_OK ||
        output.max_sessions != 4 || output.storage_root != "./models") {
        return 1;
    }

    caller_storage[0] = 'X';
    if (output.storage_root != "./models") return 2;

    auto parse_local_config = [&output]() -> ef_status_t {
        char local_storage[] = "temporary-root";
        ef_engine_config_t local = valid_config(local_storage);
        return edgeflow::parse_engine_config(&local, output);
    };
    if (parse_local_config() != EF_OK || output.storage_root != "temporary-root") {
        return 3;
    }

    if (!parse_fails_without_changing_output(nullptr, EF_INVALID_ARGUMENT)) return 4;

    ef_engine_config_t bad = valid_config("root");
    bad.struct_size = 0;
    if (!parse_fails_without_changing_output(&bad, EF_INVALID_ARGUMENT)) return 5;
    bad = valid_config("root");
    bad.struct_size = sizeof(ef_engine_config_t) - 1;
    if (!parse_fails_without_changing_output(&bad, EF_INVALID_ARGUMENT)) return 6;

    struct LargerV1Config {
        ef_engine_config_t prefix;
        std::uint64_t future_extension[2];
    } larger{valid_config("future-compatible"), {123, 456}};
    larger.prefix.struct_size = sizeof(larger);
    if (edgeflow::parse_engine_config(&larger.prefix, output) != EF_OK ||
        output.storage_root != "future-compatible") return 7;

    bad = valid_config("root");
    bad.struct_version = EF_ENGINE_CONFIG_VERSION + 1;
    if (!parse_fails_without_changing_output(&bad, EF_NOT_SUPPORTED)) return 8;
    bad = valid_config("root");
    bad.max_sessions = 0;
    if (!parse_fails_without_changing_output(&bad, EF_INVALID_ARGUMENT)) return 9;
    bad = valid_config(nullptr);
    if (!parse_fails_without_changing_output(&bad, EF_INVALID_ARGUMENT)) return 10;
    bad = valid_config("");
    if (!parse_fails_without_changing_output(&bad, EF_INVALID_ARGUMENT)) return 11;
    bad = valid_config("root");
    bad.flags = 1;
    if (!parse_fails_without_changing_output(&bad, EF_NOT_SUPPORTED)) return 12;

    const ef_status_t allocation_status = edgeflow::error::boundary(
        []() -> ef_status_t { throw std::bad_alloc(); });
    if (allocation_status != EF_OUT_OF_MEMORY) return 13;

    return 0;
}
