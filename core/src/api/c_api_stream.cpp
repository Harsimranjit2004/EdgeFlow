#include <edgeflow/edgeflow.h>

#include "error/error.h"
#include "error/exception_boundary.h"
#include "stream/stream_engine.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct ef_stream {
    unsigned char reserved;
};
struct ef_stream_processor {
    unsigned char reserved;
};

namespace {

using edgeflow::stream::StreamManager;

class StreamStore final {
public:
    ef_stream_t* add(std::shared_ptr<StreamManager> manager) {
        if (!manager) return nullptr;
        auto token = std::make_unique<ef_stream>(ef_stream{0});
        ef_stream_t* key = token.get();
        std::lock_guard<std::mutex> lock(mutex_);
        streams_.emplace(key, std::move(manager));
        retired_.push_back(std::move(token));
        return key;
    }
    std::shared_ptr<StreamManager> get(const ef_stream_t* key) const {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = streams_.find(const_cast<ef_stream_t*>(key));
        return it == streams_.end() ? nullptr : it->second;
    }
    std::shared_ptr<StreamManager> take(ef_stream_t* key) {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = streams_.find(key);
        if (it == streams_.end()) return nullptr;
        auto m = std::move(it->second);
        streams_.erase(it);
        return m;
    }

private:
    mutable std::mutex mutex_;
    std::unordered_map<ef_stream_t*, std::shared_ptr<StreamManager>> streams_;
    std::vector<std::unique_ptr<ef_stream>> retired_;
};

StreamStore& stream_store() {
    static StreamStore store;
    return store;
}

ef_status_t finish(ef_status_t status, const ef_stream_error_t& error) {
    if (status != EF_OK) {
        edgeflow::error::set(status,
                             error.message[0] != '\0' ? error.message : "stream operation failed");
    }
    return status;
}

struct QueuedResult {
    ef_stream_result_t result{};
    uint64_t bytes = 0;
};

class Processor {
public:
    explicit Processor(const ef_stream_processor_config_t& config) : config_(config) {
        std::memset(&stats_, 0, sizeof stats_);
        stats_.struct_size = sizeof stats_;
        stats_.struct_version = EF_STREAM_PROCESSOR_STATS_VERSION;
    }
    ~Processor() {
        for (auto& r : results_) release_result(r.result);
    }
    ef_stream_processor_config_t config_;
    mutable std::mutex mutex_;
    std::deque<QueuedResult> results_;
    uint64_t output_bytes_ = 0;
    uint64_t last_sequence_ = 0;
    uint64_t last_generation_ = 0;
    bool sequence_valid_ = false;
    ef_stream_processor_stats_t stats_{};

    static void release_result(ef_stream_result_t& r) {
        for (uint32_t i = 0; i < r.output_count && i < EF_STREAM_MAX_OUTPUTS; ++i) {
            if (r.outputs[i] != nullptr) {
                ef_buf_release(r.outputs[i]);
                r.outputs[i] = nullptr;
            }
        }
        r.output_count = 0;
    }
};

class ProcessorStore final {
public:
    ef_stream_processor_t* add(std::shared_ptr<Processor> p) {
        if (!p) return nullptr;
        auto token = std::make_unique<ef_stream_processor>(ef_stream_processor{0});
        ef_stream_processor_t* key = token.get();
        std::lock_guard<std::mutex> lock(mutex_);
        processors_.emplace(key, std::move(p));
        retired_.push_back(std::move(token));
        return key;
    }
    std::shared_ptr<Processor> get(const ef_stream_processor_t* key) const {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = processors_.find(const_cast<ef_stream_processor_t*>(key));
        return it == processors_.end() ? nullptr : it->second;
    }
    std::shared_ptr<Processor> take(ef_stream_processor_t* key) {
        if (key == nullptr) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = processors_.find(key);
        if (it == processors_.end()) return nullptr;
        auto p = std::move(it->second);
        processors_.erase(it);
        return p;
    }

private:
    mutable std::mutex mutex_;
    std::unordered_map<ef_stream_processor_t*, std::shared_ptr<Processor>> processors_;
    std::vector<std::unique_ptr<ef_stream_processor>> retired_;
};

ProcessorStore& processor_store() {
    static ProcessorStore store;
    return store;
}

}  // namespace

