#include <cassert>
#include <cstring>

#include "edgeflow/edgeflow.h"

int main() {
    const char* version = ef_version();
    assert(version != nullptr);
    assert(std::strcmp(version, "0.1.0") == 0);
    return 0;
}
