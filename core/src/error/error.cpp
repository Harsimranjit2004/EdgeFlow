#include "error.h"

#include <cstring>

namespace edgeflow::error {

namespace {

thread_local char
    last_error[kMessageCapacity] = {};

}

ef_status_t set(
    ef_status_t status,
    const char* message
) noexcept {

    if (status == EF_OK) {
        clear();
        return EF_OK;
    }

    if (message == nullptr) {
        message = status_string(status);
    }

    size_t i = 0;

    while (
        i < kMessageCapacity - 1 &&
        message[i] != '\0'
    ) {
        last_error[i] = message[i];
        ++i;
    }

    last_error[i] = '\0';

    return status;
}

void clear() noexcept {
    last_error[0] = '\0';
}

const char* message() noexcept {
    return last_error;
}

const char* status_string(
    ef_status_t status
) noexcept {

    switch (status) {
        case EF_OK:
            return "Success";

        case EF_INVALID_ARGUMENT:
            return "Invalid argument";

        case EF_INVALID_HANDLE:
            return "Invalid handle";

        case EF_OUT_OF_MEMORY:
            return "Out of memory";

        case EF_NOT_FOUND:
            return "Not found";

        case EF_NOT_SUPPORTED:
            return "Not supported";

        case EF_INVALID_STATE:
            return "Invalid state";

        case EF_RESOURCE_EXHAUSTED:
            return "Resource exhausted";

        case EF_CANCELLED:
            return "Cancelled";

        case EF_TIMEOUT:
            return "Timeout";

        case EF_RUNTIME_ERROR:
            return "Runtime error";

        case EF_INTERNAL_ERROR:
            return "Internal error";

        case EF_CONFLICT:
            return "Conflict";

        case EF_PINNED:
            return "Pinned";

        case EF_INTEGRITY:
            return "Integrity error";

        case EF_STALE:
            return "Stale generation";

        case EF_QUOTA:
            return "Quota exceeded";

        case EF_UNTRUSTED:
            return "Untrusted";

        case EF_ARCHIVE_REJECTED:
            return "Archive rejected";

        case EF_BUSY:
            return "Busy";

        default:
            return "Unknown status";
    }
}

}
