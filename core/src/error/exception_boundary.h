#pragma once

#include "error.h"

#include <new>
#include <stdexcept>
#include <utility>

namespace edgeflow::error {

template <typename Function>
ef_status_t boundary(
    Function&& function
) noexcept {

    clear();

    try {

        return std::forward<Function>(
            function
        )();

    } catch (const std::bad_alloc&) {

        return set(
            EF_OUT_OF_MEMORY,
            "Memory allocation failed"
        );

    } catch (const std::invalid_argument& ex) {

        return set(
            EF_INVALID_ARGUMENT,
            ex.what()
        );

    } catch (const std::exception& ex) {

        return set(
            EF_INTERNAL_ERROR,
            ex.what()
        );

    } catch (...) {

        return set(
            EF_INTERNAL_ERROR,
            "Unknown internal exception"
        );
    }
}

}