extern "C" EF_API ef_status_t ef_stream_create(const ef_stream_config_t* config,
                                               ef_stream_t** out_stream,
                                               ef_stream_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_stream_error_t error;
        edgeflow::stream::clear_error(&error);
        if (out_stream == nullptr) {
            edgeflow::stream::fail(&error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT,
                                   "stream", "stream output is null");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_ARGUMENT, error);
        }
        *out_stream = nullptr;
        std::shared_ptr<StreamManager> manager;
        const ef_status_t status = StreamManager::create(config, &manager, &error);
        if (status != EF_OK) {
            if (out_error) *out_error = error;
            return finish(status, error);
        }
        ef_stream_t* handle = stream_store().add(manager);
        if (handle == nullptr) {
            edgeflow::stream::fail(&error, EF_OUT_OF_MEMORY, EF_STREAM_ERR_INVALID_STRUCT,
                                   "stream", "stream handle allocation failed");
            if (out_error) *out_error = error;
            return finish(EF_OUT_OF_MEMORY, error);
        }
        *out_stream = handle;
        if (out_error) *out_error = error;
        return EF_OK;
    });
}

extern "C" EF_API void ef_stream_destroy(ef_stream_t* stream) {
    (void)edgeflow::error::boundary([&]() -> ef_status_t {
        if (stream != nullptr) (void)stream_store().take(stream);
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_stream_source_command(
    ef_stream_t* stream, uint32_t command, uint64_t now_monotonic_ns,
    ef_stream_source_result_t* out_result, ef_stream_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_stream_error_t error;
        edgeflow::stream::clear_error(&error);
        auto m = stream_store().get(stream);
        if (!m) {
            edgeflow::stream::fail(&error, EF_INVALID_HANDLE, EF_STREAM_ERR_INVALID_STATE,
                                   "stream", "invalid stream handle");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_HANDLE, error);
        }
        const ef_status_t status =
            m->source_command(command, now_monotonic_ns, out_result, &error);
        if (out_error) *out_error = error;
        return finish(status, error);
    });
}

extern "C" EF_API ef_status_t ef_stream_source_event(ef_stream_t* stream, uint32_t event,
                                                     ef_stream_source_result_t* out_result,
                                                     ef_stream_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_stream_error_t error;
        edgeflow::stream::clear_error(&error);
        auto m = stream_store().get(stream);
        if (!m) {
            edgeflow::stream::fail(&error, EF_INVALID_HANDLE, EF_STREAM_ERR_INVALID_STATE,
                                   "stream", "invalid stream handle");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_HANDLE, error);
        }
        const ef_status_t status = m->source_event(event, out_result, &error);
        if (out_error) *out_error = error;
        return finish(status, error);
    });
}

extern "C" EF_API ef_status_t ef_stream_source_state(ef_stream_t* stream,
                                                     ef_stream_source_state_t* out_state,
                                                     ef_stream_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_stream_error_t error;
        edgeflow::stream::clear_error(&error);
        auto m = stream_store().get(stream);
        if (!m) {
            edgeflow::stream::fail(&error, EF_INVALID_HANDLE, EF_STREAM_ERR_INVALID_STATE,
                                   "stream", "invalid stream handle");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_HANDLE, error);
        }
        const ef_status_t status = m->source_state(out_state, &error);
        if (out_error) *out_error = error;
        return finish(status, error);
    });
}

