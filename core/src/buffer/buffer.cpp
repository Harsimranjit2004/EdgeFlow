
#include "buffer/buffer.h"

#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>

namespace edgeflow {

namespace {

void validate_size(std::size_t size) {
    if (size == 0) {
        throw std::invalid_argument(
            "Buffer size must be greater than zero"
        );
    }

    constexpr auto max_size =
        static_cast<std::size_t>(
            std::numeric_limits<std::ptrdiff_t>::max()
        );

    if (size > max_size) {
        throw std::bad_alloc{};
    }
}

}  // namespace

Buffer::Buffer(std::size_t size)
    : storage_(std::make_unique<std::byte[]>(size)),
      size_(size) {
}

std::shared_ptr<Buffer> Buffer::allocate(
    std::size_t size
) {
    validate_size(size);

    return std::shared_ptr<Buffer>(
        new Buffer(size)
    );
}

std::shared_ptr<Buffer> Buffer::copy_from(
    const void* source,
    std::size_t size
) {
    if (source == nullptr) {
        throw std::invalid_argument(
            "Buffer source must not be null"
        );
    }

    auto buffer = allocate(size);

    std::memcpy(
        buffer->mutable_data(),
        source,
        size
    );

    return buffer;
}

HandleType Buffer::type() const noexcept {
    return HandleType::Buffer;
}

std::size_t Buffer::size() const noexcept {
    return size_;
}

const std::byte* Buffer::data() const noexcept {
    return storage_.get();
}

std::byte* Buffer::mutable_data() noexcept {
    return storage_.get();
}

std::byte* BufferAccess::mutable_data(
    Buffer& buffer
) noexcept {
    return buffer.mutable_data();
}

}  // namespace edgeflow
