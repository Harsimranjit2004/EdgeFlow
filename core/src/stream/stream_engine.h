#pragma once

#include <edgeflow/ef_stream.h>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace edgeflow::stream {

void clear_error(ef_stream_error_t* error);
ef_status_t fail(ef_stream_error_t* error, ef_status_t status, uint32_t code,
                 const char* field, const char* message);
bool valid_token(const char* text, size_t max_len);
bool valid_digest(const char* text);

class StreamManager {
public:
    static ef_status_t create(const ef_stream_config_t* config,
                              std::shared_ptr<StreamManager>* out,
                              ef_stream_error_t* error);

    ef_status_t source_command(uint32_t command, uint64_t now_ns,
                               ef_stream_source_result_t* out, ef_stream_error_t* error);
    ef_status_t source_event(uint32_t event, ef_stream_source_result_t* out,
                             ef_stream_error_t* error);
    ef_status_t source_state(ef_stream_source_state_t* out, ef_stream_error_t* error) const;
    ef_status_t push(const ef_stream_push_t* push, ef_stream_packet_t* out_packet,
                     ef_stream_error_t* error);
    ef_status_t pop(const std::string& edge_id, uint64_t now_ns,
                    ef_stream_packet_t* out_packet, ef_stream_error_t* error);
    ef_status_t payload_view(uint64_t token, const void** out_data, uint64_t* out_size,
                             ef_stream_error_t* error) const;
    ef_status_t release_packet(uint64_t token, ef_stream_error_t* error);
    ef_status_t edge_stats(const std::string& edge_id, ef_stream_stats_t* out,
                           ef_stream_error_t* error) const;
    ef_status_t drain_edge(const std::string& edge_id, uint32_t* out_dropped,
                           ef_stream_error_t* error);

private:
    struct Slot {
        ef_stream_packet_t packet{};
        uint64_t token = 0;
        uint64_t bytes = 0;
    };

    struct Edge {
        ef_stream_edge_config_t config{};
        mutable std::mutex mutex;
        std::condition_variable cv;
        std::vector<Slot> ring;
        uint32_t head = 0;
        uint32_t tail = 0;
        uint32_t count = 0;
        uint64_t bytes = 0;
        uint32_t high_water_items = 0;
        uint64_t high_water_bytes = 0;
        uint64_t accepted_packets = 0;
        uint64_t dropped_packets = 0;
        uint64_t dropped_bytes = 0;
        uint64_t rejected_packets = 0;
        uint64_t stale_generation_rejected = 0;
        uint64_t sequence_rejected = 0;
        uint64_t deadline_rejected = 0;
        uint64_t gap_packets = 0;
        uint64_t gap_sequences = 0;
        uint64_t popped_packets = 0;
        uint64_t released_payloads = 0;
        uint64_t double_release_attempts = 0;
        uint64_t last_sequence = 0;
        bool sequence_valid = false;
        bool pending_gap_valid = false;
        uint64_t pending_gap_start = 0;
        uint64_t pending_gap_count = 0;
        uint32_t generation = 0; /* src generation for active slots */
        bool eos_seen = false;
    };

    struct Payload {
        std::shared_ptr<std::vector<uint8_t>> bytes;
        uint32_t edge_index = 0;
    };

    explicit StreamManager(const ef_stream_config_t& config);

    ef_stream_error_t* error_out(ef_stream_error_t* error) { return error; }
    Edge* find_edge_locked(const std::string& id) const;
    uint64_t insert_payload_locked(uint32_t edge_index, std::shared_ptr<std::vector<uint8_t>> data);
    void release_token_locked(uint64_t token, bool count_double, uint32_t* edge_index_out);
    void drop_all_edges_locked(uint32_t* dropped_total);

    ef_stream_config_t config_{};
    mutable std::mutex source_mutex_;
    uint32_t state_ = EF_STREAM_STATE_CONFIGURED;
    uint32_t last_event_ = EF_STREAM_EVENT_NONE;
    uint64_t generation_ = 0;

    mutable std::mutex payload_mutex_;
    std::map<uint64_t, Payload> payloads_;
    std::deque<uint64_t> recently_released_;
    std::set<uint64_t> released_lookup_;
    uint64_t next_token_ = 1;

    std::vector<std::unique_ptr<Edge>> edges_;
    std::map<std::string, uint32_t> edge_index_;
};

ef_status_t serialize_packet(const ef_stream_packet_t* packet, char* out_text,
                             size_t capacity, size_t* out_length, ef_stream_error_t* error);
ef_status_t deserialize_packet(const char* text, size_t length, ef_stream_packet_t* out_packet,
                               ef_stream_error_t* error);

}  // namespace edgeflow::stream
