#include "handle_registry.h"

#include "engine/handle_table.h"


#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

// These private definitions make each public opaque pointer an allocated token.
// Registry code never dereferences a handle supplied by a caller.
struct ef_engine {
    unsigned char reserved;
};

struct ef_buf {
    unsigned char reserved;
};

struct ef_predictor {
    unsigned char reserved;
};

struct ef_run {
    unsigned char reserved;
};

namespace edgeflow::api {
namespace {

class Registry final {
public:
    ef_engine_t* add(std::shared_ptr<Engine> engine) {
        if (!engine) return nullptr;
        auto token = std::make_unique<ef_engine>(ef_engine{0});
        ef_engine_t* public_handle = token.get();

        std::lock_guard<std::mutex> lock(mutex_);
        // Reserve token ownership before changing the HandleTable. The final
        // push is then non-allocating; no published token can be freed/reused.
        retired_tokens_.reserve(retired_tokens_.size() + 1);
        const HandleId id = handles_.insert(engine);
        try {
            const auto inserted = active_.emplace(public_handle, id);
            if (!inserted.second) {
                handles_.erase(id, HandleType::Engine);
                return nullptr;
            }
        } catch (...) {
            handles_.erase(id, HandleType::Engine);
            throw;
        }
        retired_tokens_.push_back(std::move(token));

        return public_handle;
    }

    std::shared_ptr<Engine> acquire(ef_engine_t* handle) {
        if (handle == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = active_.find(handle);
        if (found == active_.end()) return nullptr;
        auto object = handles_.lookup(found->second, HandleType::Engine);
        return std::dynamic_pointer_cast<Engine>(std::move(object));
    }

    bool release(ef_engine_t* handle) {
        if (handle == nullptr) return false;
        HandleId id = kInvalidHandle;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto found = active_.find(handle);
            if (found == active_.end()) return false;
            id = found->second;
            active_.erase(found);
        }
        // Destroying the registry's shared reference happens outside mutex_.
        return handles_.erase(id, HandleType::Engine);
    }

    ef_buf_t* add_buffer(std::shared_ptr<Buffer> buffer) {
        if (!buffer) return nullptr;
        auto token = std::make_unique<ef_buf>(ef_buf{0});
        ef_buf_t* public_handle = token.get();

        std::lock_guard<std::mutex> lock(mutex_);
        retired_buffer_tokens_.reserve(retired_buffer_tokens_.size() + 1);
        const HandleId id = handles_.insert(buffer);
        try {
            const auto inserted = active_buffers_.emplace(public_handle, id);
            if (!inserted.second) {
                handles_.erase(id, HandleType::Buffer);
                return nullptr;
            }
        } catch (...) {
            handles_.erase(id, HandleType::Buffer);
            throw;
        }
        retired_buffer_tokens_.push_back(std::move(token));
        return public_handle;
    }

    std::shared_ptr<Buffer> acquire_buffer(ef_buf_t* handle) {
        if (handle == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = active_buffers_.find(handle);
        if (found == active_buffers_.end()) return nullptr;
        auto object = handles_.lookup(found->second, HandleType::Buffer);
        return std::dynamic_pointer_cast<Buffer>(std::move(object));
    }

    bool release_buffer(ef_buf_t* handle) {
        if (handle == nullptr) return false;
        HandleId id = kInvalidHandle;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto found = active_buffers_.find(handle);
            if (found == active_buffers_.end()) return false;
            id = found->second;
            active_buffers_.erase(found);
        }
        return handles_.erase(id, HandleType::Buffer);
    }

    ef_predictor_t* add_predictor(std::shared_ptr<Predictor> predictor) {
        if (!predictor) return nullptr;
        auto token = std::make_unique<ef_predictor>(ef_predictor{0});
        ef_predictor_t* public_handle = token.get();

        std::lock_guard<std::mutex> lock(mutex_);
        retired_predictor_tokens_.reserve(retired_predictor_tokens_.size() + 1);
        const HandleId id = handles_.insert(predictor);
        try {
            const auto inserted = active_predictors_.emplace(public_handle, id);
            if (!inserted.second) {
                handles_.erase(id, HandleType::Predictor);
                return nullptr;
            }
        } catch (...) {
            handles_.erase(id, HandleType::Predictor);
            throw;
        }
        retired_predictor_tokens_.push_back(std::move(token));
        return public_handle;
    }

