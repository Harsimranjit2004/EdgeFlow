#include "buffer/buffer.h"
#include "buffer/output_owner.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

}  // namespace

int main() {
    using edgeflow::Buffer;
    try {
        auto allocated = Buffer::allocate(16);
        check(allocated->size() == 16, "incorrect logical size");
        check(allocated->type() == edgeflow::HandleType::Buffer,
              "incorrect handle type");
        const auto* bytes = allocated->data();
        check(bytes != nullptr, "allocation returned null storage");
        for (std::size_t i = 0; i < allocated->size(); ++i) {
            check(bytes[i] == std::byte{0}, "allocated memory was not zero-initialized");
        }
        check(reinterpret_cast<std::uintptr_t>(bytes) % alignof(std::max_align_t) == 0,
              "allocation is not suitably aligned");

        bool zero_rejected = false;
        try { (void)Buffer::allocate(0); }
        catch (const std::invalid_argument&) { zero_rejected = true; }
        check(zero_rejected, "zero-sized allocation was accepted");

        if (std::numeric_limits<std::size_t>::max() >
            static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max())) {
            bool oversized_rejected = false;
            try {
                (void)Buffer::allocate(
                    static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()) + 1);
            } catch (const std::exception&) { oversized_rejected = true; }
            check(oversized_rejected, "oversized allocation was accepted");
        }

        bool null_rejected = false;
        try { (void)Buffer::copy_from(nullptr, 4); }
        catch (const std::invalid_argument&) { null_rejected = true; }
        check(null_rejected, "null copy source was accepted");

        std::array<std::uint32_t, 4> source{{1, 2, 3, 4}};
        auto copied = Buffer::copy_from(source.data(), sizeof(source));
        source[0] = 99;
        std::array<std::uint32_t, 4> result{};
        std::memcpy(result.data(), copied->data(), copied->size());
        check(result == std::array<std::uint32_t, 4>{{1, 2, 3, 4}},
              "copy was not independent of source");
        check(copied != allocated && copied->data() != allocated->data(),
              "allocations unexpectedly share storage");

        std::weak_ptr<Buffer> lifetime = copied;
        auto acquired = copied;
        copied.reset();
        check(!lifetime.expired(), "shared reference did not preserve Buffer");
        acquired.reset();
        check(lifetime.expired(), "final reference did not release Buffer");

        float simulated_runtime[4] = {3.f, 5.f, 7.f, 9.f};
        auto owned_output = Buffer::copy_from(simulated_runtime, sizeof(simulated_runtime));
        auto* callback_owner = new edgeflow::OutputOwner(owned_output);
        std::weak_ptr<Buffer> output_lifetime = owned_output;
        owned_output.reset();
        simulated_runtime[0] = -100.f;
        float retained[4]{};
        std::memcpy(retained, callback_owner->data(), sizeof(retained));
        check(retained[0] == 3.f && retained[3] == 9.f,
              "output changed when simulated runtime memory was reused");
        check(!output_lifetime.expired(), "output callback ownership setup failed");
        edgeflow_buffer_output_release(callback_owner);
        check(output_lifetime.expired(), "release callback did not release output Buffer");

        for (std::size_t i = 0; i < 10000; ++i) {
            auto cycle = Buffer::allocate(32);
            check(cycle->size() == 32, "allocation stress cycle failed");
        }

        auto single = Buffer::allocate(1);
        check(single->size() == 1, "one-byte allocation reported the wrong size");
        check(single->data() != nullptr, "one-byte allocation returned null storage");

        bool zero_copy_rejected = false;
        try { (void)Buffer::copy_from(source.data(), 0); }
        catch (const std::invalid_argument&) { zero_copy_rejected = true; }
        check(zero_copy_rejected, "zero-length copy was accepted");

        // Independent allocation/release from several threads. The claim under
        // test is memory safety, not throughput: each thread owns its buffers.
        std::atomic<int> alloc_failures{0};
        std::vector<std::thread> allocators;
        for (int t = 0; t < 4; ++t) {
            allocators.emplace_back([&alloc_failures]() {
                for (int i = 0; i < 1000; ++i) {
                    auto worker_buffer = Buffer::allocate(64);
                    if (worker_buffer->size() != 64 || worker_buffer->data() == nullptr) {
                        ++alloc_failures;
                    }
                }
            });
        }
        for (auto& worker : allocators) worker.join();
        check(alloc_failures.load() == 0, "concurrent allocate/release failed");

        // Concurrent immutable reads of one shared buffer. Shared ownership
        // keeps the bytes alive; it says nothing about mutation, which is why
        // there is no concurrent-write case here.
        auto shared = Buffer::copy_from(source.data(), sizeof(source));
        std::atomic<int> read_failures{0};
        std::vector<std::thread> readers;
        for (int t = 0; t < 4; ++t) {
            readers.emplace_back([&read_failures, shared, expected = source]() {
                for (int i = 0; i < 1000; ++i) {
                    std::array<std::uint32_t, 4> observed{};
                    std::memcpy(observed.data(), shared->data(), shared->size());
                    if (observed != expected) ++read_failures;
                }
            });
        }
        for (auto& reader : readers) reader.join();
        check(read_failures.load() == 0, "concurrent reads disagreed with the buffer contents");
        check(shared.use_count() == 1, "worker references outlived the read phase");

        std::cout << "Buffer tests passed: allocation_cycles=10000\n";
    } catch (const std::exception& error) {
        std::cerr << "Buffer test failed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
