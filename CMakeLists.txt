cmake_minimum_required(VERSION 3.20)
project(EdgeFlow VERSION 0.0.1 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(EDGEFLOW_ENABLE_SANITIZERS
    "Instrument EdgeFlow native code with AddressSanitizer and UBSan"
    OFF
)
option(EDGEFLOW_ENABLE_TSAN
    "Instrument EdgeFlow native code with ThreadSanitizer"
    OFF
)
# W6-A01/A05 — standalone configure for the unit-only CI job: no ExecuTorch
# archives and no PyTorch/Python are required; only runtime-independent EdgeFlow
# core targets and their tests are configured.
option(EDGEFLOW_STANDALONE_CORE
    "Configure only runtime-independent EdgeFlow targets (no ExecuTorch archives or PyTorch required)"
    OFF
)
if(EDGEFLOW_ENABLE_SANITIZERS AND EDGEFLOW_ENABLE_TSAN)
    message(FATAL_ERROR "Enable either ASan/UBSan or ThreadSanitizer, not both")
endif()
if(EDGEFLOW_ENABLE_SANITIZERS)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    else()
        message(FATAL_ERROR "EDGEFLOW_ENABLE_SANITIZERS requires Clang or GCC")
    endif()
endif()
if(EDGEFLOW_ENABLE_TSAN)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
        add_link_options(-fsanitize=thread)
    else()
        message(FATAL_ERROR "EDGEFLOW_ENABLE_TSAN requires Clang or GCC")
    endif()
endif()

enable_testing()
find_package(Threads REQUIRED)
if(NOT EDGEFLOW_STANDALONE_CORE)
add_executable(
    edgeflow_low_level
    examples/native/low_level_runner.cpp
)
set(EXECUTORCH_CORE_LIBRARY
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/executorch/cmake-out/Debug/libexecutorch_core.a"
    CACHE FILEPATH "Path to the built ExecuTorch core static library"
)
if(NOT EXISTS "${EXECUTORCH_CORE_LIBRARY}")
    message(FATAL_ERROR
        "ExecuTorch core library not found at ${EXECUTORCH_CORE_LIBRARY}. "
        "Configure and build ExecuTorch first."
    )
endif()

set(EDGEFLOW_PYTHON_EXECUTABLE
    "${CMAKE_CURRENT_SOURCE_DIR}/.venv/bin/python"
    CACHE FILEPATH "Python environment containing the ExecuTorch build dependencies"
)
execute_process(
    COMMAND "${EDGEFLOW_PYTHON_EXECUTABLE}" -c "import torch; print(torch.__path__[0])"
    OUTPUT_VARIABLE EDGEFLOW_TORCH_PACKAGE_DIR
    OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE EDGEFLOW_TORCH_LOOKUP_RESULT
)
if(NOT EDGEFLOW_TORCH_LOOKUP_RESULT EQUAL 0)
    message(FATAL_ERROR
        "Could not locate PyTorch headers using ${EDGEFLOW_PYTHON_EXECUTABLE}. "
        "Install torch in the configured Python environment."
    )
endif()
set(EDGEFLOW_EXECUTORCH_INCLUDE_DIRS
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/executorch/runtime/core/portable_type/c10"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/executorch/cmake-out/include"
    "${EDGEFLOW_TORCH_PACKAGE_DIR}/include"
    "${EDGEFLOW_TORCH_PACKAGE_DIR}/include/torch/csrc/api/include"
)

add_library(EdgeFlowExecuTorchCore STATIC IMPORTED GLOBAL)
set_target_properties(EdgeFlowExecuTorchCore PROPERTIES
    IMPORTED_LOCATION "${EXECUTORCH_CORE_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}"
)
set(EXECUTORCH_RUNTIME_LIBRARY
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/executorch/cmake-out/Debug/libexecutorch.a"
    CACHE FILEPATH "Path to the built ExecuTorch runtime static library"
)
if(NOT EXISTS "${EXECUTORCH_RUNTIME_LIBRARY}")
    message(FATAL_ERROR
        "ExecuTorch runtime library not found at ${EXECUTORCH_RUNTIME_LIBRARY}. "
        "Configure and build ExecuTorch first."
    )
endif()

add_library(EdgeFlowExecuTorchRuntime STATIC IMPORTED GLOBAL)
set_target_properties(EdgeFlowExecuTorchRuntime PROPERTIES
    IMPORTED_LOCATION "${EXECUTORCH_RUNTIME_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}"
)

set(EXECUTORCH_DATA_LOADER_LIBRARY
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/executorch/cmake-out/extension/data_loader/Debug/libextension_data_loader.a"
    CACHE FILEPATH "Path to the built ExecuTorch data loader static library"
)
if(NOT EXISTS "${EXECUTORCH_DATA_LOADER_LIBRARY}")
    message(FATAL_ERROR
        "ExecuTorch data loader library not found at ${EXECUTORCH_DATA_LOADER_LIBRARY}. "
        "Enable EXECUTORCH_BUILD_EXTENSION_DATA_LOADER and build extension_data_loader."
    )
endif()

add_library(EdgeFlowExecuTorchDataLoader STATIC IMPORTED GLOBAL)
set_target_properties(EdgeFlowExecuTorchDataLoader PROPERTIES
    IMPORTED_LOCATION "${EXECUTORCH_DATA_LOADER_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}"
    INTERFACE_LINK_LIBRARIES EdgeFlowExecuTorchCore
)
set(EXECUTORCH_PORTABLE_KERNELS_LIBRARY
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/executorch/cmake-out/kernels/portable/Debug/libportable_kernels.a"
    CACHE FILEPATH "Path to the built ExecuTorch portable kernels archive"
)
set(EXECUTORCH_PORTABLE_OPS_LIBRARY
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/executorch/cmake-out/kernels/portable/Debug/libportable_ops_lib.a"
    CACHE FILEPATH "Path to the built ExecuTorch portable operator registration archive"
)
foreach(_library IN ITEMS
        EXECUTORCH_PORTABLE_KERNELS_LIBRARY
        EXECUTORCH_PORTABLE_OPS_LIBRARY)
    if(NOT EXISTS "${${_library}}")
        message(FATAL_ERROR "ExecuTorch portable kernel dependency not found: ${${_library}}")
    endif()
endforeach()

add_library(EdgeFlowExecuTorchPortableKernels STATIC IMPORTED GLOBAL)
set_target_properties(EdgeFlowExecuTorchPortableKernels PROPERTIES
    IMPORTED_LOCATION "${EXECUTORCH_PORTABLE_KERNELS_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}"
)

target_link_libraries(edgeflow_low_level PRIVATE
    EdgeFlowExecuTorchRuntime
    EdgeFlowExecuTorchDataLoader
    EdgeFlowExecuTorchCore
    EdgeFlowExecuTorchPortableKernels
)
# The portable-ops archive consists of static registration initializers and has
# no referenced public symbol. Force-load it so its kernels enter the registry.
if(APPLE)
    target_link_options(edgeflow_low_level PRIVATE
        "-Wl,-force_load,${EXECUTORCH_PORTABLE_OPS_LIBRARY}"
    )
else()
    target_link_options(edgeflow_low_level PRIVATE
        "-Wl,--whole-archive,${EXECUTORCH_PORTABLE_OPS_LIBRARY},--no-whole-archive"
    )
endif()

add_executable(
    edgeflow_allocator_experiment
    experiments/executorch_allocator.cpp
)
target_link_libraries(edgeflow_allocator_experiment PRIVATE EdgeFlowExecuTorchCore)

add_executable(
    edgeflow_hierarchical_allocator_experiment
    experiments/hierarchical_allocator.cpp
)
target_link_libraries(
    edgeflow_hierarchical_allocator_experiment
    PRIVATE EdgeFlowExecuTorchCore
)

add_executable(
    edgeflow_tensor_evalue_experiment
    experiments/tensor_evalue.cpp
)
target_link_libraries(
    edgeflow_tensor_evalue_experiment
    PRIVATE EdgeFlowExecuTorchRuntime EdgeFlowExecuTorchCore
)

add_test(
    NAME NumericalParityUnitTests
    COMMAND "${EDGEFLOW_PYTHON_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_numerical_parity.py"
)
add_test(
    NAME FixtureVerificationUnitTests
    COMMAND "${EDGEFLOW_PYTHON_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_fixture_verification.py"
)
add_test(
    NAME MobileAbiInventoryTest
    COMMAND "${EDGEFLOW_PYTHON_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_public_abi.py"
)
add_test(
    NAME MobileConformanceContractTest
    COMMAND "${EDGEFLOW_PYTHON_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_mobile_conformance.py"
)
add_test(
    NAME TinyCNNNumericalParity
    COMMAND "${EDGEFLOW_PYTHON_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/run_native_parity_suite.py"
            --runner "$<TARGET_FILE:edgeflow_low_level>"
            --model "${CMAKE_CURRENT_SOURCE_DIR}/models/tinycnn.pte"
            --manifest "${CMAKE_CURRENT_SOURCE_DIR}/models/reproducibility.json"
            --checker "${CMAKE_CURRENT_SOURCE_DIR}/scripts/verify_numerical_parity.py"
)
set_tests_properties(TinyCNNNumericalParity PROPERTIES TIMEOUT 300)
add_test(
    NAME InputBindingNegativeTests
    COMMAND "${EDGEFLOW_PYTHON_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/run_input_binding_negative_test.py"
            --runner "$<TARGET_FILE:edgeflow_low_level>"
            --model "${CMAKE_CURRENT_SOURCE_DIR}/models/tinycnn.pte"
            --input "${CMAKE_CURRENT_SOURCE_DIR}/models/input.f32"
)
add_test(
    NAME NativeLifecycleSmoke
    COMMAND "${EDGEFLOW_PYTHON_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/run_lifecycle_stress.py"
            --runner "$<TARGET_FILE:edgeflow_low_level>"
            --model "${CMAKE_CURRENT_SOURCE_DIR}/models/tinycnn.pte"
            --input "${CMAKE_CURRENT_SOURCE_DIR}/models/input.f32"
            --iterations 3
)
set_tests_properties(NativeLifecycleSmoke PROPERTIES TIMEOUT 120)
add_custom_target(
    edgeflow_lifecycle_stress
    COMMAND "${EDGEFLOW_PYTHON_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/run_lifecycle_stress.py"
            --runner "$<TARGET_FILE:edgeflow_low_level>"
            --model "${CMAKE_CURRENT_SOURCE_DIR}/models/tinycnn.pte"
            --input "${CMAKE_CURRENT_SOURCE_DIR}/models/input.f32"
            --iterations 1000
    DEPENDS edgeflow_low_level
    USES_TERMINAL
)
endif()  # NOT EDGEFLOW_STANDALONE_CORE
add_subdirectory(core)

# Everything a test needs to exercise the internal core: registry, engine (and its
# dispatcher), predictor, runs, buffers and tensor validation. Declared once so a
# new core file does not have to be added to five targets by hand.
set(EDGEFLOW_TEST_CORE_SOURCES
    core/src/api/handle_registry.cpp
    core/src/buffer/buffer.cpp
    core/src/engine/engine.cpp
    core/src/engine/engine_config.cpp
    core/src/engine/handle_table.cpp
    core/src/error/error.cpp
    core/src/execution/execution_dispatcher.cpp
    core/src/predictor/predictor.cpp
    core/src/run/run.cpp
    core/src/tensor/dtype.cpp
    core/src/tensor/tensor_validation.cpp
)

# ---------------------------------------------------------------------------
# W3 — Real ExecuTorch adapter (ADR-0005)
#
# A separate static library: libedgeflow stays runtime-free, and ExecuTorch
# headers/archives are PRIVATE to this target.
# ---------------------------------------------------------------------------
option(EDGEFLOW_ENABLE_EXECUTORCH_ADAPTER
    "Build the ExecuTorch ExecutionInterface adapter (W3)" ON)

if(EDGEFLOW_ENABLE_EXECUTORCH_ADAPTER AND NOT EDGEFLOW_STANDALONE_CORE)
    # W4-A02 — build identity for the capability report (ADR-0007). The version
    # is CMake configuration; the commit has one source of truth, the recorded
    # evidence file, read at configure time.
    set(EDGEFLOW_EXECUTORCH_VERSION "1.5.0"
        CACHE STRING "ExecuTorch runtime version reported by the W4 capability report")
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/docs/evidence/m0-executorch-commit.txt"
        EDGEFLOW_EXECUTORCH_COMMIT)
    string(STRIP "${EDGEFLOW_EXECUTORCH_COMMIT}" EDGEFLOW_EXECUTORCH_COMMIT)

    add_library(edgeflow_executorch_adapter STATIC
        core/src/adapter/executorch/executorch_adapter.cpp
        core/src/adapter/executorch/executorch_capabilities.cpp
        core/src/adapter/executorch/executorch_capabilities_snapshot.cpp
        core/src/adapter/executorch/executorch_error.cpp
        core/src/adapter/executorch/executorch_runtime_adapter.cpp
        core/src/adapter/executorch/register_builtin.cpp
        core/src/adapter/executorch/register_runtime.cpp
    )
    add_library(edgeflow::executorch_adapter ALIAS edgeflow_executorch_adapter)
    target_compile_features(edgeflow_executorch_adapter PRIVATE cxx_std_17)
    target_compile_definitions(edgeflow_executorch_adapter PRIVATE
        EDGEFLOW_EXECUTORCH_VERSION="${EDGEFLOW_EXECUTORCH_VERSION}"
        EDGEFLOW_EXECUTORCH_COMMIT="${EDGEFLOW_EXECUTORCH_COMMIT}"
    )
    target_include_directories(edgeflow_executorch_adapter PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/core/src
        ${CMAKE_CURRENT_SOURCE_DIR}/core/include
    )
    target_link_libraries(edgeflow_executorch_adapter
        PUBLIC edgeflow::edgeflow
        PRIVATE
            EdgeFlowExecuTorchRuntime
            EdgeFlowExecuTorchDataLoader
            EdgeFlowExecuTorchCore
            EdgeFlowExecuTorchPortableKernels
    )
    # The portable-ops archive is registration-only (no referenced symbol):
    # force-load it into every consumer's final link.
    if(APPLE)
        target_link_options(edgeflow_executorch_adapter INTERFACE
            "-Wl,-force_load,${EXECUTORCH_PORTABLE_OPS_LIBRARY}"
        )
    else()
        target_link_options(edgeflow_executorch_adapter INTERFACE
            "-Wl,--whole-archive,${EXECUTORCH_PORTABLE_OPS_LIBRARY},--no-whole-archive"
        )
    endif()

    # W3-A03 — adapter unit test (model validation / Program load). ExecuTorch
    # headers and archives are reachable only for this ET-dependent target.
    add_executable(edgeflow_executorch_adapter_test
        tests/unit/test_executorch_adapter.cpp
        core/src/adapter/executorch/executorch_adapter.cpp
        core/src/adapter/executorch/executorch_error.cpp
        ${EDGEFLOW_TEST_CORE_SOURCES}
    )
    target_include_directories(edgeflow_executorch_adapter_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/core/src
        ${CMAKE_CURRENT_SOURCE_DIR}/core/include
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}
    )
    target_link_libraries(edgeflow_executorch_adapter_test PRIVATE
        Threads::Threads
        EdgeFlowExecuTorchRuntime
        EdgeFlowExecuTorchDataLoader
        EdgeFlowExecuTorchCore
        EdgeFlowExecuTorchPortableKernels
    )
    if(APPLE)
        target_link_options(edgeflow_executorch_adapter_test PRIVATE
            "-Wl,-force_load,${EXECUTORCH_PORTABLE_OPS_LIBRARY}"
        )
    else()
        target_link_options(edgeflow_executorch_adapter_test PRIVATE
            "-Wl,--whole-archive,${EXECUTORCH_PORTABLE_OPS_LIBRARY},--no-whole-archive"
        )
    endif()
    add_test(NAME EdgeFlowExecuTorchAdapterTest
        COMMAND edgeflow_executorch_adapter_test
            ${CMAKE_CURRENT_SOURCE_DIR}/models/tinycnn.pte
            ${CMAKE_CURRENT_SOURCE_DIR}/models/input.f32
            ${CMAKE_CURRENT_SOURCE_DIR}/models/expected.f32
    )
    set_tests_properties(EdgeFlowExecuTorchAdapterTest PROPERTIES TIMEOUT 120)

    # W3-A09 — a pure-C caller reaching the real ExecuTorch adapter through
    # ef_engine_create -> ef_predictor_create("<model>.pte") -> predict / submit.
    add_executable(edgeflow_predictor_executorch_abi_test
        tests/conformance/test_predictor_executorch_abi.c
        tests/fixtures/executorch_test_support.cpp
        core/src/adapter/executorch/executorch_adapter.cpp
        core/src/adapter/executorch/executorch_error.cpp
        core/src/adapter/executorch/register_builtin.cpp
        core/src/api/c_api.cpp
        core/src/api/c_api_buf.cpp
        core/src/api/c_api_predictor.cpp
        core/src/api/c_api_run.cpp
        core/src/buffer/output_owner.cpp
        core/src/engine/version.cpp
        ${EDGEFLOW_TEST_CORE_SOURCES}
    )
    target_include_directories(edgeflow_predictor_executorch_abi_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/core/src
        ${CMAKE_CURRENT_SOURCE_DIR}/core/include
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}
    )
    target_link_libraries(edgeflow_predictor_executorch_abi_test PRIVATE
        Threads::Threads
        EdgeFlowExecuTorchRuntime
        EdgeFlowExecuTorchDataLoader
        EdgeFlowExecuTorchCore
        EdgeFlowExecuTorchPortableKernels
    )
    if(APPLE)
        target_link_options(edgeflow_predictor_executorch_abi_test PRIVATE
            "-Wl,-force_load,${EXECUTORCH_PORTABLE_OPS_LIBRARY}"
        )
    else()
        target_link_options(edgeflow_predictor_executorch_abi_test PRIVATE
            "-Wl,--whole-archive,${EXECUTORCH_PORTABLE_OPS_LIBRARY},--no-whole-archive"
        )
    endif()
    set_target_properties(edgeflow_predictor_executorch_abi_test PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED YES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
    )
    add_test(NAME EdgeFlowPredictorExecutorchAbiTest
        COMMAND edgeflow_predictor_executorch_abi_test
            ${CMAKE_CURRENT_SOURCE_DIR}/models/tinycnn.pte
            ${CMAKE_CURRENT_SOURCE_DIR}/models/input.f32
            ${CMAKE_CURRENT_SOURCE_DIR}/models/expected.f32
            ${CMAKE_CURRENT_BINARY_DIR}/edgeflow_corrupt_model.pte
    )
    set_tests_properties(EdgeFlowPredictorExecutorchAbiTest PROPERTIES TIMEOUT 120)

    # W8-A02 — M0 host end-to-end gate client: real TinyCNN through the public C
    # ABI (C11, public headers only), golden comparison, structured errors and
    # repeated lifecycle. Prints METRIC lines consumed by run_m0_host_e2e.py.
    add_executable(edgeflow_m0_e2e_client_test
        tests/conformance/test_m0_e2e_client.c
        tests/fixtures/executorch_test_support.cpp
        core/src/adapter/executorch/executorch_adapter.cpp
        core/src/adapter/executorch/executorch_error.cpp
        core/src/adapter/executorch/register_builtin.cpp
        core/src/api/c_api.cpp
        core/src/api/c_api_buf.cpp
        core/src/api/c_api_predictor.cpp
        core/src/api/c_api_run.cpp
        core/src/buffer/output_owner.cpp
        core/src/engine/version.cpp
        ${EDGEFLOW_TEST_CORE_SOURCES}
    )
    target_include_directories(edgeflow_m0_e2e_client_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/core/src
        ${CMAKE_CURRENT_SOURCE_DIR}/core/include
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}
    )
    target_link_libraries(edgeflow_m0_e2e_client_test PRIVATE
        Threads::Threads
        EdgeFlowExecuTorchRuntime
        EdgeFlowExecuTorchDataLoader
        EdgeFlowExecuTorchCore
        EdgeFlowExecuTorchPortableKernels
    )
    if(APPLE)
        target_link_options(edgeflow_m0_e2e_client_test PRIVATE
            "-Wl,-force_load,${EXECUTORCH_PORTABLE_OPS_LIBRARY}"
        )
    else()
        target_link_options(edgeflow_m0_e2e_client_test PRIVATE
            "-Wl,--whole-archive,${EXECUTORCH_PORTABLE_OPS_LIBRARY},--no-whole-archive"
        )
    endif()
    set_target_properties(edgeflow_m0_e2e_client_test PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED YES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
    )
    add_test(NAME EdgeFlowM0HostE2eTest
        COMMAND edgeflow_m0_e2e_client_test
            ${CMAKE_CURRENT_SOURCE_DIR}/models/tinycnn.pte
            ${CMAKE_CURRENT_SOURCE_DIR}/models/input.f32
            ${CMAKE_CURRENT_SOURCE_DIR}/models/expected.f32
            ${CMAKE_CURRENT_BINARY_DIR}/edgeflow_m0_corrupt_model.pte
            100
    )
    set_tests_properties(EdgeFlowM0HostE2eTest PROPERTIES TIMEOUT 240)

    # W8-A02 — private handle-registry counters over the same real-model lifecycle.
    add_executable(edgeflow_m0_lifecycle_counters_test
        tests/unit/test_m0_lifecycle_counters.cpp
        tests/fixtures/executorch_test_support.cpp
        core/src/adapter/executorch/executorch_adapter.cpp
        core/src/adapter/executorch/executorch_error.cpp
        core/src/adapter/executorch/register_builtin.cpp
        core/src/api/c_api.cpp
        core/src/api/c_api_buf.cpp
        core/src/api/c_api_predictor.cpp
        core/src/api/c_api_run.cpp
        core/src/buffer/output_owner.cpp
        core/src/engine/version.cpp
        ${EDGEFLOW_TEST_CORE_SOURCES}
    )
    target_include_directories(edgeflow_m0_lifecycle_counters_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/core/src
        ${CMAKE_CURRENT_SOURCE_DIR}/core/include
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}
    )
    target_link_libraries(edgeflow_m0_lifecycle_counters_test PRIVATE
        Threads::Threads
        EdgeFlowExecuTorchRuntime
        EdgeFlowExecuTorchDataLoader
        EdgeFlowExecuTorchCore
        EdgeFlowExecuTorchPortableKernels
    )
    if(APPLE)
        target_link_options(edgeflow_m0_lifecycle_counters_test PRIVATE
            "-Wl,-force_load,${EXECUTORCH_PORTABLE_OPS_LIBRARY}"
        )
    else()
        target_link_options(edgeflow_m0_lifecycle_counters_test PRIVATE
            "-Wl,--whole-archive,${EXECUTORCH_PORTABLE_OPS_LIBRARY},--no-whole-archive"
        )
    endif()
    set_target_properties(edgeflow_m0_lifecycle_counters_test PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
    )
    add_test(NAME EdgeFlowM0LifecycleCountersTest
        COMMAND edgeflow_m0_lifecycle_counters_test
            ${CMAKE_CURRENT_SOURCE_DIR}/models/tinycnn.pte
            ${CMAKE_CURRENT_SOURCE_DIR}/models/expected.f32
            ${CMAKE_CURRENT_SOURCE_DIR}/models/input.f32
    )
    set_tests_properties(EdgeFlowM0LifecycleCountersTest PROPERTIES TIMEOUT 240)

    # Face mesh example — real pretrained MediaPipe Face Mesh (468 landmarks).
    add_executable(edgeflow_facemesh_e2e_test
        tests/conformance/test_facemesh_e2e.c
        tests/fixtures/executorch_test_support.cpp
        core/src/adapter/executorch/executorch_adapter.cpp
        core/src/adapter/executorch/executorch_error.cpp
        core/src/adapter/executorch/register_builtin.cpp
        core/src/api/c_api.cpp
        core/src/api/c_api_buf.cpp
        core/src/api/c_api_predictor.cpp
        core/src/api/c_api_run.cpp
        core/src/buffer/output_owner.cpp
        core/src/engine/version.cpp
        ${EDGEFLOW_TEST_CORE_SOURCES}
    )
    target_include_directories(edgeflow_facemesh_e2e_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/core/src
        ${CMAKE_CURRENT_SOURCE_DIR}/core/include
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}
    )
    target_link_libraries(edgeflow_facemesh_e2e_test PRIVATE
        Threads::Threads
        EdgeFlowExecuTorchRuntime
        EdgeFlowExecuTorchDataLoader
        EdgeFlowExecuTorchCore
        EdgeFlowExecuTorchPortableKernels
    )
    if(APPLE)
        target_link_options(edgeflow_facemesh_e2e_test PRIVATE
            "-Wl,-force_load,${EXECUTORCH_PORTABLE_OPS_LIBRARY}"
        )
    else()
        target_link_options(edgeflow_facemesh_e2e_test PRIVATE
            "-Wl,--whole-archive,${EXECUTORCH_PORTABLE_OPS_LIBRARY},--no-whole-archive"
        )
    endif()
    set_target_properties(edgeflow_facemesh_e2e_test PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED YES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
    )
    add_test(NAME EdgeFlowFaceMeshE2eTest
        COMMAND edgeflow_facemesh_e2e_test
            ${CMAKE_CURRENT_SOURCE_DIR}/models/facemesh.pte
            ${CMAKE_CURRENT_SOURCE_DIR}/models/facemesh_input.f32
            ${CMAKE_CURRENT_SOURCE_DIR}/models/facemesh_expected.f32
    )
    set_tests_properties(EdgeFlowFaceMeshE2eTest PROPERTIES TIMEOUT 300)

    # W4-A02 — capability report test (ADR-0007). Deliberately compiles the
    # provider and the compatibility model WITHOUT ExecuTorch include dirs: if
    # the report ever needed an ET header this target would fail to compile.
    add_executable(edgeflow_executorch_capabilities_test
        tests/unit/test_executorch_capabilities.cpp
        core/src/adapter/executorch/executorch_capabilities.cpp
        core/src/compat/compatibility.cpp
        core/src/tensor/dtype.cpp
    )
    target_include_directories(edgeflow_executorch_capabilities_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/core/src
        ${CMAKE_CURRENT_SOURCE_DIR}/core/include
    )
    target_compile_features(edgeflow_executorch_capabilities_test PRIVATE cxx_std_17)
    target_compile_definitions(edgeflow_executorch_capabilities_test PRIVATE
        EDGEFLOW_EXECUTORCH_VERSION="${EDGEFLOW_EXECUTORCH_VERSION}"
        EDGEFLOW_EXECUTORCH_COMMIT="${EDGEFLOW_EXECUTORCH_COMMIT}"
    )
    add_test(NAME EdgeFlowExecuTorchCapabilitiesTest
        COMMAND edgeflow_executorch_capabilities_test)

    # W4-A06 — compatibility matrix including the TinyCNN metadata case against
    # the real A02 report. Pure compat code plus the ET-free capability provider;
    # no ExecuTorch include dirs.
    add_executable(edgeflow_compat_matrix_test
        tests/unit/test_compatibility_matrix.cpp
        core/src/compat/compatibility.cpp
        core/src/compat/requirements.cpp
        core/src/compat/rules.cpp
        core/src/compat/resolver.cpp
        core/src/adapter/executorch/executorch_capabilities.cpp
        core/src/tensor/dtype.cpp
    )
    target_include_directories(edgeflow_compat_matrix_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/core/src
        ${CMAKE_CURRENT_SOURCE_DIR}/core/include
    )
    target_compile_features(edgeflow_compat_matrix_test PRIVATE cxx_std_17)
    target_compile_definitions(edgeflow_compat_matrix_test PRIVATE
        EDGEFLOW_EXECUTORCH_VERSION="${EDGEFLOW_EXECUTORCH_VERSION}"
        EDGEFLOW_EXECUTORCH_COMMIT="${EDGEFLOW_EXECUTORCH_COMMIT}"
    )
    add_test(NAME EdgeFlowCompatibilityMatrixTest COMMAND edgeflow_compat_matrix_test)

    # W4-A06 — real adapter metadata -> requirements -> resolution. The only
    # W4 test that reads a model file (to obtain W3 metadata); it never executes.
    add_executable(edgeflow_executorch_compat_integration_test
        tests/unit/test_executorch_compat_integration.cpp
        core/src/adapter/executorch/executorch_adapter.cpp
        core/src/adapter/executorch/executorch_error.cpp
        core/src/adapter/executorch/executorch_capabilities.cpp
        core/src/compat/compatibility.cpp
        core/src/compat/requirements.cpp
        core/src/compat/rules.cpp
        core/src/compat/resolver.cpp
        ${EDGEFLOW_TEST_CORE_SOURCES}
    )
    target_include_directories(edgeflow_executorch_compat_integration_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/core/src
        ${CMAKE_CURRENT_SOURCE_DIR}/core/include
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}
    )
    target_compile_features(edgeflow_executorch_compat_integration_test PRIVATE cxx_std_17)
    target_compile_definitions(edgeflow_executorch_compat_integration_test PRIVATE
        EDGEFLOW_EXECUTORCH_VERSION="${EDGEFLOW_EXECUTORCH_VERSION}"
        EDGEFLOW_EXECUTORCH_COMMIT="${EDGEFLOW_EXECUTORCH_COMMIT}"
    )
    target_link_libraries(edgeflow_executorch_compat_integration_test PRIVATE
        Threads::Threads
        EdgeFlowExecuTorchRuntime
        EdgeFlowExecuTorchDataLoader
        EdgeFlowExecuTorchCore
        EdgeFlowExecuTorchPortableKernels
    )
    if(APPLE)
        target_link_options(edgeflow_executorch_compat_integration_test PRIVATE
            "-Wl,-force_load,${EXECUTORCH_PORTABLE_OPS_LIBRARY}"
        )
    else()
        target_link_options(edgeflow_executorch_compat_integration_test PRIVATE
            "-Wl,--whole-archive,${EXECUTORCH_PORTABLE_OPS_LIBRARY},--no-whole-archive"
        )
    endif()
    add_test(NAME EdgeFlowExecuTorchCompatibilityIntegrationTest
        COMMAND edgeflow_executorch_compat_integration_test
            ${CMAKE_CURRENT_SOURCE_DIR}/models/tinycnn.pte
    )
    set_tests_properties(EdgeFlowExecuTorchCompatibilityIntegrationTest PROPERTIES TIMEOUT 120)

    # M3-A04/A05 — runtime adapter conformance through the public C ABI: real
    # ExecuTorch adapter behind the M3 RuntimeAdapter seam, capability
    # provenance, pinned M1 resolution with M2 trust verdicts, and TinyCNN
    # execution through ef_runtime_predictor_create + ef_predictor_predict.
    add_executable(edgeflow_runtime_abi_test
        tests/conformance/test_runtime_abi.c
        tests/fixtures/runtime_test_support.cpp
        core/src/adapter/runtime_provider.cpp
        core/src/adapter/runtime_adapter_bridge.cpp
        core/src/adapter/executorch/executorch_adapter.cpp
        core/src/adapter/executorch/executorch_capabilities.cpp
        core/src/adapter/executorch/executorch_capabilities_snapshot.cpp
        core/src/adapter/executorch/executorch_error.cpp
        core/src/adapter/executorch/executorch_runtime_adapter.cpp
        core/src/adapter/executorch/register_runtime.cpp
        core/src/api/c_api.cpp
        core/src/api/c_api_buf.cpp
        core/src/api/c_api_model.cpp
        core/src/api/c_api_trust.cpp
        core/src/api/c_api_runtime.cpp
        core/src/api/c_api_predictor.cpp
        core/src/api/c_api_run.cpp
        core/src/buffer/output_owner.cpp
        core/src/compat/compatibility.cpp
        core/src/engine/version.cpp
        core/src/model/model_manifest.cpp
        core/src/model/model_registry.cpp
        core/src/model/sha256.cpp
    core/src/telemetry/telemetry_hub.cpp
        core/src/runtime/runtime_capabilities.cpp
        core/src/trust/archive.cpp
        core/src/trust/ed25519.cpp
        core/src/trust/integrity.cpp
        core/src/trust/trust_store.cpp
        core/src/trust/trust_verify.cpp
        core/src/trust/third_party/tweetnacl.c
        ${EDGEFLOW_TEST_CORE_SOURCES}
    )
    target_include_directories(edgeflow_runtime_abi_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/core/src
        ${CMAKE_CURRENT_SOURCE_DIR}/core/include
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}
    )
    target_compile_definitions(edgeflow_runtime_abi_test PRIVATE
        EDGEFLOW_EXECUTORCH_VERSION="${EDGEFLOW_EXECUTORCH_VERSION}"
        EDGEFLOW_EXECUTORCH_COMMIT="${EDGEFLOW_EXECUTORCH_COMMIT}"
    )
    target_link_libraries(edgeflow_runtime_abi_test PRIVATE
        Threads::Threads
        EdgeFlowExecuTorchRuntime
        EdgeFlowExecuTorchDataLoader
        EdgeFlowExecuTorchCore
        EdgeFlowExecuTorchPortableKernels
    )
    if(APPLE)
        target_link_options(edgeflow_runtime_abi_test PRIVATE
            "-Wl,-force_load,${EXECUTORCH_PORTABLE_OPS_LIBRARY}"
        )
    else()
        target_link_options(edgeflow_runtime_abi_test PRIVATE
            "-Wl,--whole-archive,${EXECUTORCH_PORTABLE_OPS_LIBRARY},--no-whole-archive"
        )
    endif()
    set_target_properties(edgeflow_runtime_abi_test PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED YES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
    )
    add_test(NAME EdgeFlowRuntimeAbiTest
        COMMAND edgeflow_runtime_abi_test
            ${CMAKE_CURRENT_SOURCE_DIR}/models/tinycnn.pte
            ${CMAKE_CURRENT_SOURCE_DIR}/models/input.f32
            ${CMAKE_CURRENT_SOURCE_DIR}/models/expected.f32
    )
    set_tests_properties(EdgeFlowRuntimeAbiTest PROPERTIES TIMEOUT 180)

    # M4-A06 — session manager conformance through the public C ABI: real
    # ExecuTorch adapter behind sessions, single-flight/pooling, leases,
    # close/drain, quarantine, accounted budget/pressure, exact version pinning
    # across M1 activation and explicit runtime-unavailable errors.
    add_executable(edgeflow_session_abi_test
        tests/conformance/test_session_abi.c
        tests/fixtures/runtime_test_support.cpp
        core/src/adapter/runtime_provider.cpp
        core/src/adapter/runtime_adapter_bridge.cpp
        core/src/adapter/executorch/executorch_adapter.cpp
        core/src/adapter/executorch/executorch_capabilities.cpp
        core/src/adapter/executorch/executorch_capabilities_snapshot.cpp
        core/src/adapter/executorch/executorch_error.cpp
        core/src/adapter/executorch/executorch_runtime_adapter.cpp
        core/src/adapter/executorch/register_runtime.cpp
        core/src/api/c_api.cpp
        core/src/api/c_api_buf.cpp
        core/src/api/c_api_model.cpp
        core/src/api/c_api_trust.cpp
        core/src/api/c_api_runtime.cpp
        core/src/api/c_api_session.cpp
        core/src/api/c_api_predictor.cpp
        core/src/api/c_api_run.cpp
        core/src/session/session_manager.cpp
        core/src/session/session_tokens.cpp
        core/src/resource/accounting.cpp
        core/src/resource/budget.cpp
        core/src/resource/eviction.cpp
        core/src/resource/governor.cpp
        core/src/buffer/output_owner.cpp
        core/src/compat/compatibility.cpp
        core/src/engine/version.cpp
        core/src/model/model_manifest.cpp
        core/src/model/model_registry.cpp
        core/src/model/sha256.cpp
    core/src/telemetry/telemetry_hub.cpp
        core/src/runtime/runtime_capabilities.cpp
        core/src/trust/archive.cpp
        core/src/trust/ed25519.cpp
        core/src/trust/integrity.cpp
        core/src/trust/trust_store.cpp
        core/src/trust/trust_verify.cpp
        core/src/trust/third_party/tweetnacl.c
        ${EDGEFLOW_TEST_CORE_SOURCES}
    )
    target_include_directories(edgeflow_session_abi_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/core/src
        ${CMAKE_CURRENT_SOURCE_DIR}/core/include
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}
    )
    target_compile_definitions(edgeflow_session_abi_test PRIVATE
        EDGEFLOW_EXECUTORCH_VERSION="${EDGEFLOW_EXECUTORCH_VERSION}"
        EDGEFLOW_EXECUTORCH_COMMIT="${EDGEFLOW_EXECUTORCH_COMMIT}"
    )
    target_link_libraries(edgeflow_session_abi_test PRIVATE
        Threads::Threads
        EdgeFlowExecuTorchRuntime
        EdgeFlowExecuTorchDataLoader
        EdgeFlowExecuTorchCore
        EdgeFlowExecuTorchPortableKernels
    )
    if(APPLE)
        target_link_options(edgeflow_session_abi_test PRIVATE
            "-Wl,-force_load,${EXECUTORCH_PORTABLE_OPS_LIBRARY}"
        )
    else()
        target_link_options(edgeflow_session_abi_test PRIVATE
            "-Wl,--whole-archive,${EXECUTORCH_PORTABLE_OPS_LIBRARY},--no-whole-archive"
        )
    endif()
    set_target_properties(edgeflow_session_abi_test PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED YES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
    )
    add_test(NAME EdgeFlowSessionAbiTest
        COMMAND edgeflow_session_abi_test
            ${CMAKE_CURRENT_SOURCE_DIR}/models/tinycnn.pte
            ${CMAKE_CURRENT_SOURCE_DIR}/models/input.f32
            ${CMAKE_CURRENT_SOURCE_DIR}/models/expected.f32
    )
    set_tests_properties(EdgeFlowSessionAbiTest PROPERTIES TIMEOUT 180)

    # M5-A05 — scheduler conformance through the public C ABI: policy/admission
    # reasons, strict/best-effort estimates, deadlines, M4 budget reservation,
    # task lifecycle/wait/output/cancel/release, stats and a real TinyCNN task
    # executed by M5 workers through M4 session execution.
    add_executable(edgeflow_scheduler_abi_test
        tests/conformance/test_scheduler_abi.c
        tests/fixtures/runtime_test_support.cpp
        core/src/adapter/runtime_provider.cpp
        core/src/adapter/runtime_adapter_bridge.cpp
        core/src/adapter/executorch/executorch_adapter.cpp
        core/src/adapter/executorch/executorch_capabilities.cpp
        core/src/adapter/executorch/executorch_capabilities_snapshot.cpp
        core/src/adapter/executorch/executorch_error.cpp
        core/src/adapter/executorch/executorch_runtime_adapter.cpp
        core/src/adapter/executorch/register_runtime.cpp
        core/src/api/c_api.cpp
        core/src/api/c_api_buf.cpp
        core/src/api/c_api_model.cpp
        core/src/api/c_api_trust.cpp
        core/src/api/c_api_runtime.cpp
        core/src/api/c_api_session.cpp
        core/src/api/c_api_scheduler.cpp
        core/src/api/c_api_predictor.cpp
        core/src/api/c_api_run.cpp
        core/src/session/session_manager.cpp
        core/src/session/session_tokens.cpp
        core/src/scheduler/scheduler_policy.cpp
        core/src/scheduler/scheduler.cpp
        core/src/scheduler/scheduler_tokens.cpp
        core/src/resource/accounting.cpp
        core/src/resource/budget.cpp
        core/src/resource/eviction.cpp
        core/src/resource/governor.cpp
        core/src/buffer/output_owner.cpp
        core/src/compat/compatibility.cpp
        core/src/engine/version.cpp
        core/src/model/model_manifest.cpp
        core/src/model/model_registry.cpp
        core/src/model/sha256.cpp
    core/src/telemetry/telemetry_hub.cpp
        core/src/runtime/runtime_capabilities.cpp
        core/src/trust/archive.cpp
        core/src/trust/ed25519.cpp
        core/src/trust/integrity.cpp
        core/src/trust/trust_store.cpp
        core/src/trust/trust_verify.cpp
        core/src/trust/third_party/tweetnacl.c
        ${EDGEFLOW_TEST_CORE_SOURCES}
    )
    target_include_directories(edgeflow_scheduler_abi_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/core/src
        ${CMAKE_CURRENT_SOURCE_DIR}/core/include
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}
    )
    target_compile_definitions(edgeflow_scheduler_abi_test PRIVATE
        EDGEFLOW_EXECUTORCH_VERSION="${EDGEFLOW_EXECUTORCH_VERSION}"
        EDGEFLOW_EXECUTORCH_COMMIT="${EDGEFLOW_EXECUTORCH_COMMIT}"
    )
    target_link_libraries(edgeflow_scheduler_abi_test PRIVATE
        Threads::Threads
        EdgeFlowExecuTorchRuntime
        EdgeFlowExecuTorchDataLoader
        EdgeFlowExecuTorchCore
        EdgeFlowExecuTorchPortableKernels
    )
    if(APPLE)
        target_link_options(edgeflow_scheduler_abi_test PRIVATE
            "-Wl,-force_load,${EXECUTORCH_PORTABLE_OPS_LIBRARY}"
        )
    else()
        target_link_options(edgeflow_scheduler_abi_test PRIVATE
            "-Wl,--whole-archive,${EXECUTORCH_PORTABLE_OPS_LIBRARY},--no-whole-archive"
        )
    endif()
    set_target_properties(edgeflow_scheduler_abi_test PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED YES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
    )
    add_test(NAME EdgeFlowSchedulerAbiTest
        COMMAND edgeflow_scheduler_abi_test
            ${CMAKE_CURRENT_SOURCE_DIR}/models/tinycnn.pte
            ${CMAKE_CURRENT_SOURCE_DIR}/models/input.f32
            ${CMAKE_CURRENT_SOURCE_DIR}/models/expected.f32
    )
    set_tests_properties(EdgeFlowSchedulerAbiTest PROPERTIES TIMEOUT 180)

    # M6-A06 — pipeline conformance through the public C ABI: schema/compile
    # diagnostics + deterministic plan digest, conditional branch/merge through
    # M5, predicate/deadline/binding failures, and a real TinyCNN model node
    # executed by M5 workers through M4 session execution with golden parity.
    add_executable(edgeflow_pipeline_abi_test
        tests/conformance/test_pipeline_abi.c
        tests/fixtures/runtime_test_support.cpp
        core/src/adapter/runtime_provider.cpp
        core/src/adapter/runtime_adapter_bridge.cpp
        core/src/adapter/executorch/executorch_adapter.cpp
        core/src/adapter/executorch/executorch_capabilities.cpp
        core/src/adapter/executorch/executorch_capabilities_snapshot.cpp
        core/src/adapter/executorch/executorch_error.cpp
        core/src/adapter/executorch/executorch_runtime_adapter.cpp
        core/src/adapter/executorch/register_runtime.cpp
        core/src/api/c_api.cpp
        core/src/api/c_api_buf.cpp
        core/src/api/c_api_model.cpp
        core/src/api/c_api_trust.cpp
        core/src/api/c_api_runtime.cpp
        core/src/api/c_api_session.cpp
        core/src/api/c_api_scheduler.cpp
        core/src/api/c_api_pipeline.cpp
        core/src/api/c_api_predictor.cpp
        core/src/api/c_api_run.cpp
        core/src/session/session_manager.cpp
        core/src/session/session_tokens.cpp
        core/src/scheduler/scheduler_policy.cpp
        core/src/scheduler/scheduler.cpp
        core/src/scheduler/scheduler_tokens.cpp
        core/src/pipeline/pipeline_compiler.cpp
        core/src/pipeline/pipeline_router.cpp
        core/src/pipeline/pipeline_executor.cpp
        core/src/resource/accounting.cpp
        core/src/resource/budget.cpp
        core/src/resource/eviction.cpp
        core/src/resource/governor.cpp
        core/src/buffer/output_owner.cpp
        core/src/compat/compatibility.cpp
        core/src/engine/version.cpp
        core/src/model/model_manifest.cpp
        core/src/model/model_registry.cpp
        core/src/model/sha256.cpp
    core/src/telemetry/telemetry_hub.cpp
        core/src/runtime/runtime_capabilities.cpp
        core/src/trust/archive.cpp
        core/src/trust/ed25519.cpp
        core/src/trust/integrity.cpp
        core/src/trust/trust_store.cpp
        core/src/trust/trust_verify.cpp
        core/src/trust/third_party/tweetnacl.c
        ${EDGEFLOW_TEST_CORE_SOURCES}
    )
    target_include_directories(edgeflow_pipeline_abi_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/core/src
        ${CMAKE_CURRENT_SOURCE_DIR}/core/include
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}
    )
    target_compile_definitions(edgeflow_pipeline_abi_test PRIVATE
        EDGEFLOW_EXECUTORCH_VERSION="${EDGEFLOW_EXECUTORCH_VERSION}"
        EDGEFLOW_EXECUTORCH_COMMIT="${EDGEFLOW_EXECUTORCH_COMMIT}"
    )
    target_link_libraries(edgeflow_pipeline_abi_test PRIVATE
        Threads::Threads
        EdgeFlowExecuTorchRuntime
        EdgeFlowExecuTorchDataLoader
        EdgeFlowExecuTorchCore
        EdgeFlowExecuTorchPortableKernels
    )
    if(APPLE)
        target_link_options(edgeflow_pipeline_abi_test PRIVATE
            "-Wl,-force_load,${EXECUTORCH_PORTABLE_OPS_LIBRARY}"
        )
    else()
        target_link_options(edgeflow_pipeline_abi_test PRIVATE
            "-Wl,--whole-archive,${EXECUTORCH_PORTABLE_OPS_LIBRARY},--no-whole-archive"
        )
    endif()
    set_target_properties(edgeflow_pipeline_abi_test PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED YES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
    )
    add_test(NAME EdgeFlowPipelineAbiTest
        COMMAND edgeflow_pipeline_abi_test
            ${CMAKE_CURRENT_SOURCE_DIR}/models/tinycnn.pte
            ${CMAKE_CURRENT_SOURCE_DIR}/models/input.f32
            ${CMAKE_CURRENT_SOURCE_DIR}/models/expected.f32
    )
    set_tests_properties(EdgeFlowPipelineAbiTest PROPERTIES TIMEOUT 180)

    # M7-A05 — telemetry conformance through the public C ABI: closed
    # schema/privacy probes, disabled early return, bounded ring/export/metrics,
    # report histograms/provenance, and real correlated M6->M5->M4 TinyCNN
    # session trace + eviction + failed/deadline run inspection.
    add_executable(edgeflow_telemetry_abi_test
        tests/conformance/test_telemetry_abi.c
        tests/fixtures/runtime_test_support.cpp
        core/src/adapter/runtime_provider.cpp
        core/src/adapter/runtime_adapter_bridge.cpp
        core/src/adapter/executorch/executorch_adapter.cpp
        core/src/adapter/executorch/executorch_capabilities.cpp
        core/src/adapter/executorch/executorch_capabilities_snapshot.cpp
        core/src/adapter/executorch/executorch_error.cpp
        core/src/adapter/executorch/executorch_runtime_adapter.cpp
        core/src/adapter/executorch/register_runtime.cpp
        core/src/api/c_api.cpp
        core/src/api/c_api_buf.cpp
        core/src/api/c_api_model.cpp
        core/src/api/c_api_trust.cpp
        core/src/api/c_api_runtime.cpp
        core/src/api/c_api_session.cpp
        core/src/api/c_api_scheduler.cpp
        core/src/api/c_api_pipeline.cpp
        core/src/api/c_api_telemetry.cpp
        core/src/api/c_api_predictor.cpp
        core/src/api/c_api_run.cpp
        core/src/session/session_manager.cpp
        core/src/session/session_tokens.cpp
        core/src/scheduler/scheduler_policy.cpp
        core/src/scheduler/scheduler.cpp
        core/src/scheduler/scheduler_tokens.cpp
        core/src/pipeline/pipeline_compiler.cpp
        core/src/pipeline/pipeline_router.cpp
        core/src/pipeline/pipeline_executor.cpp
        core/src/telemetry/telemetry_hub.cpp
        core/src/runtime/runtime_capabilities.cpp
        core/src/resource/accounting.cpp
        core/src/resource/budget.cpp
        core/src/resource/eviction.cpp
        core/src/resource/governor.cpp
        core/src/buffer/output_owner.cpp
        core/src/compat/compatibility.cpp
        core/src/engine/version.cpp
        core/src/model/model_manifest.cpp
        core/src/model/model_registry.cpp
        core/src/model/sha256.cpp
        core/src/trust/archive.cpp
        core/src/trust/ed25519.cpp
        core/src/trust/integrity.cpp
        core/src/trust/trust_store.cpp
        core/src/trust/trust_verify.cpp
        core/src/trust/third_party/tweetnacl.c
        ${EDGEFLOW_TEST_CORE_SOURCES}
    )
    target_include_directories(edgeflow_telemetry_abi_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/core/src
        ${CMAKE_CURRENT_SOURCE_DIR}/core/include
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}
    )
    target_compile_definitions(edgeflow_telemetry_abi_test PRIVATE
        EDGEFLOW_EXECUTORCH_VERSION="${EDGEFLOW_EXECUTORCH_VERSION}"
        EDGEFLOW_EXECUTORCH_COMMIT="${EDGEFLOW_EXECUTORCH_COMMIT}"
    )
    target_link_libraries(edgeflow_telemetry_abi_test PRIVATE
        Threads::Threads
        EdgeFlowExecuTorchRuntime
        EdgeFlowExecuTorchDataLoader
        EdgeFlowExecuTorchCore
        EdgeFlowExecuTorchPortableKernels
    )
    if(APPLE)
        target_link_options(edgeflow_telemetry_abi_test PRIVATE
            "-Wl,-force_load,${EXECUTORCH_PORTABLE_OPS_LIBRARY}"
        )
    else()
        target_link_options(edgeflow_telemetry_abi_test PRIVATE
            "-Wl,--whole-archive,${EXECUTORCH_PORTABLE_OPS_LIBRARY},--no-whole-archive"
        )
    endif()
    set_target_properties(edgeflow_telemetry_abi_test PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED YES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
    )
    add_test(NAME EdgeFlowTelemetryAbiTest
        COMMAND edgeflow_telemetry_abi_test
            ${CMAKE_CURRENT_SOURCE_DIR}/models/tinycnn.pte
            ${CMAKE_CURRENT_SOURCE_DIR}/models/input.f32
            ${CMAKE_CURRENT_SOURCE_DIR}/models/expected.f32
    )
    set_tests_properties(EdgeFlowTelemetryAbiTest PROPERTIES TIMEOUT 180)

