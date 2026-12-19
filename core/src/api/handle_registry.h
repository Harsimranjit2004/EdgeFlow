#pragma once

#include <edgeflow/ef_types.h>

#include "engine/engine.h"
#include "buffer/buffer.h"
#include "predictor/predictor.h"
#include "run/run.h"
#include <cstddef>
#include <memory>

namespace edgeflow::api {

// Tokens are retained until registry destruction. Incoming values are used only
// as map keys and are never dereferenced.
ef_engine_t* register_engine(std::shared_ptr<Engine> engine);
std::shared_ptr<Engine> acquire_engine(ef_engine_t* handle);
bool release_engine(ef_engine_t* handle);

// Private observability for unit tests; retained byte count is token payload
// size only and excludes allocator/container overhead.
std::size_t active_engine_count();
std::size_t retired_engine_token_count();
std::size_t retained_engine_token_bytes();

ef_buf_t* register_buffer(std::shared_ptr<Buffer> buffer);
std::shared_ptr<Buffer> acquire_buffer(ef_buf_t* handle);
bool release_buffer(ef_buf_t* handle);
std::size_t active_buffer_count();
std::size_t retired_buffer_token_count();
std::size_t retained_buffer_token_bytes();


ef_predictor_t* register_predictor(std::shared_ptr<Predictor> predictor);
std::shared_ptr<Predictor> acquire_predictor(ef_predictor_t* handle);
bool release_predictor(ef_predictor_t* handle);
std::size_t active_predictor_count();
std::size_t retired_predictor_token_count();
std::size_t retained_predictor_token_bytes();

ef_run_t* register_run(std::shared_ptr<Run> run);
std::shared_ptr<Run> acquire_run(ef_run_t* handle);
bool release_run(ef_run_t* handle);
std::size_t active_run_count();
std::size_t retired_run_token_count();
std::size_t retained_run_token_bytes();
}  // namespace edgeflow::api
