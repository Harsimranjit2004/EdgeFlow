#include <executorch/runtime/core/memory_allocator.h>
#include <executorch/runtime/platform/runtime.h>

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>

int main() {
    executorch::runtime::runtime_init();

    constexpr std::uint32_t capacity = 1024;
    auto backing = std::make_unique<std::uint8_t[]>(capacity);
    executorch::runtime::MemoryAllocator allocator(capacity, backing.get());

    void* first = allocator.allocate(128, 1);
    void* second = allocator.allocate(256, 1);
    if (first == nullptr || second == nullptr) {
        std::cerr << "Initial allocations unexpectedly failed\n";
        return 1;
    }

    const auto address_difference =
        reinterpret_cast<std::uintptr_t>(second) -
        reinterpret_cast<std::uintptr_t>(first);
    std::cout << "First allocation:  " << first << '\n'
              << "Second allocation: " << second << '\n'
              << "Address difference: " << address_difference << " bytes\n"
              << "Used: " << allocator.used_size()
              << ", free: " << allocator.free_size() << '\n';
    if (address_difference != 128) {
        std::cerr << "Unexpected spacing for alignment-1 allocations\n";
        return 1;
    }

    void* odd_sized = allocator.allocate(13, 1);
    void* aligned = allocator.allocate(32, 16);
    if (odd_sized == nullptr || aligned == nullptr) {
        std::cerr << "Odd-sized/aligned allocations unexpectedly failed\n";
        return 1;
    }
    const auto aligned_address = reinterpret_cast<std::uintptr_t>(aligned);
    std::cout << "13-byte allocation: " << odd_sized << '\n'
              << "16-byte-aligned allocation: " << aligned << '\n';
    if (aligned_address % 16 != 0) {
        std::cerr << "Allocator returned a misaligned address\n";
        return 1;
    }

    void* insufficient = allocator.allocate(capacity, 1);
    if (insufficient != nullptr) {
        std::cerr << "Insufficient-memory allocation unexpectedly succeeded\n";
        return 1;
    }
    std::cout << "Insufficient-memory request returned nullptr as documented\n";

    allocator.reset();
    if (allocator.used_size() != 0) {
        std::cerr << "Reset did not clear the allocation cursor\n";
        return 1;
    }
    void* reused = allocator.allocate(128, 1);
    if (reused != backing.get()) {
        std::cerr << "Reset allocator did not reuse the backing buffer\n";
        return 1;
    }
    std::cout << "Reset reused backing storage at " << reused << '\n'
              << "ExecuTorch MemoryAllocator experiment passed\n";
    return 0;
}
