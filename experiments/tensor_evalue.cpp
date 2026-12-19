#include <executorch/runtime/core/exec_aten/exec_aten.h>
#include <executorch/runtime/core/evalue.h>
#include <executorch/runtime/platform/runtime.h>

#include <array>
#include <cstddef>
#include <iostream>
#include <vector>

int main() {
    using executorch::aten::ScalarType;
    using executorch::aten::Tensor;
    using executorch::aten::TensorImpl;
    using executorch::runtime::EValue;
    using executorch::runtime::TensorShapeDynamism;

    executorch::runtime::runtime_init();

    std::vector<float> data{1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f};
    std::array<TensorImpl::SizesType, 2> sizes{2, 3};
    std::array<TensorImpl::DimOrderType, 2> dim_order{0, 1};
    std::array<TensorImpl::StridesType, 2> strides{3, 1};

    TensorImpl impl(
        ScalarType::Float,
        static_cast<ssize_t>(sizes.size()),
        sizes.data(),
        data.data(),
        dim_order.data(),
        strides.data(),
        TensorShapeDynamism::STATIC);
    Tensor tensor(&impl);

    if (tensor.dim() != 2 || tensor.numel() != 6 ||
        tensor.nbytes() != data.size() * sizeof(float) ||
        tensor.scalar_type() != ScalarType::Float ||
        tensor.const_data_ptr<float>() != data.data() ||
        tensor.mutable_data_ptr<float>() != data.data()) {
        std::cerr << "Tensor metadata or data-pointer validation failed\n";
        return 1;
    }

    Tensor tensor_copy = tensor;
    if (tensor_copy.unsafeGetTensorImpl() != &impl ||
        tensor_copy.mutable_data_ptr<float>() != data.data()) {
        std::cerr << "Tensor copy did not preserve the shared implementation\n";
        return 1;
    }

    EValue value(tensor);
    if (!value.isTensor() ||
        value.toTensor().unsafeGetTensorImpl() != &impl ||
        value.toTensor().const_data_ptr<float>() != data.data()) {
        std::cerr << "EValue Tensor wrapping validation failed\n";
        return 1;
    }

    value.toTensor().mutable_data_ptr<float>()[0] = 42.0f;
    if (data[0] != 42.0f) {
        std::cerr << "Tensor/EValue unexpectedly copied numerical storage\n";
        return 1;
    }

    std::cout << "[OK] Tensor shape: [" << tensor.sizes()[0] << ", "
              << tensor.sizes()[1] << "]\n"
              << "[OK] Tensor numel: " << tensor.numel() << '\n'
              << "[OK] Tensor nbytes: " << tensor.nbytes() << '\n'
              << "[OK] Tensor data pointer: "
              << static_cast<const void*>(tensor.const_data_ptr<float>())
              << '\n'
              << "[OK] Tensor copy shares TensorImpl and data\n"
              << "[OK] EValue holds Tensor handle and shares data\n"
              << "Tensor/EValue experiment passed\n";
    return 0;
}