add_executable(edgeflow_stream_abi_test
        tests/conformance/test_stream_abi.c
        tests/fixtures/runtime_test_support.cpp
        core/src/adapter/runtime_provider.cpp
        core/src/adapter/runtime_adapter_bridge.cpp
        core/src/adapter/executorch/executorch_adapter.cpp
        core/src/adapter/executorch/executorch_capabilities.cpp
        core/src/adapter/executorch/executorch_capabilities_snapshot.cpp
        core/src/adapter/executorch/executorch_error.cpp
        core/src/adapter/executorch/executorch_runtime_adapter.cpp
        core/src/adapter/executorch/register_runtime.cpp
        core/src/api/c_api.cpp
        core/src/api/c_api_buf.cpp
        core/src/api/c_api_model.cpp
        core/src/api/c_api_trust.cpp
        core/src/api/c_api_runtime.cpp
        core/src/api/c_api_session.cpp
        core/src/api/c_api_scheduler.cpp
        core/src/api/c_api_pipeline.cpp
        core/src/api/c_api_telemetry.cpp
        core/src/api/c_api_stream.cpp
        core/src/api/c_api_predictor.cpp
        core/src/api/c_api_run.cpp
        core/src/session/session_manager.cpp
        core/src/session/session_tokens.cpp
        core/src/scheduler/scheduler_policy.cpp
        core/src/scheduler/scheduler.cpp
        core/src/scheduler/scheduler_tokens.cpp
        core/src/pipeline/pipeline_compiler.cpp
        core/src/pipeline/pipeline_router.cpp
        core/src/pipeline/pipeline_executor.cpp
        core/src/telemetry/telemetry_hub.cpp
        core/src/stream/stream_engine.cpp
        core/src/runtime/runtime_capabilities.cpp
        core/src/resource/accounting.cpp
        core/src/resource/budget.cpp
        core/src/resource/eviction.cpp
        core/src/resource/governor.cpp
        core/src/buffer/output_owner.cpp
        core/src/compat/compatibility.cpp
        core/src/engine/version.cpp
        core/src/model/model_manifest.cpp
        core/src/model/model_registry.cpp
        core/src/model/sha256.cpp
        core/src/trust/archive.cpp
        core/src/trust/ed25519.cpp
        core/src/trust/integrity.cpp
        core/src/trust/trust_store.cpp
        core/src/trust/trust_verify.cpp
        core/src/trust/third_party/tweetnacl.c
        ${EDGEFLOW_TEST_CORE_SOURCES}
    )
    target_include_directories(edgeflow_stream_abi_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/core/src
        ${CMAKE_CURRENT_SOURCE_DIR}/core/include
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}
    )
    target_compile_definitions(edgeflow_stream_abi_test PRIVATE
        EDGEFLOW_EXECUTORCH_VERSION="${EDGEFLOW_EXECUTORCH_VERSION}"
        EDGEFLOW_EXECUTORCH_COMMIT="${EDGEFLOW_EXECUTORCH_COMMIT}"
    )
    target_link_libraries(edgeflow_stream_abi_test PRIVATE
        Threads::Threads
        EdgeFlowExecuTorchRuntime
        EdgeFlowExecuTorchDataLoader
        EdgeFlowExecuTorchCore
        EdgeFlowExecuTorchPortableKernels
    )
    if(APPLE)
        target_link_options(edgeflow_stream_abi_test PRIVATE
            "-Wl,-force_load,${EXECUTORCH_PORTABLE_OPS_LIBRARY}"
        )
    else()
        target_link_options(edgeflow_stream_abi_test PRIVATE
            "-Wl,--whole-archive,${EXECUTORCH_PORTABLE_OPS_LIBRARY},--no-whole-archive"
        )
    endif()
    set_target_properties(edgeflow_stream_abi_test PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED YES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
    )
    add_test(NAME EdgeFlowStreamAbiTest
        COMMAND edgeflow_stream_abi_test
            ${CMAKE_CURRENT_SOURCE_DIR}/models/tinycnn.pte
            ${CMAKE_CURRENT_SOURCE_DIR}/models/input.f32
            ${CMAKE_CURRENT_SOURCE_DIR}/models/expected.f32
    )
    set_tests_properties(EdgeFlowStreamAbiTest PROPERTIES TIMEOUT 180)

