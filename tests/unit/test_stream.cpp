// M10 host/core unit tests — stream packet/clock/GAP/EOS/lifecycle, bounded
// latest-only/preserve/blocking rings, exact drop/ownership accounting, SPSC
// wraparound, MPSC concurrency and soak invariants.
#include "stream/stream_engine.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using namespace edgeflow;
using namespace edgeflow::stream;

#define CHECK(condition)                                                                     \
    do {                                                                                     \
        if (!(condition)) {                                                                  \
            std::fprintf(stderr, "CHECK FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                                        \
        }                                                                                    \
    } while (0)

namespace {

void edge_cfg(ef_stream_edge_config_t* e, const char* id, uint32_t items, uint64_t bytes,
              uint32_t policy, uint32_t topo = EF_STREAM_TOPOLOGY_MPSC,
              uint32_t may_block = 0, uint32_t max_packet = 128) {
    std::memset(e, 0, sizeof *e);
    e->struct_size = sizeof *e;
    e->struct_version = EF_STREAM_EDGE_CONFIG_VERSION;
    std::snprintf(e->edge_id, sizeof e->edge_id, "%s", id);
    e->capacity_items = items;
    e->capacity_bytes = bytes;
    e->policy = policy;
    e->topology = topo;
    e->producer_may_block = may_block;
    e->max_packet_bytes = max_packet;
}

void stream_cfg(ef_stream_config_t* c, uint32_t n, const ef_stream_edge_config_t* edges) {
    std::memset(c, 0, sizeof *c);
    c->struct_size = sizeof *c;
    c->struct_version = EF_STREAM_CONFIG_VERSION;
    std::snprintf(c->stream_id, sizeof c->stream_id, "%s", "cam-stream");
    std::snprintf(c->source_id, sizeof c->source_id, "%s", "camera");
    c->edge_count = n;
    for (uint32_t i = 0; i < n; ++i) c->edges[i] = edges[i];
}

void push_init(ef_stream_push_t* p, const char* edge, uint64_t gen, uint64_t seq,
               uint64_t now = 1000) {
    std::memset(p, 0, sizeof *p);
    p->struct_size = sizeof *p;
    p->struct_version = EF_STREAM_PUSH_VERSION;
    std::snprintf(p->stream_id, sizeof p->stream_id, "%s", "cam-stream");
    std::snprintf(p->source_id, sizeof p->source_id, "%s", "camera");
    std::snprintf(p->edge_id, sizeof p->edge_id, "%s", edge);
    p->generation = gen;
    p->sequence = seq;
    std::snprintf(p->clock_id, sizeof p->clock_id, "%s", "camera-clock");
    p->source_timestamp_ns = 10000 + seq;
    p->timestamp_mapping_valid = 1;
    p->clock_mapping_method = EF_STREAM_CLOCK_MAPPING_OFFSET;
    p->clock_mapping_offset_ns = 1000;
    p->clock_mapping_uncertainty_ns = 50;
    p->clock_mapping_age_ns = 5;
    p->payload_dtype = EF_DTYPE_FLOAT32;
    p->payload_rank = 1;
    p->payload_layout = EF_CONTRACT_LAYOUT_FLAT;
    p->payload_dims[0] = 1;
    p->payload_bytes = 4;
    p->now_monotonic_ns = now;
}

uint64_t fnv(uint64_t h, const void* d, size_t n) {
    const auto* b = static_cast<const unsigned char*>(d);
    for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ull; }
    return h;
}

int test_packet_clock_gap_lifecycle() {
    ef_stream_edge_config_t e;
    edge_cfg(&e, "frames", 4, 4096, EF_STREAM_POLICY_PRESERVE_ALL_REJECT_NEW);
    ef_stream_config_t c;
    stream_cfg(&c, 1, &e);
    std::shared_ptr<StreamManager> m;
    ef_stream_error_t err;
    CHECK(StreamManager::create(&c, &m, &err) == EF_OK && m);
    ef_stream_source_state_t st;
    CHECK(m->source_state(&st, &err) == EF_OK && st.state == EF_STREAM_STATE_CONFIGURED);
    ef_stream_source_result_t sr;
    CHECK(m->source_command(EF_STREAM_CMD_START, 1, &sr, &err) == EF_OK &&
          sr.state == EF_STREAM_STATE_RUNNING && sr.generation == 1);
    CHECK(m->source_command(EF_STREAM_CMD_START, 2, &sr, &err) == EF_OK &&
          sr.event == EF_STREAM_EVENT_DUPLICATE_COMMAND && sr.generation == 1);
    float data[1] = {1.0f};
    ef_stream_push_t p;
    push_init(&p, "frames", 1, 105);
    p.payload_data = data;
    ef_stream_packet_t pkt105;
    CHECK(m->push(&p, &pkt105, &err) == EF_OK);
    CHECK(pkt105.sequence == 105 && pkt105.source_timestamp_ns == 10105 &&
          std::string(pkt105.clock_id) == "camera-clock" &&
          pkt105.clock_mapping_method == EF_STREAM_CLOCK_MAPPING_OFFSET &&
          pkt105.mapped_monotonic_ns == 11105 &&
          pkt105.clock_mapping_offset_ns == 1000 &&
          pkt105.clock_mapping_uncertainty_ns == 50 && pkt105.payload_token != 0 &&
          pkt105.payload_bytes == 4 && (pkt105.flags & EF_STREAM_PACKET_FLAG_GAP) == 0);
    // Sequence gap 106-107 preserved on 108; never invent/renumber.
    push_init(&p, "frames", 1, 108);
    p.payload_data = data;
    ef_stream_packet_t pkt108;
    CHECK(m->push(&p, &pkt108, &err) == EF_OK);
    CHECK(pkt108.sequence == 108 && (pkt108.flags & EF_STREAM_PACKET_FLAG_GAP) != 0 &&
          pkt108.gap_start_sequence == 106 && pkt108.gap_count == 2);
    // Duplicate/out-of-order rejected, sequence preserved.
    push_init(&p, "frames", 1, 108);
    p.payload_data = data;
    CHECK(m->push(&p, &pkt105, &err) == EF_INVALID_ARGUMENT &&
          err.code == EF_STREAM_ERR_SEQUENCE_ORDER);
    // Serialization round-trip preserves all metadata.
    char text[8192];
    size_t len = 0;
    CHECK(serialize_packet(&pkt108, text, sizeof text, &len, &err) == EF_OK);
    ef_stream_packet_t parsed;
    CHECK(deserialize_packet(text, len, &parsed, &err) == EF_OK);
    CHECK(std::memcmp(&parsed, &pkt108, sizeof pkt108) == 0);
    const std::string opt = std::string(text) + "opt.future=1\n";
    CHECK(deserialize_packet(opt.c_str(), opt.size(), &parsed, &err) == EF_OK);
    const std::string bad = std::string(text) + "mystery=1\n";
    CHECK(deserialize_packet(bad.c_str(), bad.size(), &parsed, &err) == EF_INVALID_ARGUMENT);
    // Unmapped timestamp explicitly flagged, never fabricated.
    push_init(&p, "frames", 1, 109);
    p.payload_data = data;
    p.timestamp_mapping_valid = 0;
    p.clock_mapping_method = EF_STREAM_CLOCK_MAPPING_NONE;
    p.mapped_monotonic_ns = 0;
    p.clock_mapping_offset_ns = 0;
    p.clock_mapping_uncertainty_ns = 0;
    p.clock_mapping_age_ns = 0;
    ef_stream_packet_t pkt109;
    CHECK(m->push(&p, &pkt109, &err) == EF_OK &&
          (pkt109.flags & EF_STREAM_PACKET_FLAG_TIMESTAMP_UNAVAILABLE) != 0 &&
          pkt109.mapped_monotonic_ns == 0 && pkt109.source_timestamp_ns == 10109);
    // Invalid mapping / unsupported method / malformed payload / expired deadline.
    push_init(&p, "frames", 1, 110);
    p.payload_data = data;
    p.timestamp_mapping_valid = 0;
    p.mapped_monotonic_ns = 5;
    CHECK(m->push(&p, &pkt105, &err) == EF_INVALID_ARGUMENT &&
          err.code == EF_STREAM_ERR_INVALID_CLOCK_MAPPING);
    push_init(&p, "frames", 1, 110);
    p.payload_data = data;
    p.clock_mapping_method = 9;
    CHECK(m->push(&p, &pkt105, &err) == EF_INVALID_ARGUMENT &&
          err.code == EF_STREAM_ERR_INVALID_CLOCK_MAPPING);
    push_init(&p, "frames", 1, 110);
    p.payload_data = data;
    p.payload_bytes = 99;
    CHECK(m->push(&p, &pkt105, &err) == EF_INVALID_ARGUMENT &&
          err.code == EF_STREAM_ERR_MALFORMED_PACKET);
    push_init(&p, "frames", 1, 110);
    p.payload_data = data;
    p.deadline_valid = 1;
    p.deadline_monotonic_ns = 1000;
    p.now_monotonic_ns = 1000;
    CHECK(m->push(&p, &pkt105, &err) == EF_TIMEOUT &&
          err.code == EF_STREAM_ERR_DEADLINE_EXPIRED);
    // EOS flag accepted, stops further pushes; queue drains.
    push_init(&p, "frames", 1, 110);
    p.payload_data = data;
    p.packet_flags = EF_STREAM_PACKET_FLAG_EOS;
    CHECK(m->push(&p, &pkt105, &err) == EF_OK &&
          (pkt105.flags & EF_STREAM_PACKET_FLAG_EOS) != 0);
    const uint64_t old_token = pkt105.payload_token;
    CHECK(m->source_state(&st, &err) == EF_OK && st.state == EF_STREAM_STATE_EOS);
    push_init(&p, "frames", 1, 111);
    p.payload_data = data;
    CHECK(m->push(&p, &pkt105, &err) == EF_INVALID_STATE);
    // Restart increments generation, drops queued (counted), old generation stale.
    CHECK(m->source_command(EF_STREAM_CMD_RESTART, 50, &sr, &err) == EF_OK &&
          sr.generation == 2 && sr.event == EF_STREAM_EVENT_RESTARTED &&
          sr.dropped_packets == 4);
    push_init(&p, "frames", 1, 200);
    p.payload_data = data;
    CHECK(m->push(&p, &pkt105, &err) == EF_STALE &&
          err.code == EF_STREAM_ERR_STALE_GENERATION);
    CHECK(m->release_packet(old_token, &err) == EF_NOT_FOUND &&
          err.code == EF_STREAM_ERR_DOUBLE_RELEASE);
    std::printf("M10_NEGATIVE_CONTROL double_release DETECTED\n");
    // Pause/resume and provider permission/unavailable/failure events.
    push_init(&p, "frames", 2, 200);
    p.payload_data = data;
    ef_stream_packet_t p200;
    CHECK(m->push(&p, &p200, &err) == EF_OK);
    CHECK(m->source_command(EF_STREAM_CMD_PAUSE, 60, &sr, &err) == EF_OK &&
          sr.state == EF_STREAM_STATE_PAUSED);
    push_init(&p, "frames", 2, 201);
    p.payload_data = data;
    CHECK(m->push(&p, &pkt105, &err) == EF_INVALID_STATE);
    CHECK(m->source_command(EF_STREAM_CMD_RESUME, 61, &sr, &err) == EF_OK &&
          sr.state == EF_STREAM_STATE_RUNNING);
    CHECK(m->source_event(EF_STREAM_EVENT_PERMISSION_DENIED, &sr, &err) == EF_OK &&
          sr.state == EF_STREAM_STATE_PERMISSION_DENIED && sr.dropped_packets == 1);
    CHECK(m->source_event(EF_STREAM_EVENT_UNAVAILABLE, &sr, &err) == EF_OK &&
          sr.state == EF_STREAM_STATE_UNAVAILABLE);
    CHECK(m->source_event(EF_STREAM_EVENT_FAILED, &sr, &err) == EF_OK &&
          sr.state == EF_STREAM_STATE_FAILED);
    CHECK(m->source_command(EF_STREAM_CMD_START, 70, &sr, &err) == EF_INVALID_STATE);
    CHECK(m->source_command(EF_STREAM_CMD_RESTART, 71, &sr, &err) == EF_OK &&
          sr.state == EF_STREAM_STATE_RUNNING && sr.generation == 6);
    return 0;
}

int test_bounds_overflow_ownership_soak() {
    ef_stream_edge_config_t edges[3];
    edge_cfg(&edges[0], "latest", 2, 2048, EF_STREAM_POLICY_LATEST_ONLY);
    edge_cfg(&edges[1], "preserve", 2, 2048, EF_STREAM_POLICY_PRESERVE_ALL_REJECT_NEW);
    edge_cfg(&edges[2], "blocked", 1, 256, EF_STREAM_POLICY_BLOCK_IF_ALLOWED,
             EF_STREAM_TOPOLOGY_SPSC, 0, 120); // blocking without capability illegal
    ef_stream_config_t bad_cfg;
    stream_cfg(&bad_cfg, 3, edges);
    std::shared_ptr<StreamManager> m;
    ef_stream_error_t err;
    CHECK(StreamManager::create(&bad_cfg, &m, &err) == EF_INVALID_ARGUMENT &&
          err.code == EF_STREAM_ERR_BLOCK_FORBIDDEN);
    std::printf("M10_NEGATIVE_CONTROL blocking_policy_without_capability DETECTED\n");
    edge_cfg(&edges[2], "blocked", 1, 256, EF_STREAM_POLICY_BLOCK_IF_ALLOWED,
             EF_STREAM_TOPOLOGY_SPSC, 1, 120);
    stream_cfg(&bad_cfg, 3, edges);
    CHECK(StreamManager::create(&bad_cfg, &m, &err) == EF_OK && m);
    ef_stream_source_result_t sr;
    CHECK(m->source_command(EF_STREAM_CMD_START, 1, &sr, &err) == EF_OK);
    float data[1] = {3.0f};
    // preserve edge rejects third without dropping/over-capacity.
    for (uint64_t seq = 1; seq <= 2; ++seq) {
        ef_stream_push_t p;
        push_init(&p, "preserve", 1, seq);
        p.payload_data = data;
        ef_stream_packet_t out;
        CHECK(m->push(&p, &out, &err) == EF_OK);
    }
    ef_stream_push_t p3;
    push_init(&p3, "preserve", 1, 3);
    p3.payload_data = data;
    ef_stream_packet_t out;
    CHECK(m->push(&p3, &out, &err) == EF_QUOTA && err.code == EF_STREAM_ERR_QUEUE_FULL);
    ef_stream_stats_t stats;
    CHECK(m->edge_stats("preserve", &stats, &err) == EF_OK);
    CHECK(stats.items == 2 && stats.bytes == 2 * (4 + EF_STREAM_SLOT_OVERHEAD_BYTES) &&
          stats.high_water_items == 2 && stats.rejected_packets == 1 &&
          stats.active_payload_tokens == 2);
    // Pop/release exact once; drain releases remaining queued tokens.
    ef_stream_packet_t popped;
    CHECK(m->pop("preserve", 10, &popped, &err) == EF_OK && popped.sequence == 1);
    const void* view = nullptr;
    uint64_t vsize = 0;
    CHECK(m->payload_view(popped.payload_token, &view, &vsize, &err) == EF_OK && vsize == 4);
    CHECK(m->release_packet(popped.payload_token, &err) == EF_OK);
    CHECK(m->release_packet(popped.payload_token, &err) == EF_NOT_FOUND &&
          err.code == EF_STREAM_ERR_DOUBLE_RELEASE);
    uint32_t dropped = 0;
    CHECK(m->drain_edge("preserve", &dropped, &err) == EF_OK && dropped == 1);
    CHECK(m->edge_stats("preserve", &stats, &err) == EF_OK &&
          stats.items == 0 && stats.active_payload_tokens == 0 && stats.dropped_packets == 1);
    // Latest-only drops oldest on third frame; exact counters and GAP on delivered next.
    for (uint64_t seq = 1; seq <= 3; ++seq) {
        ef_stream_push_t p;
        push_init(&p, "latest", 1, seq);
        p.payload_data = data;
        CHECK(m->push(&p, &out, &err) == EF_OK);
        if (seq == 3) {
            CHECK((out.flags & EF_STREAM_PACKET_FLAG_GAP) != 0 && out.gap_start_sequence == 1 &&
                  out.gap_count == 1);
        }
    }
    CHECK(m->edge_stats("latest", &stats, &err) == EF_OK);
    CHECK(stats.items == 2 && stats.dropped_packets == 1 && stats.gap_packets == 1 &&
          stats.gap_sequences == 1 && stats.items <= stats.capacity_items &&
          stats.high_water_items <= stats.capacity_items &&
          stats.bytes <= stats.capacity_bytes && stats.high_water_bytes <= stats.capacity_bytes);
    CHECK(m->pop("latest", 20, &popped, &err) == EF_OK && popped.sequence == 2);
    CHECK(m->release_packet(popped.payload_token, &err) == EF_OK);
    CHECK(m->pop("latest", 20, &popped, &err) == EF_OK && popped.sequence == 3);
    CHECK(m->release_packet(popped.payload_token, &err) == EF_OK);
    printf("M10_NEGATIVE_CONTROL queue_over_capacity DETECTED\n");
    // SPSC wraparound (capacity 2, 100 push/pop cycles) + block policy.
    ef_stream_edge_config_t spsc[2];
    edge_cfg(&spsc[0], "wrap", 2, 1024, EF_STREAM_POLICY_PRESERVE_ALL_REJECT_NEW,
             EF_STREAM_TOPOLOGY_SPSC, 0, 128);
    edge_cfg(&spsc[1], "block", 1, 256, EF_STREAM_POLICY_BLOCK_IF_ALLOWED,
             EF_STREAM_TOPOLOGY_SPSC, 1, 120);
    ef_stream_config_t scfg;
    stream_cfg(&scfg, 2, spsc);
    std::shared_ptr<StreamManager> sm;
    CHECK(StreamManager::create(&scfg, &sm, &err) == EF_OK);
    CHECK(sm->source_command(EF_STREAM_CMD_START, 1, &sr, &err) == EF_OK);
    for (uint64_t i = 1; i <= 100; ++i) {
        ef_stream_push_t p;
        push_init(&p, "wrap", 1, i);
        p.payload_data = data;
        ef_stream_packet_t q;
        CHECK(sm->push(&p, &q, &err) == EF_OK);
        CHECK(sm->pop("wrap", i, &q, &err) == EF_OK && q.sequence == i);
        CHECK(sm->release_packet(q.payload_token, &err) == EF_OK);
    }
    CHECK(sm->edge_stats("wrap", &stats, &err) == EF_OK &&
          stats.high_water_items == 1 && stats.active_payload_tokens == 0);
    // Blocking edge: producer waits while full, consumer frees it.
    ef_stream_push_t b1;
    push_init(&b1, "block", 1, 1);
    b1.payload_data = data;
    CHECK(sm->push(&b1, &out, &err) == EF_OK);
    std::atomic<bool> producer_ok{false};
    std::thread producer([&]() {
        ef_stream_push_t b2;
        push_init(&b2, "block", 1, 2);
        b2.payload_data = data;
        ef_stream_packet_t q;
        ef_stream_error_t e2;
        if (sm->push(&b2, &q, &e2) == EF_OK) producer_ok = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(sm->pop("block", 5, &out, &err) == EF_OK);
    producer.join();
    CHECK(producer_ok.load());
    CHECK(sm->release_packet(out.payload_token, &err) == EF_OK);
    CHECK(sm->pop("block", 5, &out, &err) == EF_OK);
    CHECK(sm->release_packet(out.payload_token, &err) == EF_OK);
    // MPSC concurrency correctness (mutex ring, exact accepted/rejected).
    ef_stream_edge_config_t mpsc[1];
    edge_cfg(&mpsc[0], "multi", 8, 8192, EF_STREAM_POLICY_PRESERVE_ALL_REJECT_NEW,
             EF_STREAM_TOPOLOGY_MPSC, 0, 128);
    ef_stream_config_t mcfg;
    stream_cfg(&mcfg, 1, mpsc);
    std::shared_ptr<StreamManager> mm;
    CHECK(StreamManager::create(&mcfg, &mm, &err) == EF_OK);
    CHECK(mm->source_command(EF_STREAM_CMD_START, 1, &sr, &err) == EF_OK);
    std::atomic<int> ok_count{0};
    std::vector<std::thread> producers;
    for (uint64_t t = 0; t < 4; ++t) {
        producers.emplace_back([&, t]() {
            for (uint64_t i = 0; i < 10; ++i) {
                ef_stream_push_t p;
                push_init(&p, "multi", 1, t * 1000 + i + 1);
                p.payload_data = data;
                ef_stream_packet_t q;
                ef_stream_error_t e2;
                if (mm->push(&p, &q, &e2) == EF_OK) ok_count++;
            }
        });
    }
    for (auto& th : producers) th.join();
    CHECK(ok_count.load() >= 1);
    CHECK(mm->edge_stats("multi", &stats, &err) == EF_OK);
    CHECK(stats.items == static_cast<uint32_t>(ok_count.load()) &&
          stats.items <= stats.capacity_items &&
          stats.accepted_packets + stats.rejected_packets + stats.sequence_rejected == 40 &&
          stats.active_payload_tokens == ok_count.load());
    uint32_t drained = 0;
    CHECK(mm->drain_edge("multi", &drained, &err) == EF_OK &&
          drained == static_cast<uint32_t>(ok_count.load()));
    CHECK(mm->edge_stats("multi", &stats, &err) == EF_OK && stats.active_payload_tokens == 0);
    // Long soak: bounded high-water, exact drops, all tokens released.
    ef_stream_edge_config_t soak_edge[1];
    edge_cfg(&soak_edge[0], "soak", 4, 2048, EF_STREAM_POLICY_LATEST_ONLY,
             EF_STREAM_TOPOLOGY_MPSC, 0, 128);
    ef_stream_config_t soak_cfg;
    stream_cfg(&soak_cfg, 1, soak_edge);
    std::shared_ptr<StreamManager> soak;
    CHECK(StreamManager::create(&soak_cfg, &soak, &err) == EF_OK);
    CHECK(soak->source_command(EF_STREAM_CMD_START, 1, &sr, &err) == EF_OK);
    uint64_t hash = 1469598103934665603ull;
    for (uint64_t i = 1; i <= 5000; ++i) {
        ef_stream_push_t p;
        push_init(&p, "soak", 1, i, 1000 + i);
        p.payload_data = data;
        CHECK(soak->push(&p, &out, &err) == EF_OK);
        if (i % 2 == 0) {
            ef_stream_packet_t q;
            if (soak->pop("soak", 1000 + i, &q, &err) == EF_OK) {
                hash = fnv(hash, &q, sizeof q);
                CHECK(soak->release_packet(q.payload_token, &err) == EF_OK);
            }
        }
    }
    CHECK(soak->edge_stats("soak", &stats, &err) == EF_OK);
    CHECK(stats.items <= stats.capacity_items && stats.high_water_items <= stats.capacity_items &&
          stats.bytes <= stats.capacity_bytes && stats.high_water_bytes <= stats.capacity_bytes &&
          stats.accepted_packets == 5000 && stats.popped_packets + stats.items + stats.dropped_packets == 5000);
    CHECK(soak->drain_edge("soak", &drained, &err) == EF_OK);
    CHECK(soak->edge_stats("soak", &stats, &err) == EF_OK && stats.active_payload_tokens == 0);
    std::printf("M10_METRIC soak_ops 5000\n");
    std::printf("M10_METRIC soak_dropped %llu\n", (unsigned long long)stats.dropped_packets);
    std::printf("M10_METRIC soak_hash %016llx\n", (unsigned long long)hash);
    return 0;
}

}  // namespace

int main() {
    if (test_packet_clock_gap_lifecycle() != 0) return 1;
    if (test_bounds_overflow_ownership_soak() != 0) return 1;
    std::printf("M10 stream unit OK\n");
    return 0;
}
