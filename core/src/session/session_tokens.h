#pragma once

#include <edgeflow/ef_session.h>

#include "session/session_manager.h"

#include <memory>

namespace edgeflow::session {

// Opaque public handles are allocated token keys, never object pointers.
ef_session_manager_t* register_manager(std::shared_ptr<SessionManager> manager);
std::shared_ptr<SessionManager> acquire_manager(ef_session_manager_t* handle);
std::shared_ptr<SessionManager> take_manager(ef_session_manager_t* handle);

ef_session_t* register_session(std::shared_ptr<Session> session);
std::shared_ptr<Session> acquire_session(ef_session_t* handle);
bool release_session(ef_session_t* handle);

ef_session_lease_t* register_lease(std::shared_ptr<LeaseRecord> lease);
std::shared_ptr<LeaseRecord> acquire_lease(ef_session_lease_t* handle);
std::shared_ptr<LeaseRecord> take_lease(ef_session_lease_t* handle);

}  // namespace edgeflow::session