    // Returns a strong reference, so an in-flight call keeps the predictor alive
    // even if the caller releases the handle on another thread meanwhile.
    std::shared_ptr<Predictor> acquire_predictor(ef_predictor_t* handle) {
        if (handle == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = active_predictors_.find(handle);
        if (found == active_predictors_.end()) return nullptr;
        auto object = handles_.lookup(found->second, HandleType::Predictor);
        return std::dynamic_pointer_cast<Predictor>(std::move(object));
    }

    bool release_predictor(ef_predictor_t* handle) {
        if (handle == nullptr) return false;
        HandleId id = kInvalidHandle;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto found = active_predictors_.find(handle);
            if (found == active_predictors_.end()) return false;
            id = found->second;
            active_predictors_.erase(found);
        }
        // Destruction runs outside mutex_; it may release the engine reference.
        return handles_.erase(id, HandleType::Predictor);
    }

    ef_run_t* add_run(std::shared_ptr<Run> run) {
        if (!run) return nullptr;
        auto token = std::make_unique<ef_run>(ef_run{0});
        ef_run_t* public_handle = token.get();

        std::lock_guard<std::mutex> lock(mutex_);
        retired_run_tokens_.reserve(retired_run_tokens_.size() + 1);
        const HandleId id = handles_.insert(run);
        try {
            const auto inserted = active_runs_.emplace(public_handle, id);
            if (!inserted.second) {
                handles_.erase(id, HandleType::Run);
                return nullptr;
            }
        } catch (...) {
            handles_.erase(id, HandleType::Run);
            throw;
        }
        retired_run_tokens_.push_back(std::move(token));
        return public_handle;
    }

    // A strong reference: an API call in flight keeps the run alive even if the
    // caller releases the handle on another thread meanwhile.
    std::shared_ptr<Run> acquire_run(ef_run_t* handle) {
        if (handle == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = active_runs_.find(handle);
        if (found == active_runs_.end()) return nullptr;
        auto object = handles_.lookup(found->second, HandleType::Run);
        return std::dynamic_pointer_cast<Run>(std::move(object));
    }

    bool release_run(ef_run_t* handle) {
        if (handle == nullptr) return false;
        HandleId id = kInvalidHandle;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto found = active_runs_.find(handle);
            if (found == active_runs_.end()) return false;
            id = found->second;
            active_runs_.erase(found);
        }
        // Never blocks on the worker; the worker holds its own strong reference.
        return handles_.erase(id, HandleType::Run);
    }

    std::size_t active_buffer_size() {
        std::lock_guard<std::mutex> lock(mutex_);
        return active_buffers_.size();
    }

    std::size_t retired_buffer_size() {
        std::lock_guard<std::mutex> lock(mutex_);
        return retired_buffer_tokens_.size();
    }

    std::size_t retained_buffer_bytes() {
        std::lock_guard<std::mutex> lock(mutex_);
        return retired_buffer_tokens_.size() * sizeof(ef_buf);
    }

    std::size_t active_predictor_size() {
        std::lock_guard<std::mutex> lock(mutex_);
        return active_predictors_.size();
    }

    std::size_t retired_predictor_size() {
        std::lock_guard<std::mutex> lock(mutex_);
        return retired_predictor_tokens_.size();
    }

    std::size_t retained_predictor_bytes() {
        std::lock_guard<std::mutex> lock(mutex_);
        return retired_predictor_tokens_.size() * sizeof(ef_predictor);
    }

    std::size_t active_run_size() {
        std::lock_guard<std::mutex> lock(mutex_);
        return active_runs_.size();
    }

    std::size_t retired_run_size() {
        std::lock_guard<std::mutex> lock(mutex_);
        return retired_run_tokens_.size();
    }

