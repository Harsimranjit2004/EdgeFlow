#include "error/error.h"
#include "error/exception_boundary.h"

#include <atomic>
#include <cstring>
#include <new>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

bool equals(const char* actual, const char* expected) {
    return actual != nullptr && std::strcmp(actual, expected) == 0;
}

}  // namespace

int main() {
    using namespace edgeflow::error;

    const struct {
        ef_status_t status;
        const char* description;
    } statuses[] = {
        {EF_OK, "Success"},
        {EF_INVALID_ARGUMENT, "Invalid argument"},
        {EF_INVALID_HANDLE, "Invalid handle"},
        {EF_OUT_OF_MEMORY, "Out of memory"},
        {EF_NOT_FOUND, "Not found"},
        {EF_NOT_SUPPORTED, "Not supported"},
        {EF_INVALID_STATE, "Invalid state"},
        {EF_RESOURCE_EXHAUSTED, "Resource exhausted"},
        {EF_CANCELLED, "Cancelled"},
        {EF_TIMEOUT, "Timeout"},
        {EF_RUNTIME_ERROR, "Runtime error"},
        {EF_INTERNAL_ERROR, "Internal error"},
    };
    for (const auto& entry : statuses) {
        if (!equals(status_string(entry.status), entry.description)) return 1;
    }
    if (!equals(status_string(static_cast<ef_status_t>(9876)), "Unknown status")) return 2;

    if (set(EF_INVALID_ARGUMENT, "Explicit diagnostic") != EF_INVALID_ARGUMENT ||
        !equals(message(), "Explicit diagnostic")) return 3;
    clear();
    if (message()[0] != '\0') return 4;

    set(EF_NOT_FOUND, nullptr);
    if (!equals(message(), "Not found")) return 5;

    const std::string oversized(kMessageCapacity + 128, 'x');
    set(EF_INTERNAL_ERROR, oversized.c_str());
    if (std::strlen(message()) != kMessageCapacity - 1) return 6;
    if (message()[kMessageCapacity - 1] != '\0') return 7;

    auto status = boundary([]() -> ef_status_t { throw std::bad_alloc(); });
    if (status != EF_OUT_OF_MEMORY || !equals(message(), "Memory allocation failed")) return 8;

    status = boundary([]() -> ef_status_t {
        throw std::invalid_argument("bad argument details");
    });
    if (status != EF_INVALID_ARGUMENT || !equals(message(), "bad argument details")) return 9;

    status = boundary([]() -> ef_status_t { throw std::runtime_error("runtime details"); });
    if (status != EF_INTERNAL_ERROR || !equals(message(), "runtime details")) return 10;

    status = boundary([]() -> ef_status_t { throw 42; });
    if (status != EF_INTERNAL_ERROR || !equals(message(), "Unknown internal exception")) return 11;

    set(EF_RUNTIME_ERROR, "previous failure");
    status = boundary([]() -> ef_status_t { return EF_OK; });
    if (status != EF_OK || message()[0] != '\0') return 12;

    std::atomic<bool> thread_a_ready{false};
    std::atomic<bool> thread_b_ready{false};
    std::atomic<bool> thread_a_ok{false};
    std::atomic<bool> thread_b_ok{false};
    std::atomic<bool> release_threads{false};
    std::thread thread_a([&] {
        set(EF_INTERNAL_ERROR, "thread A diagnostic");
        thread_a_ready.store(true, std::memory_order_release);
        while (!release_threads.load(std::memory_order_acquire)) std::this_thread::yield();
        thread_a_ok.store(equals(message(), "thread A diagnostic"), std::memory_order_release);
    });
    std::thread thread_b([&] {
        set(EF_INVALID_ARGUMENT, "thread B diagnostic");
        thread_b_ready.store(true, std::memory_order_release);
        while (!release_threads.load(std::memory_order_acquire)) std::this_thread::yield();
        thread_b_ok.store(equals(message(), "thread B diagnostic"), std::memory_order_release);
    });
    while (!thread_a_ready.load(std::memory_order_acquire) ||
           !thread_b_ready.load(std::memory_order_acquire)) std::this_thread::yield();
    release_threads.store(true, std::memory_order_release);
    thread_a.join();
    thread_b.join();
    if (!thread_a_ok.load(std::memory_order_acquire) ||
        !thread_b_ok.load(std::memory_order_acquire)) return 13;

    return 0;
}