add_executable(edgeflow_contract_abi_test
        tests/conformance/test_contract_abi.c
        tests/fixtures/runtime_test_support.cpp
        core/src/adapter/runtime_provider.cpp
        core/src/adapter/runtime_adapter_bridge.cpp
        core/src/adapter/executorch/executorch_adapter.cpp
        core/src/adapter/executorch/executorch_capabilities.cpp
        core/src/adapter/executorch/executorch_capabilities_snapshot.cpp
        core/src/adapter/executorch/executorch_error.cpp
        core/src/adapter/executorch/executorch_runtime_adapter.cpp
        core/src/adapter/executorch/register_runtime.cpp
        core/src/api/c_api.cpp
        core/src/api/c_api_buf.cpp
        core/src/api/c_api_model.cpp
        core/src/api/c_api_trust.cpp
        core/src/api/c_api_runtime.cpp
        core/src/api/c_api_session.cpp
        core/src/api/c_api_scheduler.cpp
        core/src/api/c_api_pipeline.cpp
        core/src/api/c_api_telemetry.cpp
        core/src/api/c_api_contract.cpp
        core/src/api/c_api_contract_predictor.cpp
        core/src/api/c_api_predictor.cpp
        core/src/api/c_api_run.cpp
        core/src/session/session_manager.cpp
        core/src/session/session_tokens.cpp
        core/src/scheduler/scheduler_policy.cpp
        core/src/scheduler/scheduler.cpp
        core/src/scheduler/scheduler_tokens.cpp
        core/src/pipeline/pipeline_compiler.cpp
        core/src/pipeline/pipeline_router.cpp
        core/src/pipeline/pipeline_executor.cpp
        core/src/telemetry/telemetry_hub.cpp
        core/src/contract/contract_engine.cpp
        core/src/contract/predictor_registry.cpp
        core/src/runtime/runtime_capabilities.cpp
        core/src/resource/accounting.cpp
        core/src/resource/budget.cpp
        core/src/resource/eviction.cpp
        core/src/resource/governor.cpp
        core/src/buffer/output_owner.cpp
        core/src/compat/compatibility.cpp
        core/src/engine/version.cpp
        core/src/model/model_manifest.cpp
        core/src/model/model_registry.cpp
        core/src/model/sha256.cpp
        core/src/trust/archive.cpp
        core/src/trust/ed25519.cpp
        core/src/trust/integrity.cpp
        core/src/trust/trust_store.cpp
        core/src/trust/trust_verify.cpp
        core/src/trust/third_party/tweetnacl.c
        ${EDGEFLOW_TEST_CORE_SOURCES}
    )
    target_include_directories(edgeflow_contract_abi_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/core/src
        ${CMAKE_CURRENT_SOURCE_DIR}/core/include
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${EDGEFLOW_EXECUTORCH_INCLUDE_DIRS}
    )
    target_compile_definitions(edgeflow_contract_abi_test PRIVATE
        EDGEFLOW_EXECUTORCH_VERSION="${EDGEFLOW_EXECUTORCH_VERSION}"
        EDGEFLOW_EXECUTORCH_COMMIT="${EDGEFLOW_EXECUTORCH_COMMIT}"
    )
    target_link_libraries(edgeflow_contract_abi_test PRIVATE
        Threads::Threads
        EdgeFlowExecuTorchRuntime
        EdgeFlowExecuTorchDataLoader
        EdgeFlowExecuTorchCore
        EdgeFlowExecuTorchPortableKernels
    )
    if(APPLE)
        target_link_options(edgeflow_contract_abi_test PRIVATE
            "-Wl,-force_load,${EXECUTORCH_PORTABLE_OPS_LIBRARY}"
        )
    else()
        target_link_options(edgeflow_contract_abi_test PRIVATE
            "-Wl,--whole-archive,${EXECUTORCH_PORTABLE_OPS_LIBRARY},--no-whole-archive"
        )
    endif()
    set_target_properties(edgeflow_contract_abi_test PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED YES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
    )
    add_test(NAME EdgeFlowContractAbiTest
        COMMAND edgeflow_contract_abi_test
            ${CMAKE_CURRENT_SOURCE_DIR}/models/tinycnn.pte
            ${CMAKE_CURRENT_SOURCE_DIR}/models/input.f32
            ${CMAKE_CURRENT_SOURCE_DIR}/models/expected.f32
    )
    set_tests_properties(EdgeFlowContractAbiTest PROPERTIES TIMEOUT 180)
