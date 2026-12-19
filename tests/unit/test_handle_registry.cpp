#include "api/handle_registry.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>
#include <unordered_set>
#include <vector>

namespace {

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

std::shared_ptr<edgeflow::Engine> make_engine(const char* path = "registry-root") {
    return std::make_shared<edgeflow::Engine>(
        edgeflow::EngineConfig{2, path, 0});
}

}  // namespace

int main() {
    using namespace edgeflow;
    using namespace edgeflow::api;
    try {
        check(active_engine_count() == 0, "registry did not start empty");
        check(active_buffer_count() == 0, "Buffer registry did not start empty");
        const auto retired_buffers_before = retired_buffer_token_count();
        auto buffer = Buffer::allocate(8);
        ef_buf_t* buffer_handle = register_buffer(buffer);
        check(buffer_handle != nullptr && acquire_buffer(buffer_handle) == buffer,
              "Buffer registration/acquisition failed");
        check(!acquire_buffer(nullptr), "null Buffer handle was acquired");
        check(!acquire_buffer(reinterpret_cast<ef_buf_t*>(uintptr_t{0x12345})),
              "unknown Buffer handle was acquired");

        auto held_buffer = acquire_buffer(buffer_handle);
        std::atomic<bool> begin_buffer_race{false};
        std::atomic<bool> buffer_race_failed{false};
        std::thread buffer_acquirer([&] {
            while (!begin_buffer_race.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
            for (int i = 0; i < 1000; ++i) {
                auto acquired_during_release = acquire_buffer(buffer_handle);
                if (acquired_during_release && acquired_during_release->size() != 8) {
                    buffer_race_failed.store(true, std::memory_order_relaxed);
                }
            }
        });
        begin_buffer_race.store(true, std::memory_order_release);
        check(release_buffer(buffer_handle), "Buffer release failed");
        buffer_acquirer.join();
        check(!buffer_race_failed.load(), "concurrent Buffer acquisition/release failed");
        check(!acquire_buffer(buffer_handle), "stale Buffer handle was acquired");
        check(!release_buffer(buffer_handle), "double Buffer release succeeded");
        check(held_buffer && held_buffer->size() == 8,
              "acquired Buffer did not survive registry removal");
        held_buffer.reset();
        buffer.reset();
        check(active_buffer_count() == 0, "Buffer registry did not return to empty");
        check(retired_buffer_token_count() == retired_buffers_before + 1,
              "retired Buffer token was not retained");
        check(retained_buffer_token_bytes() >= retired_buffer_token_count(),
              "Buffer token payload accounting is too small");
        const std::size_t retired_before = retired_engine_token_count();
        check(register_engine(nullptr) == nullptr, "null Engine registration succeeded");
        check(active_engine_count() == 0 &&
              retired_engine_token_count() == retired_before,
              "failed registration changed registry state");

        char caller_path[] = "caller-owned-path";
        auto engine = std::make_shared<Engine>(EngineConfig{2, caller_path, 0});
        ef_engine_t* first = register_engine(engine);
        check(first != nullptr && acquire_engine(first) == engine,
              "valid Engine registration/acquisition failed");
        check(!acquire_buffer(reinterpret_cast<ef_buf_t*>(first)),
              "Engine handle was acquired as Buffer");
        caller_path[0] = 'X';
        check(acquire_engine(first)->config().storage_root == "caller-owned-path",
              "Engine did not own a copy of configuration string");
        check(!acquire_engine(nullptr), "null public token was acquired");
        check(!acquire_engine(reinterpret_cast<ef_engine_t*>(uintptr_t{0x12345})),
              "unknown public token was acquired");

        ef_engine_t* second = register_engine(make_engine());
        check(second != nullptr && second != first && active_engine_count() == 2,
              "multiple engines did not receive unique active tokens");

        auto outstanding = acquire_engine(first);
        check(release_engine(first), "valid token release failed");
        check(!acquire_engine(first), "released token remained acquirable");
        check(!release_engine(first), "double token release succeeded");
        check(outstanding && outstanding->type() == HandleType::Engine,
              "outstanding Engine reference did not survive token release");
        outstanding.reset();
        check(release_engine(second), "second token release failed");
        check(active_engine_count() == 0, "registry did not return to empty");
        check(retired_engine_token_count() == retired_before + 2,
              "retired tokens were not retained");
        check(retained_engine_token_bytes() >= retired_engine_token_count(),
              "retained token payload accounting is too small");


        constexpr std::size_t threads = 8;
        constexpr std::size_t per_thread = 125;
        constexpr std::size_t count = threads * per_thread;
        std::vector<ef_engine_t*> handles(count, nullptr);
        std::vector<std::thread> workers;
        for (std::size_t t = 0; t < threads; ++t) {
            workers.emplace_back([&, t] {
                for (std::size_t i = 0; i < per_thread; ++i) {
                    handles[t * per_thread + i] = register_engine(make_engine());
                }
            });
        }
        for (auto& worker : workers) worker.join();
        check(active_engine_count() == count, "concurrent registrations lost entries");
        check(std::all_of(handles.begin(), handles.end(), [](ef_engine_t* h) {
                  return h != nullptr;
              }), "concurrent registration returned null token");
        const std::unordered_set<ef_engine_t*> unique_handles(
            handles.begin(), handles.end());
        check(unique_handles.size() == handles.size(),
              "public token address was reused or duplicated");

        std::atomic<bool> start{false};
        std::atomic<bool> failure{false};
        workers.clear();
        for (std::size_t t = 0; t < threads; ++t) {
            workers.emplace_back([&, t] {
                while (!start.load(std::memory_order_acquire)) std::this_thread::yield();
                for (std::size_t i = t; i < count; i += threads) {
                    auto held = acquire_engine(handles[i]);
                    if (!held || held->type() != HandleType::Engine) {
                        failure.store(true, std::memory_order_relaxed);
                    }
                    if (!release_engine(handles[i])) {
                        failure.store(true, std::memory_order_relaxed);
                    }
                    if (active_engine_count() > count) {
                        failure.store(true, std::memory_order_relaxed);
                    }
                }
            });
        }
        workers.emplace_back([&] {
            start.store(true, std::memory_order_release);
            for (std::size_t i = 0; i < count * 4; ++i) {
                auto held = acquire_engine(handles[i % count]);
                if (held && held->type() != HandleType::Engine) {
                    failure.store(true, std::memory_order_relaxed);
                }
                (void)active_engine_count();
            }
        });
        for (auto& worker : workers) worker.join();
        check(!failure.load(), "concurrent acquire/release failed");
        check(active_engine_count() == 0, "concurrent release left active engines");

        const auto retired_buffer_start = retired_buffer_token_count();
        const auto buffer_bytes_start = retained_buffer_token_bytes();
        for (std::size_t i = 0; i < 1000; ++i) {
            ef_buf_t* token = register_buffer(Buffer::allocate(16));
            check(token != nullptr && release_buffer(token),
                  "Buffer handle lifecycle stress failed");
        }
        check(active_buffer_count() == 0, "Buffer stress left active registrations");
        check(retired_buffer_token_count() == retired_buffer_start + 1000,
              "Buffer stress retained-token count incorrect");
        check(retained_buffer_token_bytes() >= buffer_bytes_start,
              "Buffer token bytes unexpectedly decreased");
        std::cout << "Buffer registry metrics: active=" << active_buffer_count()
                  << ", retired_tokens=" << retired_buffer_token_count()
                  << ", retained_token_payload_bytes="
                  << retained_buffer_token_bytes() << '\n';

        const auto retired_start = retired_engine_token_count();
        const auto bytes_start = retained_engine_token_bytes();
        for (std::size_t i = 0; i < 1000; ++i) {
            ef_engine_t* token = register_engine(make_engine());
            check(token != nullptr && release_engine(token), "stress lifecycle failed");
        }
        check(active_engine_count() == 0, "stress lifecycle leaked active entries");
        check(retired_engine_token_count() == retired_start + 1000,
              "stress retired-token count incorrect");
        check(retained_engine_token_bytes() >= bytes_start,
              "retained token bytes unexpectedly decreased");
        std::cout << "Registry lifecycle metrics: active=" << active_engine_count()
                  << ", retired_tokens=" << retired_engine_token_count()
                  << ", retained_token_payload_bytes="
                  << retained_engine_token_bytes() << '\n';
    } catch (const std::exception& error) {
        std::cerr << "Handle registry test failed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
