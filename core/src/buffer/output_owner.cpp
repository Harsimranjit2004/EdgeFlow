#include "buffer/output_owner.h"

#include <stdexcept>
#include <type_traits>
#include <utility>

namespace edgeflow {

OutputOwner::OutputOwner(std::shared_ptr<Buffer> buffer)
    : buffer_(std::move(buffer)) {
    if (!buffer_) {
        throw std::invalid_argument("Output owner requires a Buffer");
    }
}

const void* OutputOwner::data() const noexcept {
    return buffer_->data();
}

std::size_t OutputOwner::size() const noexcept {
    return buffer_->size();
}

}  // namespace edgeflow

extern "C" void edgeflow_buffer_output_release(void* owner) noexcept {
    delete static_cast<edgeflow::OutputOwner*>(owner);
}

// The exported hook and the declared callback type must not drift apart: a
// language binding that stores a BufferReleaseCallback depends on this exact
// signature, including noexcept.
static_assert(
    std::is_same<
        decltype(&edgeflow_buffer_output_release),
        edgeflow::BufferReleaseCallback
    >::value,
    "edgeflow_buffer_output_release must match BufferReleaseCallback");