    std::size_t retained_run_bytes() {
        std::lock_guard<std::mutex> lock(mutex_);
        return retired_run_tokens_.size() * sizeof(ef_run);
    }

    std::size_t active_size() {
        std::lock_guard<std::mutex> lock(mutex_);
        return active_.size();
    }

    std::size_t retired_size() {
        std::lock_guard<std::mutex> lock(mutex_);
        return retired_tokens_.size();
    }

    std::size_t retained_bytes() {
        std::lock_guard<std::mutex> lock(mutex_);
        return retired_tokens_.size() * sizeof(ef_engine);
    }


private:
    // Lock order: Registry::mutex_ before HandleTable's mutex. Release removes
    // the public mapping under this mutex, then erases from HandleTable after
    // unlocking; Engine destruction therefore never runs under Registry::mutex_.
    std::mutex mutex_;
    HandleTable handles_;
    std::unordered_map<ef_engine_t*, HandleId> active_;
    std::vector<std::unique_ptr<ef_engine>> retired_tokens_;
    std::unordered_map<ef_buf_t*, HandleId> active_buffers_;
    std::vector<std::unique_ptr<ef_buf>> retired_buffer_tokens_;
    std::unordered_map<ef_predictor_t*, HandleId> active_predictors_;
    std::vector<std::unique_ptr<ef_predictor>> retired_predictor_tokens_;
    std::unordered_map<ef_run_t*, HandleId> active_runs_;
    std::vector<std::unique_ptr<ef_run>> retired_run_tokens_;

};

Registry& registry() {
    static Registry instance;
    return instance;
}

}  // namespace

ef_engine_t* register_engine(std::shared_ptr<Engine> engine) {
    return registry().add(std::move(engine));
}

std::shared_ptr<Engine> acquire_engine(ef_engine_t* handle) {
    return registry().acquire(handle);
}

bool release_engine(ef_engine_t* handle) {
    return registry().release(handle);
}

std::size_t active_engine_count() {
    return registry().active_size();
}

std::size_t retired_engine_token_count() {
    return registry().retired_size();
}

std::size_t retained_engine_token_bytes() {
    return registry().retained_bytes();
}

ef_buf_t* register_buffer(std::shared_ptr<Buffer> buffer) {
    return registry().add_buffer(std::move(buffer));
}

std::shared_ptr<Buffer> acquire_buffer(ef_buf_t* handle) {
    return registry().acquire_buffer(handle);
}

bool release_buffer(ef_buf_t* handle) {
    return registry().release_buffer(handle);
}

std::size_t active_buffer_count() {
    return registry().active_buffer_size();
}

std::size_t retired_buffer_token_count() {
    return registry().retired_buffer_size();
}

std::size_t retained_buffer_token_bytes() {
    return registry().retained_buffer_bytes();
}

ef_predictor_t* register_predictor(std::shared_ptr<Predictor> predictor) {
    return registry().add_predictor(std::move(predictor));
}

std::shared_ptr<Predictor> acquire_predictor(ef_predictor_t* handle) {
    return registry().acquire_predictor(handle);
}

bool release_predictor(ef_predictor_t* handle) {
    return registry().release_predictor(handle);
}

std::size_t active_predictor_count() {
    return registry().active_predictor_size();
}

std::size_t retired_predictor_token_count() {
    return registry().retired_predictor_size();
}

std::size_t retained_predictor_token_bytes() {
    return registry().retained_predictor_bytes();
}

ef_run_t* register_run(std::shared_ptr<Run> run) {
    return registry().add_run(std::move(run));
}

std::shared_ptr<Run> acquire_run(ef_run_t* handle) {
    return registry().acquire_run(handle);
}

bool release_run(ef_run_t* handle) {
    return registry().release_run(handle);
}

std::size_t active_run_count() {
    return registry().active_run_size();
}

std::size_t retired_run_token_count() {
    return registry().retired_run_size();
}

std::size_t retained_run_token_bytes() {
    return registry().retained_run_bytes();
}

}  // namespace edgeflow::api
