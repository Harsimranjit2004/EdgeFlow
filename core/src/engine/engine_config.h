#pragma once

#include <cstdint>
#include <string>

#include <edgeflow/ef_types.h>
#include <edgeflow/ef_status.h>

namespace edgeflow {

struct EngineConfig {
    std::uint32_t max_sessions = 0;
    std::string storage_root;
    std::uint32_t flags = 0;
};

ef_status_t parse_engine_config(
    const ef_engine_config_t* input,
    EngineConfig& output
);

}
