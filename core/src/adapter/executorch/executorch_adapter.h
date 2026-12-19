#pragma once

#include "adapter/execution_interface.h"
#include "buffer/buffer.h"
#include "tensor/tensor_spec.h"

#include <cstddef>
#include <memory>
#include <string>

namespace edgeflow::adapter::executorch {

// The real ExecuTorch implementation of ExecutionInterface (ADR-0005).
//
// All ExecuTorch objects live in a private Impl so no ExecuTorch header or type
// appears in this header, in any EdgeFlow header, or across the C ABI. The
// adapter is synchronous and not thread-safe; Predictor serialises every call.
class ExecuTorchAdapter final : public ExecutionInterface {
public:
    // The runner's measured minimum for TinyCNN. Both are constructor
    // parameters so a larger model stays a configuration choice, not a rebuild.
    static constexpr std::size_t kDefaultMethodArenaBytes = 4u * 1024u * 1024u;
    static constexpr std::size_t kDefaultTempArenaBytes = 1u * 1024u * 1024u;

    explicit ExecuTorchAdapter(
        std::string model_path,
        std::string method_name = "forward",
        std::size_t method_arena_bytes = kDefaultMethodArenaBytes,
        std::size_t temp_arena_bytes = kDefaultTempArenaBytes);
    ~ExecuTorchAdapter() override;

    ExecuTorchAdapter(const ExecuTorchAdapter&) = delete;
    ExecuTorchAdapter& operator=(const ExecuTorchAdapter&) = delete;
    ExecuTorchAdapter(ExecuTorchAdapter&&) = delete;
    ExecuTorchAdapter& operator=(ExecuTorchAdapter&&) = delete;

    [[nodiscard]] const TensorSpec& input_spec() const noexcept override;
    [[nodiscard]] const TensorSpec& output_spec() const noexcept override;

    void warm() override;

    // Borrows the input for the duration of the call and returns an owned copy
    // of the output (ADR-0001). Throws error::StatusError on any failure.
    std::shared_ptr<Buffer> execute(const Buffer& input) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace edgeflow::adapter::executorch
