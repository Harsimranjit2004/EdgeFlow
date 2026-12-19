
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <limits>
#include <cassert>

class ArenaAllocator {
private:
    std::unique_ptr<std::uint8_t[]> buffer_;

    std::size_t capacity_;
    std::size_t offset_;

public:
    explicit ArenaAllocator(std::size_t capacity)
        : buffer_(std::make_unique<std::uint8_t[]>(capacity)),
          capacity_(capacity),
          offset_(0) {
    }

    // Disable copying
    ArenaAllocator(const ArenaAllocator&) = delete;
    ArenaAllocator& operator=(const ArenaAllocator&) = delete;

    // Disable moving
    ArenaAllocator(ArenaAllocator&&) = delete;
    ArenaAllocator& operator=(ArenaAllocator&&) = delete;

    void* allocate(
        std::size_t size,
        std::size_t alignment
    ) {
        // 1. Validate size
        if (size == 0) {
            return nullptr;
        }

        // 2. Validate alignment
        if (alignment == 0 ||
            (alignment & (alignment - 1)) != 0) {
            return nullptr;
        }

        // 3. Calculate remaining capacity
        std::size_t available = capacity_ - offset_;

        // 4. Check whether requested size fits
        if (size > available) {
            return nullptr;
        }

        // 5. Retrieve raw pointer
        std::uint8_t* raw_ptr = buffer_.get();

        // 6. Retrieve current allocation address
        std::uint8_t* current_ptr = raw_ptr + offset_;

        // 7. Convert pointer to integer address
        std::uintptr_t address =
            reinterpret_cast<std::uintptr_t>(current_ptr);

        // 8. Calculate alignment padding
        std::size_t padding =
            (alignment - (address % alignment)) % alignment;

        // 9. Check whether padding fits
        if (padding > available) {
            return nullptr;
        }

        // 10. Check whether size fits after padding
        if (size > available - padding) {
            return nullptr;
        }

        // 11. Calculate aligned allocation pointer
        std::uint8_t* allocation_ptr =
            current_ptr + padding;

        // 12. Advance allocation cursor
        offset_ += padding + size;

        // 13. Return allocated memory
        return allocation_ptr;
    }

    void reset() {
        offset_ = 0;
    }

    std::size_t used() const {
        return offset_;
    }

    std::size_t remaining() const {
        return capacity_ - offset_;
    }

    std::size_t capacity() const {
        return capacity_;
    }
};

int main() {
    ArenaAllocator arena(1024);

    // Test 1: Initial state
    assert(arena.capacity() == 1024);
    assert(arena.used() == 0);
    assert(arena.remaining() == 1024);

    // Test 2: Allocate 128 bytes
    void* ptr1 = arena.allocate(128, 1);

    assert(ptr1 != nullptr);
    assert(arena.used() == 128);

    // Test 3: Allocate 256 bytes
    void* ptr2 = arena.allocate(256, 1);

    assert(ptr2 != nullptr);
    assert(arena.used() == 384);

    // Test 4: Allocate 128 bytes
    void* ptr3 = arena.allocate(128, 1);

    assert(ptr3 != nullptr);
    assert(arena.used() == 512);

    // Test 5: Allocation exceeding capacity
    void* ptr4 = arena.allocate(513, 1);

    assert(ptr4 == nullptr);
    assert(arena.used() == 512);

    // Test 6: Allocate remaining capacity
    void* ptr5 = arena.allocate(512, 1);

    assert(ptr5 != nullptr);
    assert(arena.remaining() == 0);
    assert(arena.used() == 1024);

    // Test 7: Allocate when arena is full
    void* ptr6 = arena.allocate(1, 1);

    assert(ptr6 == nullptr);
    assert(arena.used() == 1024);

    // Test 8: Reset allocator
    arena.reset();

    assert(arena.used() == 0);
    assert(arena.remaining() == 1024);

    // Test 9: Aligned allocation
    void* ptr7 = arena.allocate(13, 1);
    void* ptr8 = arena.allocate(100, 16);

    assert(ptr7 != nullptr);
    assert(ptr8 != nullptr);

    std::uintptr_t aligned_address =
        reinterpret_cast<std::uintptr_t>(ptr8);

    assert(aligned_address % 16 == 0);

    std::size_t previous_offset = arena.used();

    // Test 10: Invalid alignment
    assert(arena.allocate(10, 3) == nullptr);
    assert(arena.used() == previous_offset);

    // Test 11: Zero alignment
    assert(arena.allocate(10, 0) == nullptr);
    assert(arena.used() == previous_offset);

    // Test 12: Zero-size allocation
    assert(arena.allocate(0, 1) == nullptr);
    assert(arena.used() == previous_offset);

    // Test 13: Integer overflow protection
    assert(
        arena.allocate(
            std::numeric_limits<std::size_t>::max(),
            1
        ) == nullptr
    );

    assert(arena.used() == previous_offset);

    // Test 14: Reset and reuse backing memory
    arena.reset();

    void* ptr9 = arena.allocate(128, 1);

    assert(ptr9 != nullptr);
    assert(ptr9 == ptr1);
    assert(arena.used() == 128);

    // Additional test: Verify independent memory regions
    arena.reset();

    auto* region1 = static_cast<std::uint8_t*>(
        arena.allocate(128, 1)
    );

    auto* region2 = static_cast<std::uint8_t*>(
        arena.allocate(128, 1)
    );

    assert(region1 != nullptr);
    assert(region2 != nullptr);

    for (std::size_t i = 0; i < 128; ++i) {
        region1[i] = 10;
        region2[i] = 20;
    }

    for (std::size_t i = 0; i < 128; ++i) {
        assert(region1[i] == 10);
        assert(region2[i] == 20);
    }

    std::cout << "All 14 tests passed successfully!\n";
    std::cout << "Memory isolation test passed!\n";

    std::cout << "Capacity: " << arena.capacity() << '\n';
    std::cout << "Used: " << arena.used() << '\n';
    std::cout << "Remaining: " << arena.remaining() << '\n';

    return 0;
}
