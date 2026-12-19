#pragma once

#include "buffer.h"

#include <cstddef>
#include <memory>

namespace edgeflow {

using BufferReleaseCallback = void (*)(void*) noexcept;

class OutputOwner final {
public:
    explicit OutputOwner(std::shared_ptr<Buffer> buffer);

    OutputOwner(const OutputOwner&) = delete;
    OutputOwner& operator=(const OutputOwner&) = delete;
    OutputOwner(OutputOwner&&) = delete;
    OutputOwner& operator=(OutputOwner&&) = delete;

    const void* data() const noexcept;
    std::size_t size() const noexcept;

private:
    std::shared_ptr<Buffer> buffer_;
};

}  // namespace edgeflow

extern "C" void edgeflow_buffer_output_release(void* owner) noexcept;
