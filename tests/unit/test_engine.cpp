#include "engine/engine.h"

#include <stdexcept>
#include <utility>

int main() {
    edgeflow::EngineConfig config{3, "owned-root", 0};
    edgeflow::Engine engine(std::move(config));
    if (engine.type() != edgeflow::HandleType::Engine) return 1;
    if (engine.config().max_sessions != 3 ||
        engine.config().storage_root != "owned-root" ||
        engine.config().flags != 0) return 2;
    return 0;
}