extern "C" EF_API ef_status_t ef_stream_push(ef_stream_t* stream, const ef_stream_push_t* push,
                                             ef_stream_packet_t* out_packet,
                                             ef_stream_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_stream_error_t error;
        edgeflow::stream::clear_error(&error);
        auto m = stream_store().get(stream);
        if (!m) {
            edgeflow::stream::fail(&error, EF_INVALID_HANDLE, EF_STREAM_ERR_INVALID_STATE,
                                   "stream", "invalid stream handle");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_HANDLE, error);
        }
        const ef_status_t status = m->push(push, out_packet, &error);
        if (out_error) *out_error = error;
        return finish(status, error);
    });
}

extern "C" EF_API ef_status_t ef_stream_pop(ef_stream_t* stream, const char* edge_id,
                                            uint64_t now_ns, ef_stream_packet_t* out_packet,
                                            ef_stream_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_stream_error_t error;
        edgeflow::stream::clear_error(&error);
        auto m = stream_store().get(stream);
        if (!m) {
            edgeflow::stream::fail(&error, EF_INVALID_HANDLE, EF_STREAM_ERR_INVALID_STATE,
                                   "stream", "invalid stream handle");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_HANDLE, error);
        }
        if (edge_id == nullptr) {
            edgeflow::stream::fail(&error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_UNKNOWN_EDGE,
                                   "edge_id", "edge id is null");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_ARGUMENT, error);
        }
        const ef_status_t status = m->pop(edge_id, now_ns, out_packet, &error);
        if (out_error) *out_error = error;
        return finish(status, error);
    });
}

extern "C" EF_API ef_status_t ef_stream_payload_view(ef_stream_t* stream, uint64_t payload_token,
                                                     const void** out_data, uint64_t* out_size,
                                                     ef_stream_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_stream_error_t error;
        edgeflow::stream::clear_error(&error);
        auto m = stream_store().get(stream);
        if (!m) {
            edgeflow::stream::fail(&error, EF_INVALID_HANDLE, EF_STREAM_ERR_INVALID_STATE,
                                   "stream", "invalid stream handle");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_HANDLE, error);
        }
        const ef_status_t status = m->payload_view(payload_token, out_data, out_size, &error);
        if (out_error) *out_error = error;
        return finish(status, error);
    });
}

extern "C" EF_API ef_status_t ef_stream_packet_release(ef_stream_t* stream, uint64_t payload_token,
                                                       ef_stream_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_stream_error_t error;
        edgeflow::stream::clear_error(&error);
        auto m = stream_store().get(stream);
        if (!m) {
            edgeflow::stream::fail(&error, EF_INVALID_HANDLE, EF_STREAM_ERR_INVALID_STATE,
                                   "stream", "invalid stream handle");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_HANDLE, error);
        }
        const ef_status_t status = m->release_packet(payload_token, &error);
        if (out_error) *out_error = error;
        return finish(status, error);
    });
}

extern "C" EF_API ef_status_t ef_stream_packet_serialize(const ef_stream_packet_t* packet,
                                                         char* out_text, size_t capacity,
                                                         size_t* out_length,
                                                         ef_stream_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_stream_error_t error;
        edgeflow::stream::clear_error(&error);
        const ef_status_t status =
            edgeflow::stream::serialize_packet(packet, out_text, capacity, out_length, &error);
        if (out_error) *out_error = error;
        return finish(status, error);
    });
}

extern "C" EF_API ef_status_t ef_stream_packet_deserialize(const char* text, size_t length,
                                                           ef_stream_packet_t* out_packet,
                                                           ef_stream_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_stream_error_t error;
        edgeflow::stream::clear_error(&error);
        const ef_status_t status =
            edgeflow::stream::deserialize_packet(text, length, out_packet, &error);
        if (out_error) *out_error = error;
        return finish(status, error);
    });
}

