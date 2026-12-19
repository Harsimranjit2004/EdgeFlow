#include "engine/handle_table.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace edgeflow;

namespace {

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

class MockObject final : public HandleObject {
public:
    explicit MockObject(HandleType object_type, std::atomic<int>* destroyed = nullptr)
        : object_type_(object_type), destroyed_(destroyed) {}

    ~MockObject() override {
        if (destroyed_ != nullptr) destroyed_->fetch_add(1);
    }

    HandleType type() const noexcept override { return object_type_; }

private:
    HandleType object_type_;
    std::atomic<int>* destroyed_;
};

}  // namespace

int main() {
    try {
        HandleTable table;
        check(table.size() == 0, "new table is not empty");

        bool null_rejected = false;
        try {
            table.insert(nullptr);
        } catch (const std::invalid_argument&) {
            null_rejected = true;
        }
        check(null_rejected && table.size() == 0, "null object was not rejected safely");

        auto object = std::make_shared<MockObject>(HandleType::Engine);
        const HandleId first = table.insert(object);
        const HandleId second = table.insert(
            std::make_shared<MockObject>(HandleType::Buffer));
        check(first != kInvalidHandle && second != kInvalidHandle && first != second,
              "IDs are zero or not unique");
        check(table.size() == 2, "registration did not update size");

        auto acquired = table.lookup(first, HandleType::Engine);
        check(acquired.get() == object.get(), "lookup did not return registered object");
        check(!table.lookup(kInvalidHandle, HandleType::Engine), "zero handle was accepted");
        check(!table.lookup(first + 500, HandleType::Engine), "unknown handle was accepted");
        check(!table.lookup(first, HandleType::Predictor), "wrong-type lookup was accepted");

        check(!table.erase(first, HandleType::Predictor),
              "wrong-type removal was accepted");
        check(table.size() == 2 && table.lookup(first, HandleType::Engine),
              "wrong-type removal changed table contents");

        check(table.erase(first, HandleType::Engine), "valid handle removal failed");
        check(!table.lookup(first, HandleType::Engine), "stale handle lookup succeeded");
        check(!table.erase(first, HandleType::Engine), "double removal succeeded");
        check(acquired->type() == HandleType::Engine,
              "acquired reference did not outlive handle removal");
        const HandleId third = table.insert(std::make_shared<MockObject>(HandleType::Engine));
        check(third != first && third > second, "removed ID was reused");

        std::atomic<int> destroyed{0};
        std::weak_ptr<MockObject> weak_object;
        {
            HandleTable lifetime_table;
            auto owned = std::make_shared<MockObject>(HandleType::Engine, &destroyed);
            weak_object = owned;
            lifetime_table.insert(owned);
            owned.reset();
            check(!weak_object.expired(), "registry did not retain registered object");
        }
        check(weak_object.expired() && destroyed.load() == 1,
              "table destruction did not release its final object reference");

        constexpr std::size_t thread_count = 8;
        constexpr std::size_t objects_per_thread = 250;
        constexpr std::size_t total = thread_count * objects_per_thread;
        HandleTable concurrent_table;
        std::vector<HandleId> ids(total, kInvalidHandle);
        std::vector<std::thread> workers;
        workers.reserve(thread_count);

        for (std::size_t thread = 0; thread < thread_count; ++thread) {
            workers.emplace_back([&, thread] {
                for (std::size_t item = 0; item < objects_per_thread; ++item) {
                    const std::size_t index = thread * objects_per_thread + item;
                    ids[index] = concurrent_table.insert(
                        std::make_shared<MockObject>(HandleType::Buffer));
                    (void)concurrent_table.size();
                }
            });
        }
        for (auto& worker : workers) worker.join();
        check(concurrent_table.size() == total, "concurrent registration lost entries");
        check(std::all_of(ids.begin(), ids.end(), [](HandleId id) {
                  return id != kInvalidHandle;
              }), "concurrent registration returned invalid ID");
        auto sorted_ids = ids;
        std::sort(sorted_ids.begin(), sorted_ids.end());
        check(std::adjacent_find(sorted_ids.begin(), sorted_ids.end()) == sorted_ids.end(),
              "concurrent registration returned duplicate IDs");

        std::atomic<bool> start{false};
        std::atomic<bool> lookup_failed{false};
        workers.clear();
        for (std::size_t thread = 0; thread < thread_count; ++thread) {
            workers.emplace_back([&, thread] {
                while (!start.load(std::memory_order_acquire)) std::this_thread::yield();
                for (std::size_t index = thread; index < total; index += thread_count) {
                    auto found = concurrent_table.lookup(ids[index], HandleType::Buffer);
                    if (found && found->type() != HandleType::Buffer) {
                        lookup_failed.store(true, std::memory_order_relaxed);
                    }
                    if (!concurrent_table.erase(ids[index], HandleType::Buffer)) {
                        lookup_failed.store(true, std::memory_order_relaxed);
                    }
                    (void)concurrent_table.size();
                }
            });
        }
        workers.emplace_back([&] {
            start.store(true, std::memory_order_release);
            for (std::size_t i = 0; i < total * 4; ++i) {
                (void)concurrent_table.size();
                const HandleId id = ids[i % total];
                auto found = concurrent_table.lookup(id, HandleType::Buffer);
                if (found && found->type() != HandleType::Buffer) {
                    lookup_failed.store(true, std::memory_order_relaxed);
                }
            }
        });
        for (auto& worker : workers) worker.join();
        check(!lookup_failed.load(), "concurrent lookup/removal/size operation failed");
        check(concurrent_table.size() == 0, "concurrent removals left entries behind");

        HandleTable exhausted(std::numeric_limits<HandleId>::max());
        const HandleId maximum_id = exhausted.insert(
            std::make_shared<MockObject>(HandleType::Run));
        check(maximum_id == std::numeric_limits<HandleId>::max(),
              "maximum valid ID was not assigned");
        bool exhaustion_reported = false;
        try {
            exhausted.insert(std::make_shared<MockObject>(HandleType::Run));
        } catch (const std::overflow_error&) {
            exhaustion_reported = true;
        }
        check(exhaustion_reported && exhausted.size() == 1,
              "ID exhaustion wrapped or changed registry");

        bool zero_start_rejected = false;
        try {
            HandleTable invalid(kInvalidHandle);
        } catch (const std::invalid_argument&) {
            zero_start_rejected = true;
        }
        check(zero_start_rejected, "zero initial ID was accepted");
    } catch (const std::exception& error) {
        std::cerr << "HandleTable test failed: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
