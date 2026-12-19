#ifndef EDGEFLOW_EF_EXPORT_H
#define EDGEFLOW_EF_EXPORT_H

#if defined(_WIN32)

    #if defined(EF_BUILD_SHARED)
        #define EF_API __declspec(dllexport)
    #elif defined(EF_USE_SHARED)
        #define EF_API __declspec(dllimport)
    #else
        #define EF_API
    #endif

#elif defined(__GNUC__) || defined(__clang__)

    #define EF_API __attribute__((visibility("default")))

#else

    #define EF_API

#endif

#endif