extern "C" EF_API ef_status_t ef_stream_edge_stats(ef_stream_t* stream, const char* edge_id,
                                                   ef_stream_stats_t* out_stats,
                                                   ef_stream_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_stream_error_t error;
        edgeflow::stream::clear_error(&error);
        auto m = stream_store().get(stream);
        if (!m) {
            edgeflow::stream::fail(&error, EF_INVALID_HANDLE, EF_STREAM_ERR_INVALID_STATE,
                                   "stream", "invalid stream handle");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_HANDLE, error);
        }
        if (edge_id == nullptr) {
            edgeflow::stream::fail(&error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_UNKNOWN_EDGE,
                                   "edge_id", "edge id is null");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_ARGUMENT, error);
        }
        const ef_status_t status = m->edge_stats(edge_id, out_stats, &error);
        if (out_error) *out_error = error;
        return finish(status, error);
    });
}

extern "C" EF_API ef_status_t ef_stream_edge_drain(ef_stream_t* stream, const char* edge_id,
                                                   uint32_t* out_dropped,
                                                   ef_stream_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_stream_error_t error;
        edgeflow::stream::clear_error(&error);
        auto m = stream_store().get(stream);
        if (!m) {
            edgeflow::stream::fail(&error, EF_INVALID_HANDLE, EF_STREAM_ERR_INVALID_STATE,
                                   "stream", "invalid stream handle");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_HANDLE, error);
        }
        if (edge_id == nullptr) {
            edgeflow::stream::fail(&error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_UNKNOWN_EDGE,
                                   "edge_id", "edge id is null");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_ARGUMENT, error);
        }
        const ef_status_t status = m->drain_edge(edge_id, out_dropped, &error);
        if (out_error) *out_error = error;
        return finish(status, error);
    });
}

extern "C" EF_API ef_status_t ef_stream_processor_create(
    const ef_stream_processor_config_t* config, ef_stream_processor_t** out_processor,
    ef_stream_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_stream_error_t error;
        edgeflow::stream::clear_error(&error);
        if (out_processor == nullptr) {
            edgeflow::stream::fail(&error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT,
                                   "processor", "processor output is null");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_ARGUMENT, error);
        }
        *out_processor = nullptr;
        if (config == nullptr || config->struct_size != sizeof(*config) ||
            config->struct_version != EF_STREAM_PROCESSOR_CONFIG_VERSION || config->flags != 0 ||
            !stream_store().get(config->stream) || config->plan == nullptr ||
            config->scheduler == nullptr ||
            !edgeflow::stream::valid_token(config->edge_id, EF_STREAM_EDGE_ID_MAX) ||
            config->input_node_id == 0 ||
            !edgeflow::stream::valid_token(config->input_port_id, EF_CONTRACT_PORT_NAME_MAX) ||
            config->max_inflight < 1 || config->max_inflight > 4 ||
            config->max_outputs < 1 || config->max_outputs > EF_STREAM_MAX_OUTPUTS ||
            config->max_output_bytes == 0 || config->max_output_bytes > (1ull << 30) ||
            (config->output_policy != EF_STREAM_POLICY_PRESERVE_ALL_REJECT_NEW &&
             config->output_policy != EF_STREAM_POLICY_LATEST_ONLY)) {
            edgeflow::stream::fail(&error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_FIELD,
                                   "config", "stream processor config is invalid");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_ARGUMENT, error);
        }
        auto p = std::make_shared<Processor>(*config);
        ef_stream_processor_t* handle = processor_store().add(p);
        if (handle == nullptr) {
            edgeflow::stream::fail(&error, EF_OUT_OF_MEMORY, EF_STREAM_ERR_INVALID_STRUCT,
                                   "processor", "processor handle allocation failed");
            if (out_error) *out_error = error;
            return finish(EF_OUT_OF_MEMORY, error);
        }
        *out_processor = handle;
        if (out_error) *out_error = error;
        return EF_OK;
    });
}