endif()

add_executable(edgeflow_tests tests/test_edgeflow.cpp)
target_link_libraries(edgeflow_tests PRIVATE edgeflow::edgeflow)
add_test(NAME EdgeFlowCoreTest COMMAND edgeflow_tests)

add_executable(edgeflow_engine_test
    tests/unit/test_engine.cpp
    core/src/engine/engine.cpp
    core/src/engine/engine_config.cpp
    core/src/execution/execution_dispatcher.cpp
    core/src/predictor/predictor.cpp
    core/src/run/run.cpp
    core/src/api/handle_registry.cpp
    core/src/engine/handle_table.cpp
    core/src/error/error.cpp
    core/src/tensor/dtype.cpp
    core/src/tensor/tensor_validation.cpp
    core/src/buffer/buffer.cpp
)
target_include_directories(edgeflow_engine_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_link_libraries(edgeflow_engine_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowEngineUnitTest COMMAND edgeflow_engine_test)


add_executable(edgeflow_handle_registry_test
    tests/unit/test_handle_registry.cpp
    ${EDGEFLOW_TEST_CORE_SOURCES}
)
target_include_directories(edgeflow_handle_registry_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_link_libraries(edgeflow_handle_registry_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowHandleRegistryUnitTest COMMAND edgeflow_handle_registry_test)

add_executable(edgeflow_buffer_test
    tests/unit/test_buffer.cpp
    core/src/buffer/buffer.cpp
    core/src/buffer/output_owner.cpp
)
target_include_directories(edgeflow_buffer_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_link_libraries(edgeflow_buffer_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowBufferUnitTest COMMAND edgeflow_buffer_test)

add_executable(edgeflow_public_header_test
    tests/conformance/test_public_header.c
)
target_link_libraries(edgeflow_public_header_test PRIVATE edgeflow::edgeflow)
set_target_properties(edgeflow_public_header_test PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
)
add_test(NAME EdgeFlowPublicHeaderTest COMMAND edgeflow_public_header_test)

add_executable(edgeflow_tensor_layout_test
    tests/conformance/test_tensor_layout.c
)
target_include_directories(edgeflow_tensor_layout_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
set_target_properties(edgeflow_tensor_layout_test PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
)
add_test(NAME EdgeFlowTensorLayoutTest COMMAND edgeflow_tensor_layout_test)

# ---------------------------------------------------------------------------
# M1 — Model management and local lifecycle (ADR-0018).
# ---------------------------------------------------------------------------
add_executable(edgeflow_model_lifecycle_test
    tests/unit/test_model_lifecycle.cpp
    core/src/model/model_manifest.cpp
    core/src/model/model_registry.cpp
    core/src/model/sha256.cpp
    core/src/telemetry/telemetry_hub.cpp
        core/src/runtime/runtime_capabilities.cpp
    core/src/error/error.cpp
)
target_include_directories(edgeflow_model_lifecycle_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
)
target_compile_features(edgeflow_model_lifecycle_test PRIVATE cxx_std_17)
target_link_libraries(edgeflow_model_lifecycle_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowModelLifecycleTest COMMAND edgeflow_model_lifecycle_test)

# ---------------------------------------------------------------------------
# M2 — Trust and integrity (ADR-0019).
# ---------------------------------------------------------------------------
# M5-A01..A05 — deterministic scheduler policy, bounded priority queues/aging,
# admission/deadlines/cancellation, reservations, replay trace and negative
# controls (internal fake clock/executors; ADR-0022).
add_executable(edgeflow_scheduler_test
    tests/unit/test_scheduler.cpp
    core/src/scheduler/scheduler_policy.cpp
    core/src/scheduler/scheduler.cpp
    core/src/scheduler/scheduler_tokens.cpp
    core/src/resource/accounting.cpp
    core/src/resource/budget.cpp
    core/src/resource/eviction.cpp
    core/src/resource/governor.cpp
    core/src/buffer/buffer.cpp
    core/src/model/sha256.cpp
    core/src/telemetry/telemetry_hub.cpp
        core/src/runtime/runtime_capabilities.cpp
    core/src/tensor/dtype.cpp
    core/src/error/error.cpp
)
target_include_directories(edgeflow_scheduler_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_scheduler_test PRIVATE cxx_std_17)
target_link_libraries(edgeflow_scheduler_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowSchedulerUnitTest COMMAND edgeflow_scheduler_test)

# M6-A01..A06 — pipeline schema/compiler, typed routing/ownership, conditional
# branches/failure policies, M5-submitted execution, fuzzing and negative
# controls (internal fake scheduler/model executor + real M5 worker test).
add_executable(edgeflow_pipeline_test
    tests/unit/test_pipeline.cpp
    core/src/pipeline/pipeline_compiler.cpp
    core/src/pipeline/pipeline_router.cpp
    core/src/pipeline/pipeline_executor.cpp
    core/src/scheduler/scheduler_policy.cpp
    core/src/scheduler/scheduler.cpp
    core/src/scheduler/scheduler_tokens.cpp
    core/src/resource/accounting.cpp
    core/src/resource/budget.cpp
    core/src/resource/eviction.cpp
    core/src/resource/governor.cpp
    core/src/buffer/buffer.cpp
    core/src/model/sha256.cpp
    core/src/telemetry/telemetry_hub.cpp
        core/src/runtime/runtime_capabilities.cpp
    core/src/tensor/dtype.cpp
    core/src/error/error.cpp
)
target_include_directories(edgeflow_pipeline_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_pipeline_test PRIVATE cxx_std_17)
target_link_libraries(edgeflow_pipeline_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowPipelineUnitTest COMMAND edgeflow_pipeline_test)

# M7-A01..A05 — telemetry schema/privacy, bounded ring/export, metrics/report,
# correlated M5/M6 traces, inspector/run reconstruction, overhead measurement.
add_executable(edgeflow_telemetry_test
    tests/unit/test_telemetry.cpp
    core/src/telemetry/telemetry_hub.cpp
        core/src/runtime/runtime_capabilities.cpp
    core/src/pipeline/pipeline_compiler.cpp
    core/src/pipeline/pipeline_router.cpp
    core/src/pipeline/pipeline_executor.cpp
    core/src/scheduler/scheduler_policy.cpp
    core/src/scheduler/scheduler.cpp
    core/src/scheduler/scheduler_tokens.cpp
    core/src/resource/accounting.cpp
    core/src/resource/budget.cpp
    core/src/resource/eviction.cpp
    core/src/resource/governor.cpp
    core/src/buffer/buffer.cpp
    core/src/model/sha256.cpp
    core/src/tensor/dtype.cpp
    core/src/error/error.cpp
)
target_include_directories(edgeflow_telemetry_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_telemetry_test PRIVATE cxx_std_17)
target_link_libraries(edgeflow_telemetry_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowTelemetryUnitTest COMMAND edgeflow_telemetry_test)

# M8-A01..A05 — contract schema/round-trip/four-layer validation, allowlisted
# operation/conversion registry, predictor spec serialization/registry.
add_executable(edgeflow_contract_test
    tests/unit/test_contract.cpp
    core/src/contract/contract_engine.cpp
    core/src/contract/predictor_registry.cpp
    core/src/runtime/runtime_capabilities.cpp
    core/src/model/model_registry.cpp
    core/src/model/model_manifest.cpp
    core/src/model/sha256.cpp
    core/src/buffer/buffer.cpp
    core/src/tensor/dtype.cpp
    core/src/error/error.cpp
)
target_include_directories(edgeflow_contract_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_contract_test PRIVATE cxx_std_17)
target_link_libraries(edgeflow_contract_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowContractUnitTest COMMAND edgeflow_contract_test)

# M9-A01..A05 — reliability taxonomy/retries/breakers/fallback/adaptive/replay.
add_executable(edgeflow_reliability_test
    tests/unit/test_reliability.cpp
    core/src/reliability/reliability.cpp
    core/src/telemetry/telemetry_hub.cpp
    core/src/model/sha256.cpp
    core/src/error/error.cpp
)
target_include_directories(edgeflow_reliability_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_reliability_test PRIVATE cxx_std_17)
target_link_libraries(edgeflow_reliability_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowReliabilityUnitTest COMMAND edgeflow_reliability_test)

# M9-A05 conformance through the public C ABI.
add_executable(edgeflow_reliability_abi_test
    tests/conformance/test_reliability_abi.c
    core/src/api/c_api_reliability.cpp
    core/src/api/c_api_telemetry.cpp
    core/src/reliability/reliability.cpp
    core/src/telemetry/telemetry_hub.cpp
    core/src/model/sha256.cpp
    core/src/error/error.cpp
)
target_include_directories(edgeflow_reliability_abi_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_reliability_abi_test PRIVATE cxx_std_17)
target_link_libraries(edgeflow_reliability_abi_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowReliabilityAbiTest COMMAND edgeflow_reliability_abi_test)

# M10-A01..A06 stream data plane unit/soak tests.
# M14-A06 host CLI and manifest tooling (reuses core canonical manifest + SHA-256).
add_executable(edgeflow_cli
    core/tools/edgeflow_cli.cpp
    core/src/model/model_manifest.cpp
    core/src/model/sha256.cpp
    core/src/error/error.cpp
)
target_include_directories(edgeflow_cli PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_cli PRIVATE cxx_std_17)
add_executable(edgeflow_stream_test
    tests/unit/test_stream.cpp
    core/src/stream/stream_engine.cpp
    core/src/error/error.cpp
)
target_include_directories(edgeflow_stream_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_stream_test PRIVATE cxx_std_17)
target_link_libraries(edgeflow_stream_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowStreamUnitTest COMMAND edgeflow_stream_test)

# M4-A01..A05 — session manager state machine, single-flight load, leases,
# close/drain, quarantine, resource ledger and execution concurrency (fake M3
# adapter provider, deterministic barriers).
add_executable(edgeflow_session_manager_test
    tests/unit/test_session_manager.cpp
    core/src/session/session_manager.cpp
    core/src/session/session_tokens.cpp
    core/src/adapter/runtime_provider.cpp
    core/src/runtime/runtime_capabilities.cpp
    core/src/model/model_manifest.cpp
    core/src/model/model_registry.cpp
    core/src/model/sha256.cpp
    core/src/telemetry/telemetry_hub.cpp
    core/src/resource/accounting.cpp
    core/src/resource/budget.cpp
    core/src/resource/eviction.cpp
    core/src/resource/governor.cpp
    core/src/buffer/buffer.cpp
    core/src/tensor/dtype.cpp
    core/src/tensor/tensor_validation.cpp
    core/src/error/error.cpp
)
target_include_directories(edgeflow_session_manager_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_session_manager_test PRIVATE cxx_std_17)
target_link_libraries(edgeflow_session_manager_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowSessionManagerUnitTest COMMAND edgeflow_session_manager_test)

# M3-A01/A04 — internal RuntimeAdapter seam contract, fake adapter lifecycle,
# error/cleanup/ownership rules, bridge and provider registration.
add_executable(edgeflow_runtime_adapter_test
    tests/unit/test_runtime_adapter.cpp
    core/src/adapter/runtime_provider.cpp
    core/src/adapter/runtime_adapter_bridge.cpp
    core/src/buffer/buffer.cpp
    core/src/tensor/dtype.cpp
    core/src/error/error.cpp
)
target_include_directories(edgeflow_runtime_adapter_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_runtime_adapter_test PRIVATE cxx_std_17)
target_link_libraries(edgeflow_runtime_adapter_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowRuntimeAdapterUnitTest COMMAND edgeflow_runtime_adapter_test)

# M3-A02 — capability provenance validation, canonical serialization and
# snapshot staleness (runtime-neutral internal helpers).
add_executable(edgeflow_runtime_capabilities_test
    tests/unit/test_runtime_capabilities.cpp
    core/src/runtime/runtime_capabilities.cpp
    core/src/model/sha256.cpp
    core/src/telemetry/telemetry_hub.cpp
)
target_include_directories(edgeflow_runtime_capabilities_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_runtime_capabilities_test PRIVATE cxx_std_17)
add_test(NAME EdgeFlowRuntimeCapabilitiesUnitTest COMMAND edgeflow_runtime_capabilities_test)

add_executable(edgeflow_trust_integrity_test
    tests/unit/test_trust_integrity.cpp
    core/src/trust/ed25519.cpp
    core/src/trust/trust_verify.cpp
    core/src/trust/trust_store.cpp
    core/src/trust/integrity.cpp
    core/src/trust/archive.cpp
    core/src/trust/third_party/tweetnacl.c
    core/src/model/model_manifest.cpp
    core/src/model/sha256.cpp
    core/src/telemetry/telemetry_hub.cpp
        core/src/runtime/runtime_capabilities.cpp
    core/src/error/error.cpp
)
target_include_directories(edgeflow_trust_integrity_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
)
target_compile_features(edgeflow_trust_integrity_test PRIVATE cxx_std_17)
set_target_properties(edgeflow_trust_integrity_test PROPERTIES C_STANDARD 99)
target_link_libraries(edgeflow_trust_integrity_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowTrustIntegrityTest COMMAND edgeflow_trust_integrity_test)

add_executable(edgeflow_trust_abi_test
    tests/conformance/test_trust_abi.c
)
target_include_directories(edgeflow_trust_abi_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
)
target_link_libraries(edgeflow_trust_abi_test PRIVATE edgeflow::edgeflow)
set_target_properties(edgeflow_trust_abi_test PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
)
add_test(NAME EdgeFlowTrustAbiTest
    COMMAND edgeflow_trust_abi_test ${CMAKE_CURRENT_BINARY_DIR}
)
set_tests_properties(EdgeFlowTrustAbiTest PROPERTIES TIMEOUT 120)

add_executable(edgeflow_model_abi_test
    tests/conformance/test_model_abi.c
)
target_link_libraries(edgeflow_model_abi_test PRIVATE edgeflow::edgeflow)
set_target_properties(edgeflow_model_abi_test PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
)
add_test(NAME EdgeFlowModelAbiTest
    COMMAND edgeflow_model_abi_test ${CMAKE_CURRENT_BINARY_DIR}
)

add_executable(edgeflow_dtype_test
    tests/unit/test_dtype.cpp
    core/src/tensor/dtype.cpp
)
target_include_directories(edgeflow_dtype_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
add_test(NAME EdgeFlowDtypeTest COMMAND edgeflow_dtype_test)

add_executable(edgeflow_tensor_spec_test
    tests/unit/test_tensor_spec.cpp
)
target_include_directories(edgeflow_tensor_spec_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
add_test(NAME EdgeFlowTensorSpecTest COMMAND edgeflow_tensor_spec_test)

add_executable(edgeflow_tensor_validation_test
    tests/unit/test_tensor_validation.cpp
    core/src/tensor/dtype.cpp
    core/src/tensor/tensor_validation.cpp
    core/src/error/error.cpp
)
target_include_directories(edgeflow_tensor_validation_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
add_test(NAME EdgeFlowTensorValidationTest COMMAND edgeflow_tensor_validation_test)

add_executable(edgeflow_error_unit_test
    tests/unit/test_error.cpp
    core/src/error/error.cpp
)
target_include_directories(edgeflow_error_unit_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_link_libraries(edgeflow_error_unit_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowErrorUnitTest COMMAND edgeflow_error_unit_test)

add_executable(edgeflow_handle_table_test
    tests/unit/test_handle_table.cpp
    core/src/engine/handle_table.cpp
)
target_include_directories(edgeflow_handle_table_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
)
target_link_libraries(edgeflow_handle_table_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowHandleTableTest COMMAND edgeflow_handle_table_test)

add_executable(edgeflow_engine_config_test
    tests/unit/test_engine_config.cpp
    core/src/engine/engine_config.cpp
    core/src/error/error.cpp
)
target_include_directories(edgeflow_engine_config_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
add_test(NAME EdgeFlowEngineConfigTest COMMAND edgeflow_engine_config_test)

add_executable(edgeflow_demo
    examples/native/edgeflow_demo.c
)

target_link_libraries(edgeflow_demo
    PRIVATE edgeflow::edgeflow
)

set_target_properties(edgeflow_demo PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
)

add_executable(edgeflow_engine_lifecycle_test
    tests/conformance/test_engine_lifecycle.c
)
target_link_libraries(edgeflow_engine_lifecycle_test PRIVATE edgeflow::edgeflow)
set_target_properties(edgeflow_engine_lifecycle_test PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
)
add_test(NAME EdgeFlowEngineLifecycleTest COMMAND edgeflow_engine_lifecycle_test)

add_executable(edgeflow_buffer_abi_test
    tests/conformance/test_buffer_abi.c
)
target_link_libraries(edgeflow_buffer_abi_test PRIVATE edgeflow::edgeflow)
set_target_properties(edgeflow_buffer_abi_test PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
)
add_test(NAME EdgeFlowBufferAbiTest COMMAND edgeflow_buffer_abi_test)

add_executable(edgeflow_predictor_test
    tests/unit/test_predictor.cpp
    ${EDGEFLOW_TEST_CORE_SOURCES}
)
target_include_directories(edgeflow_predictor_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
)
target_link_libraries(edgeflow_predictor_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowPredictorUnitTest COMMAND edgeflow_predictor_test)

# The conformance binary compiles the C ABI and its dependencies itself rather
# than linking the shared library: the internal registry and executor factory
# are hidden symbols, and a test must not end up with two registries.
add_executable(edgeflow_predictor_abi_test
    tests/conformance/test_predictor_abi.c
    tests/fixtures/predictor_test_support.cpp
    core/src/api/c_api.cpp
    core/src/api/c_api_buf.cpp
    core/src/api/c_api_predictor.cpp
    core/src/api/c_api_run.cpp
    core/src/buffer/output_owner.cpp
    core/src/engine/version.cpp
    ${EDGEFLOW_TEST_CORE_SOURCES}
)
target_include_directories(edgeflow_predictor_abi_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
)
target_link_libraries(edgeflow_predictor_abi_test PRIVATE Threads::Threads)
set_target_properties(edgeflow_predictor_abi_test PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED YES
)
add_test(NAME EdgeFlowPredictorAbiTest COMMAND edgeflow_predictor_abi_test)

add_executable(edgeflow_run_test
    tests/unit/test_run.cpp
    ${EDGEFLOW_TEST_CORE_SOURCES}
)
target_include_directories(edgeflow_run_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
)
target_link_libraries(edgeflow_run_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowRunUnitTest COMMAND edgeflow_run_test)

add_executable(edgeflow_run_abi_test
    tests/conformance/test_run_api.c
    tests/fixtures/predictor_test_support.cpp
    core/src/api/c_api.cpp
    core/src/api/c_api_buf.cpp
    core/src/api/c_api_predictor.cpp
    core/src/api/c_api_run.cpp
    core/src/buffer/output_owner.cpp
    core/src/engine/version.cpp
    ${EDGEFLOW_TEST_CORE_SOURCES}
)
target_include_directories(edgeflow_run_abi_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
)
target_link_libraries(edgeflow_run_abi_test PRIVATE Threads::Threads)
set_target_properties(edgeflow_run_abi_test PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED YES
)
add_test(NAME EdgeFlowRunAbiTest COMMAND edgeflow_run_abi_test)

# A11 — ABI versioning. The layout test compiles the live headers only; the frozen
# test compiles a copied v1 header set and links the current library, which is what
# turns "we did not break callers" into a build failure instead of a promise.
add_executable(edgeflow_abi_layout_test
    tests/conformance/test_abi_layout_v1.c
)
target_include_directories(edgeflow_abi_layout_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
set_target_properties(edgeflow_abi_layout_test PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
)
add_test(NAME EdgeFlowAbiLayoutTest COMMAND edgeflow_abi_layout_test)

add_executable(edgeflow_abi_frozen_test
    tests/conformance/test_abi_frozen_v1.c
)
target_include_directories(edgeflow_abi_frozen_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/conformance/frozen_v1
)
target_link_libraries(edgeflow_abi_frozen_test PRIVATE edgeflow::edgeflow)
set_target_properties(edgeflow_abi_frozen_test PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
)
add_test(NAME EdgeFlowAbiFrozenTest COMMAND edgeflow_abi_frozen_test)

# A12 — negative matrix across every exported function.
add_executable(edgeflow_negative_matrix_test
    tests/conformance/test_negative_matrix.c
    tests/fixtures/predictor_test_support.cpp
    core/src/api/c_api.cpp
    core/src/api/c_api_buf.cpp
    core/src/api/c_api_predictor.cpp
    core/src/api/c_api_run.cpp
    core/src/buffer/output_owner.cpp
    core/src/engine/version.cpp
    ${EDGEFLOW_TEST_CORE_SOURCES}
)
target_include_directories(edgeflow_negative_matrix_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
)
target_link_libraries(edgeflow_negative_matrix_test PRIVATE Threads::Threads)
set_target_properties(edgeflow_negative_matrix_test PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED YES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED YES
)
add_test(NAME EdgeFlowNegativeMatrixTest COMMAND edgeflow_negative_matrix_test)

# W3-A01 — adapter boundary contract, driven through a fake adapter. Deliberately
# does NOT add the ExecuTorch include directories: if the seam ever needed a
# runtime header, this target would fail to compile.
add_executable(edgeflow_adapter_contract_test
    tests/unit/test_adapter_contract.cpp
    ${EDGEFLOW_TEST_CORE_SOURCES}
)
target_include_directories(edgeflow_adapter_contract_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
)
target_link_libraries(edgeflow_adapter_contract_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowAdapterContractTest COMMAND edgeflow_adapter_contract_test)

# W4-A01 — compatibility data model (ADR-0006). Synthetic records only; the
# translation unit compiles directly so no internal symbol is exported.
add_executable(edgeflow_compatibility_test
    tests/unit/test_compatibility.cpp
    core/src/compat/compatibility.cpp
    core/src/tensor/dtype.cpp
)
target_include_directories(edgeflow_compatibility_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_compatibility_test PRIVATE cxx_std_17)
add_test(NAME EdgeFlowCompatibilityResolverTest COMMAND edgeflow_compatibility_test)

# W4-A03…A05 — requirement extraction, compatibility rules and candidate
# resolution. Synthetic records only; compat sources are compiled directly so
# no internal symbol is exported from the shared library.
set(EDGEFLOW_COMPAT_TEST_SOURCES
    core/src/compat/compatibility.cpp
    core/src/compat/requirements.cpp
    core/src/compat/rules.cpp
    core/src/compat/resolver.cpp
    core/src/tensor/dtype.cpp
)

add_executable(edgeflow_model_requirements_test
    tests/unit/test_requirements.cpp
    ${EDGEFLOW_COMPAT_TEST_SOURCES}
)
target_include_directories(edgeflow_model_requirements_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_model_requirements_test PRIVATE cxx_std_17)
add_test(NAME EdgeFlowModelRequirementsTest COMMAND edgeflow_model_requirements_test)

add_executable(edgeflow_compat_rules_test
    tests/unit/test_compat_rules.cpp
    ${EDGEFLOW_COMPAT_TEST_SOURCES}
)
target_include_directories(edgeflow_compat_rules_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_compat_rules_test PRIVATE cxx_std_17)
add_test(NAME EdgeFlowCompatibilityRulesTest COMMAND edgeflow_compat_rules_test)

add_executable(edgeflow_candidate_resolution_test
    tests/unit/test_compat_resolver.cpp
    ${EDGEFLOW_COMPAT_TEST_SOURCES}
)
target_include_directories(edgeflow_candidate_resolution_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_candidate_resolution_test PRIVATE cxx_std_17)
add_test(NAME EdgeFlowCandidateResolutionTest COMMAND edgeflow_candidate_resolution_test)

# W5-A01…A06 — resource governor (ADR-0009). Hand-checkable accounting-unit
# fixtures; resource sources are compiled directly so no internal symbol is
# exported from the shared library.
set(EDGEFLOW_RESOURCE_TEST_SOURCES
    core/src/resource/accounting.cpp
    core/src/resource/budget.cpp
    core/src/resource/eviction.cpp
    core/src/resource/governor.cpp
)

add_executable(edgeflow_resource_accounting_test
    tests/unit/test_resource_accounting.cpp
    core/src/resource/accounting.cpp
)
target_include_directories(edgeflow_resource_accounting_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_resource_accounting_test PRIVATE cxx_std_17)
add_test(NAME EdgeFlowResourceAccountingTest COMMAND edgeflow_resource_accounting_test)

add_executable(edgeflow_resource_budget_test
    tests/unit/test_resource_budget.cpp
    core/src/resource/budget.cpp
)
target_include_directories(edgeflow_resource_budget_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_resource_budget_test PRIVATE cxx_std_17)
add_test(NAME EdgeFlowResourceBudgetTest COMMAND edgeflow_resource_budget_test)

add_executable(edgeflow_resource_governor_test
    tests/unit/test_resource_governor.cpp
    ${EDGEFLOW_RESOURCE_TEST_SOURCES}
)
target_include_directories(edgeflow_resource_governor_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_resource_governor_test PRIVATE cxx_std_17)
target_link_libraries(edgeflow_resource_governor_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowResourceGovernorTest COMMAND edgeflow_resource_governor_test)

add_executable(edgeflow_resource_concurrency_test
    tests/unit/test_resource_concurrency.cpp
    ${EDGEFLOW_RESOURCE_TEST_SOURCES}
)
target_include_directories(edgeflow_resource_concurrency_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
)
target_compile_features(edgeflow_resource_concurrency_test PRIVATE cxx_std_17)
target_link_libraries(edgeflow_resource_concurrency_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowResourceConcurrencyTest COMMAND edgeflow_resource_concurrency_test)

# W7-A01 — mobile boundary contract (ADR-0011). Host test: drives the public C
# ABI the way a facade will, using the fixture mock executor (no mobile SDK, no
# ExecuTorch). Proves handle close, output copy, error mapping and stale-handle
# rejection before any platform binding exists.
add_executable(edgeflow_mobile_boundary_test
    tests/unit/test_mobile_boundary.cpp
    tests/fixtures/predictor_test_support.cpp
    core/src/api/c_api.cpp
    core/src/api/c_api_buf.cpp
    core/src/api/c_api_predictor.cpp
    core/src/api/c_api_run.cpp
    core/src/buffer/output_owner.cpp
    core/src/engine/version.cpp
    ${EDGEFLOW_TEST_CORE_SOURCES}
)
target_include_directories(edgeflow_mobile_boundary_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core/src
    ${CMAKE_CURRENT_SOURCE_DIR}/core/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
)
target_compile_features(edgeflow_mobile_boundary_test PRIVATE cxx_std_17)
target_link_libraries(edgeflow_mobile_boundary_test PRIVATE Threads::Threads)
add_test(NAME EdgeFlowMobileBoundaryTest COMMAND edgeflow_mobile_boundary_test)

# ---------------------------------------------------------------------------
# W6-A03 — CTest labels (names and behaviour unchanged).
#
# `core` tests need only the built EdgeFlow core: no ExecuTorch archives, no
# model fixtures, no Python. Capability labels (`requires-et`, `requires-model`,
# `requires-python`) let gates select or exclude by prerequisite.
# ---------------------------------------------------------------------------
set(EDGEFLOW_CORE_UNIT_TESTS
    EdgeFlowCoreTest
    EdgeFlowEngineUnitTest
    EdgeFlowHandleRegistryUnitTest
    EdgeFlowBufferUnitTest
    EdgeFlowDtypeTest
    EdgeFlowTensorSpecTest
    EdgeFlowTensorValidationTest
    EdgeFlowErrorUnitTest
    EdgeFlowHandleTableTest
    EdgeFlowEngineConfigTest
    EdgeFlowPredictorUnitTest
    EdgeFlowRunUnitTest
    EdgeFlowAdapterContractTest
    EdgeFlowCompatibilityResolverTest
    EdgeFlowModelRequirementsTest
    EdgeFlowCompatibilityRulesTest
    EdgeFlowCandidateResolutionTest
    EdgeFlowResourceAccountingTest
    EdgeFlowResourceBudgetTest
    EdgeFlowResourceGovernorTest
    EdgeFlowResourceConcurrencyTest
    EdgeFlowMobileBoundaryTest
    EdgeFlowModelLifecycleTest
    EdgeFlowTrustIntegrityTest
)
set(EDGEFLOW_CORE_CONFORMANCE_TESTS
    EdgeFlowPublicHeaderTest
    EdgeFlowTensorLayoutTest
    EdgeFlowEngineLifecycleTest
    EdgeFlowBufferAbiTest
    EdgeFlowPredictorAbiTest
    EdgeFlowRunAbiTest
    EdgeFlowAbiLayoutTest
    EdgeFlowAbiFrozenTest
    EdgeFlowNegativeMatrixTest
    EdgeFlowModelAbiTest
    EdgeFlowTrustAbiTest
)
set_tests_properties(${EDGEFLOW_CORE_UNIT_TESTS} PROPERTIES LABELS "unit;core")
set_tests_properties(${EDGEFLOW_CORE_CONFORMANCE_TESTS} PROPERTIES LABELS "conformance;core")

if(NOT EDGEFLOW_STANDALONE_CORE)
    set_tests_properties(NumericalParityUnitTests FixtureVerificationUnitTests MobileAbiInventoryTest MobileConformanceContractTest
        PROPERTIES LABELS "unit;python;requires-python")
    set_tests_properties(TinyCNNNumericalParity InputBindingNegativeTests NativeLifecycleSmoke
        PROPERTIES LABELS "integration;python;requires-model;requires-et;requires-python")
    set_tests_properties(EdgeFlowExecuTorchAdapterTest EdgeFlowExecuTorchCompatibilityIntegrationTest
        PROPERTIES LABELS "integration;requires-model;requires-et")
    set_tests_properties(EdgeFlowPredictorExecutorchAbiTest EdgeFlowM0HostE2eTest EdgeFlowFaceMeshE2eTest
        PROPERTIES LABELS "conformance;requires-model;requires-et")
    set_tests_properties(EdgeFlowM0LifecycleCountersTest
        PROPERTIES LABELS "integration;requires-model;requires-et")
    set_tests_properties(EdgeFlowExecuTorchCapabilitiesTest EdgeFlowCompatibilityMatrixTest
        PROPERTIES LABELS "unit;requires-et")
endif()
