#pragma once

#include "handle_types.h"

#include <memory>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <cstddef>

namespace edgeflow {

class HandleTable {
public:
    explicit HandleTable(HandleId first_id = 1)
        : next_id_(first_id) {
        if (first_id == kInvalidHandle) {
            throw std::invalid_argument("Handle IDs must start at a nonzero value");
        }
    }
    ~HandleTable() = default;

    HandleTable(const HandleTable&) = delete;

    HandleTable& operator=(
        const HandleTable&
    ) = delete;

    HandleTable(HandleTable&&) = delete;

    HandleTable& operator=(
        HandleTable&&
    ) = delete;

    HandleId insert(
        std::shared_ptr<HandleObject> object
    );

    std::shared_ptr<HandleObject> lookup(
        HandleId id,
        HandleType expected_type
    ) const;

    bool erase(
        HandleId id,
        HandleType expected_type
    );

    std::size_t size() const;

private:
    struct Entry {
        HandleType type;
        std::shared_ptr<HandleObject> object;
    };

    mutable std::mutex mutex_;

    std::unordered_map<
        HandleId,
        Entry
    > entries_;

    HandleId next_id_;
};

}
