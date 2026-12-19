#pragma once

#include <memory>

#include "buffer/buffer.h"
#include "tensor/tensor_spec.h"

namespace edgeflow{

class ExecutionInterface{

public:
    virtual ~ExecutionInterface() = default;
    virtual const TensorSpec& input_spec() const noexcept = 0;
    virtual const TensorSpec& output_spec() const noexcept = 0;

    virtual void warm() = 0;

    virtual std::shared_ptr<Buffer> execute(
        const Buffer& input
    ) = 0;

};
}
