#include "session/session_tokens.h"

#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

// Token definitions: public opaque pointers are keys into the private maps and
// are retained for the process lifetime so a stale token can never be reused.
struct ef_session_manager {
    unsigned char reserved;
};
struct ef_session {
    unsigned char reserved;
};
struct ef_session_lease {
    unsigned char reserved;
};

namespace edgeflow::session {
namespace {

class TokenStore final {
public:
    ef_session_manager_t* add_manager(std::shared_ptr<SessionManager> manager) {
        if (!manager) return nullptr;
        auto token = std::make_unique<ef_session_manager>(ef_session_manager{0});
        ef_session_manager_t* key = token.get();
        std::lock_guard<std::mutex> lock(mutex_);
        retired_managers_.reserve(retired_managers_.size() + 1);
        const auto inserted = managers_.emplace(key, std::move(manager));
        if (!inserted.second) return nullptr;
        retired_managers_.push_back(std::move(token));
        return key;
    }

    std::shared_ptr<SessionManager> get_manager(ef_session_manager_t* key) {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = managers_.find(key);
        return found == managers_.end() ? nullptr : found->second;
    }

    std::shared_ptr<SessionManager> remove_manager(ef_session_manager_t* key) {
        if (key == nullptr) return nullptr;
        std::shared_ptr<SessionManager> manager;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = managers_.find(key);
        if (found == managers_.end()) return nullptr;
        manager = std::move(found->second);
        managers_.erase(found);
        return manager;
    }

    ef_session_t* add_session(std::shared_ptr<Session> session) {
        if (!session) return nullptr;
        auto token = std::make_unique<ef_session>(ef_session{0});
        ef_session_t* key = token.get();
        std::lock_guard<std::mutex> lock(mutex_);
        retired_sessions_.reserve(retired_sessions_.size() + 1);
        const auto inserted = sessions_.emplace(key, std::move(session));
        if (!inserted.second) return nullptr;
        retired_sessions_.push_back(std::move(token));
        return key;
    }

    std::shared_ptr<Session> get_session(ef_session_t* key) {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = sessions_.find(key);
        return found == sessions_.end() ? nullptr : found->second;
    }

    bool remove_session(ef_session_t* key) {
        if (key == nullptr) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = sessions_.find(key);
        if (found == sessions_.end()) return false;
        sessions_.erase(found);
        return true;
    }

    ef_session_lease_t* add_lease(std::shared_ptr<LeaseRecord> lease) {
        if (!lease) return nullptr;
        auto token = std::make_unique<ef_session_lease>(ef_session_lease{0});
        ef_session_lease_t* key = token.get();
        std::lock_guard<std::mutex> lock(mutex_);
        retired_leases_.reserve(retired_leases_.size() + 1);
        const auto inserted = leases_.emplace(key, std::move(lease));
        if (!inserted.second) return nullptr;
        retired_leases_.push_back(std::move(token));
        return key;
    }

    std::shared_ptr<LeaseRecord> get_lease(ef_session_lease_t* key) {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = leases_.find(key);
        return found == leases_.end() ? nullptr : found->second;
    }

    std::shared_ptr<LeaseRecord> remove_lease(ef_session_lease_t* key) {
        if (key == nullptr) return nullptr;
        std::shared_ptr<LeaseRecord> lease;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = leases_.find(key);
        if (found == leases_.end()) return nullptr;
        lease = std::move(found->second);
        leases_.erase(found);
        return lease;
    }

private:
    std::mutex mutex_;
    std::unordered_map<ef_session_manager_t*, std::shared_ptr<SessionManager>> managers_;
    std::unordered_map<ef_session_t*, std::shared_ptr<Session>> sessions_;
    std::unordered_map<ef_session_lease_t*, std::shared_ptr<LeaseRecord>> leases_;
    std::vector<std::unique_ptr<ef_session_manager>> retired_managers_;
    std::vector<std::unique_ptr<ef_session>> retired_sessions_;
    std::vector<std::unique_ptr<ef_session_lease>> retired_leases_;
};

TokenStore& store() {
    static TokenStore instance;
    return instance;
}

}  // namespace

ef_session_manager_t* register_manager(std::shared_ptr<SessionManager> manager) {
    return store().add_manager(std::move(manager));
}
std::shared_ptr<SessionManager> acquire_manager(ef_session_manager_t* handle) {
    return store().get_manager(handle);
}
std::shared_ptr<SessionManager> take_manager(ef_session_manager_t* handle) {
    return store().remove_manager(handle);
}
ef_session_t* register_session(std::shared_ptr<Session> session) {
    return store().add_session(std::move(session));
}
std::shared_ptr<Session> acquire_session(ef_session_t* handle) {
    return store().get_session(handle);
}
bool release_session(ef_session_t* handle) { return store().remove_session(handle); }
ef_session_lease_t* register_lease(std::shared_ptr<LeaseRecord> lease) {
    return store().add_lease(std::move(lease));
}
std::shared_ptr<LeaseRecord> acquire_lease(ef_session_lease_t* handle) {
    return store().get_lease(handle);
}
std::shared_ptr<LeaseRecord> take_lease(ef_session_lease_t* handle) {
    return store().remove_lease(handle);
}

}  // namespace edgeflow::session
