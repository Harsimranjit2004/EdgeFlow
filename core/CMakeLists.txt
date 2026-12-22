set(EDGEFLOW_CORE_LIBRARY_TYPE SHARED CACHE STRING "EdgeFlow core library type (SHARED for host tests, STATIC for embedding in mobile packages)")
set_property(CACHE EDGEFLOW_CORE_LIBRARY_TYPE PROPERTY STRINGS SHARED STATIC)

add_library(edgeflow ${EDGEFLOW_CORE_LIBRARY_TYPE}
    src/api/c_api.cpp
    src/api/c_api_buf.cpp
    src/api/c_api_model.cpp
    src/api/c_api_trust.cpp
    src/api/c_api_runtime.cpp
    src/api/c_api_session.cpp
    src/api/c_api_scheduler.cpp
    src/api/c_api_pipeline.cpp
    src/api/c_api_telemetry.cpp
    src/contract/contract_engine.cpp
    src/contract/predictor_registry.cpp
    src/api/c_api_contract.cpp
    src/api/c_api_contract_predictor.cpp
    src/reliability/reliability.cpp
    src/api/c_api_reliability.cpp
    src/stream/stream_engine.cpp
    src/api/c_api_stream.cpp
    src/api/c_api_predictor.cpp
    src/api/c_api_run.cpp
    src/adapter/runtime_provider.cpp
    src/adapter/runtime_adapter_bridge.cpp
    src/buffer/buffer.cpp
    src/buffer/output_owner.cpp
    src/compat/compatibility.cpp
    src/compat/requirements.cpp
    src/compat/rules.cpp
    src/compat/resolver.cpp
    src/resource/accounting.cpp
    src/resource/budget.cpp
    src/resource/eviction.cpp
    src/resource/governor.cpp
    src/api/handle_registry.cpp
    src/engine/engine.cpp
    src/engine/engine_config.cpp
    src/engine/handle_table.cpp
    src/engine/version.cpp
    src/error/error.cpp
    src/execution/execution_dispatcher.cpp
    src/model/model_manifest.cpp
    src/model/model_registry.cpp
    src/model/sha256.cpp
    src/predictor/predictor.cpp
    src/run/run.cpp
    src/runtime/runtime_capabilities.cpp
    src/scheduler/scheduler_policy.cpp
    src/scheduler/scheduler.cpp
    src/scheduler/scheduler_tokens.cpp
    src/pipeline/pipeline_compiler.cpp
    src/pipeline/pipeline_router.cpp
    src/pipeline/pipeline_executor.cpp
    src/telemetry/telemetry_hub.cpp
    src/session/session_manager.cpp
    src/session/session_tokens.cpp
    src/tensor/dtype.cpp
    src/tensor/tensor_validation.cpp
    src/trust/ed25519.cpp
    src/trust/integrity.cpp
    src/trust/archive.cpp
    src/trust/trust_verify.cpp
    src/trust/trust_store.cpp
    src/trust/third_party/tweetnacl.c
)

add_library(edgeflow::edgeflow ALIAS edgeflow)

target_compile_features(edgeflow
    PRIVATE cxx_std_17
)

target_include_directories(edgeflow
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(EDGEFLOW_CORE_LIBRARY_TYPE STREQUAL "SHARED")
    target_compile_definitions(edgeflow
        PRIVATE EF_BUILD_SHARED
        INTERFACE EF_USE_SHARED
    )
endif()

set_target_properties(edgeflow PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    C_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
    OUTPUT_NAME edgeflow
)