extern "C" EF_API void ef_stream_processor_destroy(ef_stream_processor_t* processor) {
    (void)edgeflow::error::boundary([&]() -> ef_status_t {
        if (processor != nullptr) (void)processor_store().take(processor);
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_stream_process_poll(ef_stream_processor_t* processor,
                                                     uint64_t now_ns,
                                                     ef_stream_process_outcome_t* out_outcome,
                                                     ef_stream_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_stream_error_t error;
        edgeflow::stream::clear_error(&error);
        auto p = processor_store().get(processor);
        if (!p) {
            edgeflow::stream::fail(&error, EF_INVALID_HANDLE, EF_STREAM_ERR_INVALID_STATE,
                                   "processor", "invalid stream processor handle");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_HANDLE, error);
        }
        if (out_outcome == nullptr) {
            edgeflow::stream::fail(&error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT,
                                   "outcome", "outcome output is null");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_ARGUMENT, error);
        }
        std::memset(out_outcome, 0, sizeof *out_outcome);
        out_outcome->struct_size = sizeof *out_outcome;
        out_outcome->struct_version = EF_STREAM_PROCESS_OUTCOME_VERSION;
        ef_stream_packet_t packet;
        const ef_status_t pop_status =
            ef_stream_pop(p->config_.stream, p->config_.edge_id, now_ns, &packet, &error);
        if (pop_status == EF_NOT_FOUND) {
            if (out_error) *out_error = error;
            return EF_OK; /* no packet available */
        }
        if (pop_status != EF_OK) {
            if (out_error) *out_error = error;
            return finish(pop_status, error);
        }
        /* Stale result/frames: lower generation or non-increasing sequence within generation. */
        bool stale = false;
        {
            std::lock_guard<std::mutex> lock(p->mutex_);
            if (p->sequence_valid_ &&
                (packet.generation < p->last_generation_ ||
                 (packet.generation == p->last_generation_ &&
                  packet.sequence <= p->last_sequence_))) {
                stale = true;
                p->stats_.stale_results_dropped++;
            }
        }
        if (stale) {
            (void)ef_stream_packet_release(p->config_.stream, packet.payload_token, &error);
            out_outcome->stale_dropped = 1;
            if (out_error) *out_error = error;
            return EF_OK;
        }
        const void* payload_data = nullptr;
        uint64_t payload_size = 0;
        ef_status_t status = ef_stream_payload_view(p->config_.stream, packet.payload_token,
                                                    &payload_data, &payload_size, &error);
        if (status != EF_OK || payload_size != packet.payload_bytes) {
            (void)ef_stream_packet_release(p->config_.stream, packet.payload_token, &error);
            edgeflow::stream::fail(&error, status == EF_OK ? EF_INVALID_ARGUMENT : status,
                                   EF_STREAM_ERR_PROCESSOR_FAILED, "payload",
                                   "stream processor could not view packet payload");
            if (out_error) *out_error = error;
            return finish(status == EF_OK ? EF_INVALID_ARGUMENT : status, error);
        }
        ef_tensor_desc_t input_desc;
        std::memset(&input_desc, 0, sizeof input_desc);
        input_desc.struct_size = sizeof input_desc;
        input_desc.struct_version = EF_TENSOR_DESC_VERSION;
        input_desc.dtype = static_cast<ef_dtype_t>(packet.payload_dtype);
        input_desc.rank = packet.payload_rank;
        for (uint32_t i = 0; i < packet.payload_rank && i < EF_MAX_TENSOR_RANK; ++i) {
            input_desc.shape[i] = static_cast<int64_t>(packet.payload_dims[i]);
        }
        input_desc.data = const_cast<void*>(payload_data);
        input_desc.data_size = payload_size;
        ef_pipeline_input_binding_t binding;
        std::memset(&binding, 0, sizeof binding);
        binding.struct_size = sizeof binding;
        binding.struct_version = EF_PIPELINE_INPUT_BINDING_VERSION;
        binding.node_id = p->config_.input_node_id;
        std::snprintf(binding.port_id, sizeof binding.port_id, "%s", p->config_.input_port_id);
        binding.input = &input_desc;
        ef_pipeline_run_options_t run_options;
        std::memset(&run_options, 0, sizeof run_options);
        run_options.struct_size = sizeof run_options;
        run_options.struct_version = EF_PIPELINE_RUN_OPTIONS_VERSION;
        run_options.scheduler = p->config_.scheduler;
        run_options.inputs = &binding;
        run_options.input_count = 1;
        run_options.max_inflight_nodes = p->config_.max_inflight;
        run_options.max_live_intermediate_bytes = 1048576;
        run_options.max_live_values = 32;
        ef_pipeline_node_status_t node_statuses[64];
        ef_buf_t* outputs[EF_STREAM_MAX_OUTPUTS] = {nullptr, nullptr, nullptr, nullptr};
        ef_pipeline_result_t result;
        std::memset(&result, 0, sizeof result);
        result.struct_size = sizeof result;
        result.struct_version = EF_PIPELINE_RESULT_VERSION;
        result.node_statuses = node_statuses;
        result.node_status_capacity = 64;
        result.output_bufs = outputs;
        result.output_capacity = p->config_.max_outputs;
        ef_status_t run_status = EF_OK;
        {
            std::lock_guard<std::mutex> lock(p->mutex_);
            p->stats_.inflight = 1;
        }
        run_status = ef_pipeline_run(p->config_.plan, &run_options, &result);
        (void)ef_stream_packet_release(p->config_.stream, packet.payload_token, &error);
        {
            std::lock_guard<std::mutex> lock(p->mutex_);
            p->stats_.inflight = 0;
            p->sequence_valid_ = true;
            p->last_generation_ = packet.generation;
            p->last_sequence_ = packet.sequence;
            p->stats_.processed_packets++;
            if (run_status != EF_OK) {
                p->stats_.run_failures++;
            }
        }
        out_outcome->processed = 1;
        out_outcome->sequence = packet.sequence;
        out_outcome->generation = packet.generation;
        out_outcome->run_status = run_status;
        if (run_status != EF_OK) {
            for (uint32_t i = 0; i < result.output_count && i < EF_STREAM_MAX_OUTPUTS; ++i) {
                if (result.output_bufs[i] != nullptr) ef_buf_release(result.output_bufs[i]);
            }
            if (out_error) *out_error = error;
            return EF_OK;
        }
        uint64_t total_bytes = 0;
        const uint32_t out_count = result.output_count;
        for (uint32_t i = 0; i < out_count && i < EF_STREAM_MAX_OUTPUTS; ++i) {
            const void* v = nullptr;
            size_t sz = 0;
            if (result.output_bufs[i] != nullptr &&
                ef_buf_data(result.output_bufs[i], &v, &sz) == EF_OK) {
                total_bytes += sz;
            }
        }
        bool reject_outputs = false;
        {
            std::lock_guard<std::mutex> lock(p->mutex_);
            if (out_count > p->config_.max_outputs || total_bytes > p->config_.max_output_bytes) {
                p->stats_.outputs_rejected++;
                reject_outputs = true;
            } else if (p->results_.size() >= p->config_.max_outputs ||
                       p->output_bytes_ + total_bytes > p->config_.max_output_bytes) {
                if (p->config_.output_policy == EF_STREAM_POLICY_LATEST_ONLY) {
                    while (!p->results_.empty() &&
                           (p->results_.size() >= p->config_.max_outputs ||
                            p->output_bytes_ + total_bytes > p->config_.max_output_bytes)) {
                        QueuedResult& victim = p->results_.front();
                        p->output_bytes_ -= victim.bytes;
                        Processor::release_result(victim.result);
                        p->results_.pop_front();
                        p->stats_.outputs_dropped++;
                    }
                    p->stats_.output_items = static_cast<uint32_t>(p->results_.size());
                    p->stats_.output_bytes = p->output_bytes_;
                } else {
                    p->stats_.outputs_rejected++;
                    reject_outputs = true;
                }
            }
            if (!reject_outputs) {
                QueuedResult qr;
                qr.result.struct_size = sizeof qr.result;
                qr.result.struct_version = EF_STREAM_RESULT_VERSION;
                qr.result.generation = packet.generation;
                qr.result.sequence = packet.sequence;
                qr.result.source_timestamp_ns = packet.source_timestamp_ns;
                qr.result.output_count = out_count;
                qr.result.output_bytes = total_bytes;
                for (uint32_t i = 0; i < out_count && i < EF_STREAM_MAX_OUTPUTS; ++i) {
                    qr.result.outputs[i] = result.output_bufs[i];
                }
                qr.bytes = total_bytes;
                p->results_.push_back(qr);
                p->output_bytes_ += total_bytes;
                p->stats_.output_items = static_cast<uint32_t>(p->results_.size());
                p->stats_.output_bytes = p->output_bytes_;
                p->stats_.high_water_output_items =
                    std::max(p->stats_.high_water_output_items, p->stats_.output_items);
                p->stats_.high_water_output_bytes =
                    std::max(p->stats_.high_water_output_bytes, p->output_bytes_);
                out_outcome->outputs_queued = out_count;
            }
        }
        if (reject_outputs) {
            for (uint32_t i = 0; i < out_count && i < EF_STREAM_MAX_OUTPUTS; ++i) {
                if (result.output_bufs[i] != nullptr) ef_buf_release(result.output_bufs[i]);
            }
        }
        if (out_error) *out_error = error;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_stream_result_pop(ef_stream_processor_t* processor,
                                                   ef_stream_result_t* out_result,
                                                   ef_stream_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_stream_error_t error;
        edgeflow::stream::clear_error(&error);
        auto p = processor_store().get(processor);
        if (!p) {
            edgeflow::stream::fail(&error, EF_INVALID_HANDLE, EF_STREAM_ERR_INVALID_STATE,
                                   "processor", "invalid stream processor handle");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_HANDLE, error);
        }
        if (out_result == nullptr) {
            edgeflow::stream::fail(&error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT,
                                   "result", "result output is null");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_ARGUMENT, error);
        }
        std::memset(out_result, 0, sizeof *out_result);
        out_result->struct_size = sizeof *out_result;
        out_result->struct_version = EF_STREAM_RESULT_VERSION;
        std::lock_guard<std::mutex> lock(p->mutex_);
        if (p->results_.empty()) {
            edgeflow::stream::fail(&error, EF_NOT_FOUND, EF_STREAM_ERR_INVALID_STATE,
                                   "result", "no continuous result available");
            if (out_error) *out_error = error;
            return finish(EF_NOT_FOUND, error);
        }
        QueuedResult qr = p->results_.front();
        p->results_.pop_front();
        p->output_bytes_ -= qr.bytes;
        p->stats_.output_items = static_cast<uint32_t>(p->results_.size());
        p->stats_.output_bytes = p->output_bytes_;
        p->stats_.results_popped++;
        *out_result = qr.result;
        if (out_error) *out_error = error;
        return EF_OK;
    });
}

extern "C" EF_API ef_status_t ef_stream_processor_stats_get(
    ef_stream_processor_t* processor, ef_stream_processor_stats_t* out_stats,
    ef_stream_error_t* out_error) {
    return edgeflow::error::boundary([&]() -> ef_status_t {
        ef_stream_error_t error;
        edgeflow::stream::clear_error(&error);
        auto p = processor_store().get(processor);
        if (!p) {
            edgeflow::stream::fail(&error, EF_INVALID_HANDLE, EF_STREAM_ERR_INVALID_STATE,
                                   "processor", "invalid stream processor handle");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_HANDLE, error);
        }
        if (out_stats == nullptr) {
            edgeflow::stream::fail(&error, EF_INVALID_ARGUMENT, EF_STREAM_ERR_INVALID_STRUCT,
                                   "stats", "stats output is null");
            if (out_error) *out_error = error;
            return finish(EF_INVALID_ARGUMENT, error);
        }
        std::lock_guard<std::mutex> lock(p->mutex_);
        *out_stats = p->stats_;
        if (out_error) *out_error = error;
        return EF_OK;
    });
}
