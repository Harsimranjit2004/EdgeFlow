#pragma once

#include <cstdint>

namespace edgeflow {

using HandleId = std::uint64_t;

constexpr HandleId kInvalidHandle = 0;

enum class HandleType : std::uint8_t {
    Engine,
    Predictor,
    Buffer,
    Run
};

class HandleObject {
public:
    virtual ~HandleObject() = default;

    virtual HandleType type() const noexcept = 0;
};

}
