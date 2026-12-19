
#pragma once

#include <cstddef>
#include <memory>

#include "engine/handle_types.h"

namespace edgeflow {

class BufferAccess;

class Buffer final : public HandleObject {
public:
    static std::shared_ptr<Buffer> allocate(
        std::size_t size
    );

    static std::shared_ptr<Buffer> copy_from(
        const void* source,
        std::size_t size
    );

    ~Buffer() override = default;

    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;

    Buffer(Buffer&&) = delete;
    Buffer& operator=(Buffer&&) = delete;

    [[nodiscard]]
    HandleType type() const noexcept override;

    [[nodiscard]]
    std::size_t size() const noexcept;

    [[nodiscard]]
    const std::byte* data() const noexcept;

private:
    friend class BufferAccess;

    explicit Buffer(std::size_t size);

    [[nodiscard]]
    std::byte* mutable_data() noexcept;

    std::unique_ptr<std::byte[]> storage_;
    std::size_t size_;
};

class BufferAccess final {
public:
    BufferAccess() = delete;

    [[nodiscard]]
    static std::byte* mutable_data(
        Buffer& buffer
    ) noexcept;
};

}  // namespace edgeflow
