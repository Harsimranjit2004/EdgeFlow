#include <executorch/runtime/core/hierarchical_allocator.h>
#include <executorch/runtime/platform/runtime.h>

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>

using executorch::runtime::HierarchicalAllocator;
using executorch::runtime::Span;

int main() {
    executorch::runtime::runtime_init();

    std::uint8_t buffer0[128]{};
    std::uint8_t buffer1[256]{};
    std::uint8_t buffer2[64]{};
    Span<std::uint8_t> spans[] = {
        Span<std::uint8_t>(buffer0, sizeof(buffer0)),
        Span<std::uint8_t>(buffer1, sizeof(buffer1)),
        Span<std::uint8_t>(buffer2, sizeof(buffer2)),
    };
    Span<Span<std::uint8_t>> buffers(spans, 3);
    HierarchicalAllocator allocator(buffers);

    auto check_success = [&](std::uint32_t id, std::size_t offset,
                             std::size_t size, void* expected,
                             const char* label) {
        auto result = allocator.get_offset_address(id, offset, size);
        if (!result.ok() || result.get() != expected) {
            std::cerr << "FAIL: " << label << "\n";
            return false;
        }
        std::cout << "PASS: " << label << '\n';
        return true;
    };
    auto check_failure = [&](std::uint32_t id, std::size_t offset,
                             std::size_t size, const char* label) {
        auto result = allocator.get_offset_address(id, offset, size);
        if (result.ok()) {
            std::cerr << "FAIL: " << label << " unexpectedly succeeded\n";
            return false;
        }
        std::cout << "PASS: " << label << " rejected (error "
                  << static_cast<std::uint32_t>(result.error()) << ")\n";
        return true;
    };

    bool passed = true;
    passed &= check_success(0, 0, 16, buffer0, "base address");
    passed &= check_success(0, 32, 16, buffer0 + 32, "offset resolution");
    passed &= check_success(1, 0, 256, buffer1, "entire buffer");
    passed &= check_success(2, 48, 16, buffer2 + 48, "exact boundary");
    passed &= check_failure(2, 48, 17, "beyond boundary");
    passed &= check_failure(3, 0, 16, "invalid index");
    passed &= check_failure(0, 129, 1, "invalid offset");
    passed &= check_failure(0, 0, 129, "oversized request");
    passed &= check_failure(
        0, std::numeric_limits<std::size_t>::max(), 2,
        "integer overflow");

    auto first = allocator.get_offset_address(0, 32, 16);
    auto second = allocator.get_offset_address(0, 32, 16);
    if (!first.ok() || !second.ok() || first.get() != second.get()) {
        std::cerr << "FAIL: repeated resolution\n";
        passed = false;
    } else {
        std::cout << "PASS: repeated resolution returns the same pointer\n";
    }

    if (!passed) {
        return 1;
    }
    std::cout << "HierarchicalAllocator experiment passed\n";
    return 0;
}
