#include "handle_table.h"
#include "handle_types.h"

#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace edgeflow {

HandleId HandleTable::insert(
    std::shared_ptr<HandleObject> object
) {
    if (!object) {
        throw std::invalid_argument(
            "Cannot register a null object"
        );
    }

    const auto type = object->type();

    std::lock_guard<std::mutex> lock(mutex_);

    if (next_id_ == kInvalidHandle) {
        throw std::overflow_error("Handle ID space exhausted");
    }

    const HandleId id = next_id_;

    entries_.emplace(
        id,
        Entry{type, object}
    );

    if (next_id_ == std::numeric_limits<HandleId>::max()) {
        next_id_ = kInvalidHandle;
    } else {
        ++next_id_;
    }

    return id;
}
std::shared_ptr<HandleObject>
HandleTable::lookup(
    HandleId id,
    HandleType expected_type
) const {
    if(id == kInvalidHandle){
        return nullptr;
    }

    std::lock_guard<std::mutex> lock(mutex_);

    auto it = entries_.find(id);
    if(it == entries_.end()){
        return nullptr;
    }
    if(it->second.type != expected_type){
        return nullptr;
    }
    return it->second.object;
}

bool HandleTable::erase(
    HandleId id,
    HandleType expected_type
){
    std::shared_ptr<HandleObject> removed;
    {
        std::lock_guard<std::mutex> lock(mutex_);

        auto it = entries_.find(id);
        if(it == entries_.end()){
            return false;
        }
        if(it->second.type != expected_type){
            return false;
        }
        removed = std::move(it->second.object);
        entries_.erase(it);
    }
    removed.reset();
    return true;
}

std::size_t HandleTable::size() const {
    std::lock_guard<std::mutex> lock(mutex_);

    return entries_.size();
}
}
