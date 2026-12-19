#pragma once

#include <edgeflow/ef_status.h>
#include <stddef.h>
namespace edgeflow::error {

constexpr size_t kMessageCapacity = 512;

ef_status_t set(
    ef_status_t status,
    const char* message
) noexcept;

void clear() noexcept;

const char* message() noexcept;

const char* status_string(
    ef_status_t status
) noexcept;

}
