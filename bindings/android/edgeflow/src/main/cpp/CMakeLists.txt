cmake_minimum_required(VERSION 3.22)
project(edgeflow_jni LANGUAGES C CXX)

# W7-A02 — JNI bridge over the approved EdgeFlow C ABI only (ADR-0011/0012).
# Built with the Android NDK toolchain. The core library is configured in
# standalone mode (no ExecuTorch, no PyTorch): the mobile facade wraps the C ABI,
# it does not embed a runtime.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(EDGEFLOW_STANDALONE_CORE ON CACHE BOOL "runtime-independent EdgeFlow core" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../../../../../core" "${CMAKE_CURRENT_BINARY_DIR}/edgeflow-core")

add_library(edgeflow_jni SHARED edgeflow_jni.cpp)
target_link_libraries(edgeflow_jni PRIVATE edgeflow)
