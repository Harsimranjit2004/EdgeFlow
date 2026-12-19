#include "version.h"

namespace edgeflow {

namespace {

constexpr char kVersion[] = "0.1.0-dev";

}

const char* version() noexcept {
    return kVersion;
}

}
