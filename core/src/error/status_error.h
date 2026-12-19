#pragma once

#include <edgeflow/ef_status.h>

#include <stdexcept>
#include <string>

namespace edgeflow::error {

// Carries an explicit EdgeFlow status through the exception boundary. Runtime
// adapters throw this so a specific ef_status_t reaches the C ABI without any
// runtime-specific error type or enum crossing the boundary.
class StatusError : public std::runtime_error {
public:
    StatusError(ef_status_t status, const std::string& message)
        : std::runtime_error(message), status_(status) {}

    [[nodiscard]] ef_status_t status() const noexcept { return status_; }

private:
    ef_status_t status_;
};

}  // namespace edgeflow::error
