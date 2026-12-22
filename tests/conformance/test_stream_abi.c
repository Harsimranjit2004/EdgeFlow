/* M10 conformance — public C11 ABI only (core/include/edgeflow/*.h).
 *
 * Packet/clock/GAP/EOS/lifecycle + serialization round-trip, bounded latest /
 * preserve / blocking-policy edges with exact drop counters and payload token
 * release-once ownership, plus continuous processing through a real M6
 * pure-op plan and M5 scheduler with bounded output queue/freshness handling.
 */
#include <edgeflow/edgeflow.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                          \
    do {                                                                          \
        if (!(condition)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s (last error: \"%s\")\n", __FILE__,    \
                    __LINE__, #condition, ef_last_error_message());               \
            return 1;                                                             \
        }                                                                         \
    } while (0)

#define PASS_CASE(name) printf("M10_CASE %s PASS\n", name)

static void serr_init(ef_stream_error_t* e) {
    memset(e, 0, sizeof *e);
    e->struct_size = sizeof *e;
    e->struct_version = EF_STREAM_ERROR_VERSION;
}

static void edge_init(ef_stream_edge_config_t* e, const char* id, uint32_t items,
                      uint64_t bytes, uint32_t policy, uint32_t may_block, uint32_t max_packet) {
    memset(e, 0, sizeof *e);
    e->struct_size = sizeof *e;
    e->struct_version = EF_STREAM_EDGE_CONFIG_VERSION;
    snprintf(e->edge_id, sizeof e->edge_id, "%s", id);
    e->capacity_items = items;
    e->capacity_bytes = bytes;
    e->policy = policy;
    e->topology = EF_STREAM_TOPOLOGY_MPSC;
    e->producer_may_block = may_block;
    e->max_packet_bytes = max_packet;
}

static void stream_cfg_init(ef_stream_config_t* c, const ef_stream_edge_config_t* edges,
                            uint32_t n) {
    memset(c, 0, sizeof *c);
    c->struct_size = sizeof *c;
    c->struct_version = EF_STREAM_CONFIG_VERSION;
    snprintf(c->stream_id, sizeof c->stream_id, "%s", "camera-stream");
    snprintf(c->source_id, sizeof c->source_id, "%s", "camera");
    c->edge_count = n;
    for (uint32_t i = 0; i < n; ++i) c->edges[i] = edges[i];
}

static void push_init(ef_stream_push_t* p, const char* edge, uint64_t gen, uint64_t seq,
                      uint64_t now) {
    memset(p, 0, sizeof *p);
    p->struct_size = sizeof *p;
    p->struct_version = EF_STREAM_PUSH_VERSION;
    snprintf(p->stream_id, sizeof p->stream_id, "%s", "camera-stream");
    snprintf(p->source_id, sizeof p->source_id, "%s", "camera");
    snprintf(p->edge_id, sizeof p->edge_id, "%s", edge);
    p->generation = gen;
    p->sequence = seq;
    snprintf(p->clock_id, sizeof p->clock_id, "%s", "camera-clock");
    p->source_timestamp_ns = 5000 + seq;
    p->timestamp_mapping_valid = 1;
    p->clock_mapping_method = EF_STREAM_CLOCK_MAPPING_OFFSET;
    p->clock_mapping_offset_ns = 1000;
    p->clock_mapping_uncertainty_ns = 25;
    p->clock_mapping_age_ns = 5;
    p->payload_dtype = EF_DTYPE_FLOAT32;
    p->payload_rank = 2;
    p->payload_layout = EF_CONTRACT_LAYOUT_FLAT;
    p->payload_dims[0] = 1;
    p->payload_dims[1] = 2;
    p->payload_bytes = 8;
    p->now_monotonic_ns = now;
}

int main(void) {
    ef_stream_error_t err;
    serr_init(&err);

    /* 1. Packet/clock/GAP/EOS/lifecycle/generation + serialization. */
    {
        ef_stream_edge_config_t e;
        edge_init(&e, "frames", 4, 4096, EF_STREAM_POLICY_PRESERVE_ALL_REJECT_NEW, 0, 128);
        ef_stream_config_t cfg;
        stream_cfg_init(&cfg, &e, 1);
        ef_stream_t* stream = NULL;
        CHECK(ef_stream_create(&cfg, &stream, &err) == EF_OK && stream != NULL);
        ef_stream_source_result_t sr;
        ef_stream_source_state_t st;
        CHECK(ef_stream_source_state(stream, &st, &err) == EF_OK &&
              st.state == EF_STREAM_STATE_CONFIGURED && st.generation == 0);
        CHECK(ef_stream_source_command(stream, EF_STREAM_CMD_START, 1, &sr, &err) == EF_OK &&
              sr.state == EF_STREAM_STATE_RUNNING && sr.generation == 1 &&
              sr.event == EF_STREAM_EVENT_STARTED);
        CHECK(ef_stream_source_command(stream, EF_STREAM_CMD_START, 2, &sr, &err) == EF_OK &&
              sr.event == EF_STREAM_EVENT_DUPLICATE_COMMAND && sr.generation == 1);
        float data[2] = {1.0f, 2.0f};
        ef_stream_push_t p;
        push_init(&p, "frames", 1, 105, 1000);
        p.payload_data = data;
        ef_stream_packet_t p105;
        CHECK(ef_stream_push(stream, &p, &p105, &err) == EF_OK);
        CHECK(p105.sequence == 105 && p105.source_timestamp_ns == 5105 &&
              strcmp(p105.clock_id, "camera-clock") == 0 &&
              p105.timestamp_mapping_valid == 1 &&
              p105.clock_mapping_method == EF_STREAM_CLOCK_MAPPING_OFFSET &&
              p105.mapped_monotonic_ns == 6105 &&
              p105.clock_mapping_offset_ns == 1000 &&
              p105.clock_mapping_uncertainty_ns == 25 &&
              p105.payload_token != 0 && p105.payload_bytes == 8);
        // Sequence 108 records GAP 106-107, preserves 108 (no fabrication/renumber).
        push_init(&p, "frames", 1, 108, 1000);
        p.payload_data = data;
        ef_stream_packet_t p108;
        CHECK(ef_stream_push(stream, &p, &p108, &err) == EF_OK);
        CHECK(p108.sequence == 108 && (p108.flags & EF_STREAM_PACKET_FLAG_GAP) != 0 &&
              p108.gap_start_sequence == 106 && p108.gap_count == 2);
        // Packet schema round-trip (metadata; payload token is EdgeFlow reference).
        char text[8192];
        size_t len = 0;
        CHECK(ef_stream_packet_serialize(&p108, text, sizeof text, &len, &err) == EF_OK &&
              len > 0);
        ef_stream_packet_t parsed;
        CHECK(ef_stream_packet_deserialize(text, len, &parsed, &err) == EF_OK);
        CHECK(memcmp(&parsed, &p108, sizeof p108) == 0);
        char ext[8192];
        snprintf(ext, sizeof ext, "%sopt.future=1\n", text);
        CHECK(ef_stream_packet_deserialize(ext, strlen(ext), &parsed, &err) == EF_OK);
        snprintf(ext, sizeof ext, "%smystery=1\n", text);
        CHECK(ef_stream_packet_deserialize(ext, strlen(ext), &parsed, &err) ==
              EF_INVALID_ARGUMENT && err.code == EF_STREAM_ERR_MALFORMED_PACKET);
        // Duplicate/out-of-order rejects explicitly.
        push_init(&p, "frames", 1, 107, 1000);
        p.payload_data = data;
        CHECK(ef_stream_push(stream, &p, &p105, &err) == EF_INVALID_ARGUMENT &&
              err.code == EF_STREAM_ERR_SEQUENCE_ORDER);
        // Unmapped clock: no fabricated mapped timestamp; flag set.
        push_init(&p, "frames", 1, 109, 1000);
        p.payload_data = data;
        p.timestamp_mapping_valid = 0;
        p.clock_mapping_method = EF_STREAM_CLOCK_MAPPING_NONE;
        p.clock_mapping_offset_ns = 0;
        p.clock_mapping_uncertainty_ns = 0;
        p.clock_mapping_age_ns = 0;
        p.mapped_monotonic_ns = 0;
        ef_stream_packet_t p109;
        CHECK(ef_stream_push(stream, &p, &p109, &err) == EF_OK &&
              (p109.flags & EF_STREAM_PACKET_FLAG_TIMESTAMP_UNAVAILABLE) != 0 &&
              p109.mapped_monotonic_ns == 0 && p109.source_timestamp_ns == 5109);
        // Invalid mapping and expired deadline errors.
        push_init(&p, "frames", 1, 110, 1000);
        p.payload_data = data;
        p.timestamp_mapping_valid = 0;
        p.mapped_monotonic_ns = 9;
        CHECK(ef_stream_push(stream, &p, &p105, &err) == EF_INVALID_ARGUMENT &&
              err.code == EF_STREAM_ERR_INVALID_CLOCK_MAPPING);
        push_init(&p, "frames", 1, 110, 1000);
        p.payload_data = data;
        p.deadline_valid = 1;
        p.deadline_monotonic_ns = 999;
        CHECK(ef_stream_push(stream, &p, &p105, &err) == EF_TIMEOUT &&
              err.code == EF_STREAM_ERR_DEADLINE_EXPIRED);
        // EOS pushes accepted then state EOS blocks; queued drains; release once.
        push_init(&p, "frames", 1, 110, 1000);
        p.payload_data = data;
        p.packet_flags = EF_STREAM_PACKET_FLAG_EOS;
        ef_stream_packet_t peos;
        CHECK(ef_stream_push(stream, &p, &peos, &err) == EF_OK &&
              (peos.flags & EF_STREAM_PACKET_FLAG_EOS) != 0);
        CHECK(ef_stream_source_state(stream, &st, &err) == EF_OK &&
              st.state == EF_STREAM_STATE_EOS && st.generation == 1);
        push_init(&p, "frames", 1, 111, 1000);
        p.payload_data = data;
        CHECK(ef_stream_push(stream, &p, &p105, &err) == EF_INVALID_STATE);
        ef_stream_packet_t popped;
        const void* view = NULL;
        uint64_t sz = 0;
        for (int i = 0; i < 4; ++i) {
            CHECK(ef_stream_pop(stream, "frames", 2000, &popped, &err) == EF_OK);
            CHECK(ef_stream_payload_view(stream, popped.payload_token, &view, &sz, &err) ==
                  EF_OK && sz == 8 && view != NULL);
            CHECK(ef_stream_packet_release(stream, popped.payload_token, &err) == EF_OK);
        }
        CHECK(ef_stream_pop(stream, "frames", 2000, &popped, &err) == EF_NOT_FOUND);
        // Restart increments generation and invalidates stale callbacks.
        CHECK(ef_stream_source_command(stream, EF_STREAM_CMD_RESTART, 3000, &sr, &err) == EF_OK &&
              sr.generation == 2 && sr.event == EF_STREAM_EVENT_RESTARTED);
        push_init(&p, "frames", 1, 200, 3000);
        p.payload_data = data;
        CHECK(ef_stream_push(stream, &p, &p105, &err) == EF_STALE &&
              err.code == EF_STREAM_ERR_STALE_GENERATION);
        push_init(&p, "frames", 2, 200, 3000);
        p.payload_data = data;
        CHECK(ef_stream_push(stream, &p, &p105, &err) == EF_OK);
        CHECK(ef_stream_packet_release(stream, p105.payload_token, &err) == EF_OK);
        CHECK(ef_stream_packet_release(stream, p105.payload_token, &err) == EF_NOT_FOUND &&
              err.code == EF_STREAM_ERR_DOUBLE_RELEASE);
        // Pause/resume/permission/unavailable/failure lifecycle.
        CHECK(ef_stream_source_command(stream, EF_STREAM_CMD_PAUSE, 3100, &sr, &err) == EF_OK &&
              sr.state == EF_STREAM_STATE_PAUSED);
        CHECK(ef_stream_source_command(stream, EF_STREAM_CMD_RESUME, 3101, &sr, &err) == EF_OK &&
              sr.state == EF_STREAM_STATE_RUNNING);
        CHECK(ef_stream_source_event(stream, EF_STREAM_EVENT_PERMISSION_DENIED, &sr, &err) ==
              EF_OK && sr.state == EF_STREAM_STATE_PERMISSION_DENIED);
        CHECK(ef_stream_source_event(stream, EF_STREAM_EVENT_UNAVAILABLE, &sr, &err) == EF_OK &&
              sr.state == EF_STREAM_STATE_UNAVAILABLE);
        CHECK(ef_stream_source_event(stream, EF_STREAM_EVENT_FAILED, &sr, &err) == EF_OK &&
              sr.state == EF_STREAM_STATE_FAILED);
        ef_stream_destroy(stream);
    }
    PASS_CASE("stream_packet_clock_gap_lifecycle_and_schema");

    /* 2. Bounded rings, explicit overflow policies, exact counters/ownership. */
    {
        ef_stream_edge_config_t edges[2];
        edge_init(&edges[0], "latest", 2, 2048, EF_STREAM_POLICY_LATEST_ONLY, 0, 128);
        edge_init(&edges[1], "preserve", 2, 2048, EF_STREAM_POLICY_PRESERVE_ALL_REJECT_NEW, 0, 128);
        ef_stream_config_t cfg;
        stream_cfg_init(&cfg, edges, 2);
        ef_stream_t* stream = NULL;
        CHECK(ef_stream_create(&cfg, &stream, &err) == EF_OK);
        ef_stream_source_result_t sr;
        CHECK(ef_stream_source_command(stream, EF_STREAM_CMD_START, 1, &sr, &err) == EF_OK);
        float data[2] = {4.0f, 5.0f};
        ef_stream_push_t p;
        ef_stream_packet_t out;
        for (uint64_t seq = 1; seq <= 2; ++seq) {
            push_init(&p, "preserve", 1, seq, 100);
            p.payload_data = data;
            CHECK(ef_stream_push(stream, &p, &out, &err) == EF_OK);
        }
        push_init(&p, "preserve", 1, 3, 100);
        p.payload_data = data;
        CHECK(ef_stream_push(stream, &p, &out, &err) == EF_QUOTA &&
              err.code == EF_STREAM_ERR_QUEUE_FULL);
        ef_stream_stats_t stats;
        CHECK(ef_stream_edge_stats(stream, "preserve", &stats, &err) == EF_OK);
        CHECK(stats.items == 2 && stats.bytes == 2 * (8 + EF_STREAM_SLOT_OVERHEAD_BYTES) &&
              stats.bytes <= stats.capacity_bytes && stats.high_water_items == 2 &&
              stats.rejected_packets == 1 && stats.active_payload_tokens == 2);
        uint32_t dropped = 0;
        CHECK(ef_stream_edge_drain(stream, "preserve", &dropped, &err) == EF_OK && dropped == 2);
        CHECK(ef_stream_edge_stats(stream, "preserve", &stats, &err) == EF_OK &&
              stats.items == 0 && stats.bytes == 0 && stats.dropped_packets == 2 &&
              stats.active_payload_tokens == 0);
        // latest-only drops oldest, counts drop, propagates GAP on next delivered packet.
        for (uint64_t seq = 1; seq <= 3; ++seq) {
            push_init(&p, "latest", 1, seq, 100 + seq);
            p.payload_data = data;
            CHECK(ef_stream_push(stream, &p, &out, &err) == EF_OK);
            if (seq == 3) {
                CHECK((out.flags & EF_STREAM_PACKET_FLAG_GAP) != 0 &&
                      out.gap_start_sequence == 1 && out.gap_count == 1);
            }
        }
        CHECK(ef_stream_edge_stats(stream, "latest", &stats, &err) == EF_OK);
        CHECK(stats.items == 2 && stats.high_water_items <= stats.capacity_items &&
              stats.high_water_bytes <= stats.capacity_bytes && stats.dropped_packets == 1 &&
              stats.dropped_bytes == 8 + EF_STREAM_SLOT_OVERHEAD_BYTES &&
              stats.gap_packets == 1 && stats.gap_sequences == 1);
        ef_stream_packet_t pop1, pop2;
        CHECK(ef_stream_pop(stream, "latest", 200, &pop1, &err) == EF_OK && pop1.sequence == 2);
        CHECK(ef_stream_pop(stream, "latest", 200, &pop2, &err) == EF_OK && pop2.sequence == 3 &&
              (pop2.flags & EF_STREAM_PACKET_FLAG_GAP) != 0);
        CHECK(ef_stream_packet_release(stream, pop1.payload_token, &err) == EF_OK);
        CHECK(ef_stream_packet_release(stream, pop2.payload_token, &err) == EF_OK);
        CHECK(ef_stream_edge_stats(stream, "latest", &stats, &err) == EF_OK &&
              stats.active_payload_tokens == 0);
        // Blocking policy refused for producer not allowed to block.
        ef_stream_edge_config_t badedge;
        edge_init(&badedge, "block", 1, 256, EF_STREAM_POLICY_BLOCK_IF_ALLOWED, 0, 120);
        ef_stream_config_t badcfg;
        stream_cfg_init(&badcfg, &badedge, 1);
        ef_stream_t* bad = NULL;
        CHECK(ef_stream_create(&badcfg, &bad, &err) == EF_INVALID_ARGUMENT &&
              err.code == EF_STREAM_ERR_BLOCK_FORBIDDEN && bad == NULL);
        ef_stream_destroy(stream);
    }
    PASS_CASE("stream_bounded_rings_overflow_and_ownership");

    /* 3. Continuous processing through real M6 plan + M5 scheduler. */
    {
        const uint64_t dims[2] = {1, 2};
        ef_contract_tensor_t in_t, out_t;
        memset(&in_t, 0, sizeof in_t);
        in_t.struct_size = sizeof in_t;
        in_t.struct_version = EF_CONTRACT_TENSOR_VERSION;
        in_t.port_name[0] = '\0';
        snprintf(in_t.port_name, sizeof in_t.port_name, "%s", "in");
        in_t.dtype = EF_DTYPE_FLOAT32;
        in_t.layout = EF_CONTRACT_LAYOUT_FLAT;
        in_t.optionality = EF_CONTRACT_OPTIONALITY_REQUIRED;
        in_t.normalization = EF_CONTRACT_NORMALIZATION_NONE;
        in_t.semantic = EF_CONTRACT_SEMANTIC_GENERIC;
        in_t.quantization_bits = 32;
        in_t.rank = 2;
        in_t.shape_min[0] = in_t.shape_max[0] = 1;
        in_t.shape_min[1] = in_t.shape_max[1] = 2;
        out_t = in_t;
        snprintf(out_t.port_name, sizeof out_t.port_name, "%s", "out");

        ef_pipeline_port_t in_port, out_port;
        memset(&in_port, 0, sizeof in_port);
        in_port.struct_size = sizeof in_port;
        in_port.struct_version = EF_PIPELINE_PORT_VERSION;
        snprintf(in_port.port_id, sizeof in_port.port_id, "%s", "in");
        in_port.direction = 1;
        in_port.dtype = EF_DTYPE_FLOAT32;
        in_port.rank = 2;
        in_port.dims[0] = 1;
        in_port.dims[1] = 2;
        memset(&out_port, 0, sizeof out_port);
        out_port.struct_size = sizeof out_port;
        out_port.struct_version = EF_PIPELINE_PORT_VERSION;
        snprintf(out_port.port_id, sizeof out_port.port_id, "%s", "out");
        out_port.direction = 2;
        out_port.dtype = EF_DTYPE_FLOAT32;
        out_port.rank = 2;
        out_port.dims[0] = 1;
        out_port.dims[1] = 2;

        ef_pipeline_node_t node;
        memset(&node, 0, sizeof node);
        node.struct_size = sizeof node;
        node.struct_version = EF_PIPELINE_NODE_VERSION;
        node.node_id = 1;
        snprintf(node.name, sizeof node.name, "%s", "scale");
        node.kind = EF_PIPELINE_NODE_OP;
        snprintf(node.op_name, sizeof node.op_name, "%s", "scale_bias");
        node.param_count = 2;
        node.params[0] = 2.0f;
        node.params[1] = 1.0f;
        ef_pipeline_port_t ports[2] = {in_port, out_port};
        node.ports = ports;
        node.port_count = 2;
        node.failure_policy = EF_PIPELINE_FAILURE_INHERIT;
        node.aggregation_policy = EF_PIPELINE_AGGREGATION_NONE;
        node.task_class = EF_TASK_CLASS_INTERACTIVE;
        node.priority = 3;
        ef_pipeline_graph_output_t graph_out;
        memset(&graph_out, 0, sizeof graph_out);
        graph_out.struct_size = sizeof graph_out;
        graph_out.struct_version = EF_PIPELINE_OUTPUT_VERSION;
        graph_out.node_id = 1;
        snprintf(graph_out.port_id, sizeof graph_out.port_id, "%s", "out");
        ef_pipeline_descriptor_t desc;
        memset(&desc, 0, sizeof desc);
        desc.struct_size = sizeof desc;
        desc.struct_version = EF_PIPELINE_DESCRIPTOR_VERSION;
        snprintf(desc.pipeline_id, sizeof desc.pipeline_id, "%s", "stream.scale");
        desc.pipeline_version = 1;
        desc.schema_version = EF_PIPELINE_SCHEMA_VERSION;
        desc.failure_policy = EF_PIPELINE_FAILURE_FAIL_FAST;
        desc.nodes = &node;
        desc.node_count = 1;
        desc.outputs = &graph_out;
        desc.output_count = 1;
        ef_pipeline_compile_inputs_t input_cfg;
        memset(&input_cfg, 0, sizeof input_cfg);
        input_cfg.struct_size = sizeof input_cfg;
        input_cfg.struct_version = EF_PIPELINE_COMPILE_INPUTS_VERSION;
        input_cfg.resource_limit_bytes = 1000000;
        ef_pipeline_plan_t* plan = NULL;
        ef_pipeline_diagnostic_t diag;
        memset(&diag, 0, sizeof diag);
        diag.struct_size = sizeof diag;
        diag.struct_version = EF_PIPELINE_DIAGNOSTIC_VERSION;
        CHECK(ef_pipeline_compile(&desc, &input_cfg, &plan, &diag) == EF_OK && plan != NULL);
        (void)in_t;
        (void)out_t;

        ef_scheduler_config_t scfg;
        memset(&scfg, 0, sizeof scfg);
        scfg.struct_size = sizeof scfg;
        scfg.struct_version = EF_SCHEDULER_CONFIG_VERSION;
        scfg.session_manager = NULL;
        scfg.worker_count = 1;
        scfg.queue_capacity_background = 4;
        scfg.queue_capacity_interactive = 4;
        scfg.queue_capacity_system = 2;
        scfg.aging_interval_ns = 1000000;
        scfg.aging_boost_per_interval = 1;
        scfg.estimate_confidence_min = 50;
        scfg.policy_version = EF_SCHEDULER_POLICY_VERSION;
        ef_scheduler_t* scheduler = NULL;
        CHECK(ef_scheduler_create(&scfg, &scheduler) == EF_OK && scheduler != NULL);

        ef_stream_edge_config_t e;
        edge_init(&e, "frames", 2, 4096, EF_STREAM_POLICY_LATEST_ONLY, 0, 128);
        ef_stream_config_t stream_cfg;
        stream_cfg_init(&stream_cfg, &e, 1);
        ef_stream_t* stream = NULL;
        CHECK(ef_stream_create(&stream_cfg, &stream, &err) == EF_OK);
        ef_stream_source_result_t sr;
        CHECK(ef_stream_source_command(stream, EF_STREAM_CMD_START, 1, &sr, &err) == EF_OK);
        ef_stream_processor_config_t pcfg;
        memset(&pcfg, 0, sizeof pcfg);
        pcfg.struct_size = sizeof pcfg;
        pcfg.struct_version = EF_STREAM_PROCESSOR_CONFIG_VERSION;
        pcfg.stream = stream;
        snprintf(pcfg.edge_id, sizeof pcfg.edge_id, "%s", "frames");
        pcfg.plan = plan;
        pcfg.scheduler = scheduler;
        pcfg.input_node_id = 1;
        snprintf(pcfg.input_port_id, sizeof pcfg.input_port_id, "%s", "in");
        pcfg.max_inflight = 2;
        pcfg.max_outputs = 1;
        pcfg.max_output_bytes = 1024;
        pcfg.output_policy = EF_STREAM_POLICY_LATEST_ONLY;
        ef_stream_processor_t* processor = NULL;
        CHECK(ef_stream_processor_create(&pcfg, &processor, &err) == EF_OK && processor != NULL);

        float values[2] = {1.0f, 2.0f};
        ef_stream_push_t p;
        ef_stream_packet_t pkt;
        for (uint64_t seq = 1; seq <= 2; ++seq) {
            push_init(&p, "frames", 1, seq, 100 + seq);
            values[0] = (float)seq;
            values[1] = 1.0f;
            p.payload_data = values;
            CHECK(ef_stream_push(stream, &p, &pkt, &err) == EF_OK);
        }
        ef_stream_process_outcome_t outcome;
        CHECK(ef_stream_process_poll(processor, 200, &outcome, &err) == EF_OK);
        CHECK(outcome.processed == 1 && outcome.sequence == 1 && outcome.run_status == EF_OK &&
              outcome.outputs_queued == 1);
        // Slow consumer: second result with queue capacity 1 drops the oldest result.
        CHECK(ef_stream_process_poll(processor, 201, &outcome, &err) == EF_OK);
        CHECK(outcome.processed == 1 && outcome.sequence == 2 && outcome.outputs_queued == 1);
        ef_stream_result_t result;
        CHECK(ef_stream_result_pop(processor, &result, &err) == EF_OK);
        CHECK(result.sequence == 2 && result.output_count == 1 && result.outputs[0] != NULL);
        const void* rview = NULL;
        size_t rsize = 0;
        CHECK(ef_buf_data(result.outputs[0], &rview, &rsize) == EF_OK && rsize == 8);
        const float* rv = (const float*)rview;
        CHECK(rv[0] == 5.0f && rv[1] == 3.0f);
        ef_buf_release(result.outputs[0]);
        ef_stream_processor_stats_t pstats;
        CHECK(ef_stream_processor_stats_get(processor, &pstats, &err) == EF_OK);
        CHECK(pstats.processed_packets == 2 && pstats.outputs_dropped == 1 &&
              pstats.output_items == 0 && pstats.output_bytes == 0 &&
              pstats.high_water_output_items <= 1 && pstats.high_water_output_bytes <= 1024);
        CHECK(ef_stream_process_poll(processor, 202, &outcome, &err) == EF_OK &&
              outcome.processed == 0);
        CHECK(ef_stream_result_pop(processor, &result, &err) == EF_NOT_FOUND);
        // Invalid payload shape reaches M6 validation and fails without leaking token.
        push_init(&p, "frames", 1, 3, 203);
        p.payload_data = values;
        p.payload_dims[1] = 3;
        p.payload_bytes = 12;
        CHECK(ef_stream_push(stream, &p, &pkt, &err) == EF_OK);
        CHECK(ef_stream_process_poll(processor, 204, &outcome, &err) == EF_OK);
        CHECK(outcome.processed == 1 && outcome.run_status != EF_OK &&
              outcome.outputs_queued == 0);
        // Stop drops queued packets and releases payloads; active tokens zero.
        uint32_t dropped = 0;
        CHECK(ef_stream_edge_drain(stream, "frames", &dropped, &err) == EF_OK);
        ef_stream_stats_t stats;
        CHECK(ef_stream_edge_stats(stream, "frames", &stats, &err) == EF_OK &&
              stats.active_payload_tokens == 0 && stats.items <= stats.capacity_items &&
              stats.high_water_bytes <= stats.capacity_bytes);
        printf("M10_METRIC processor_packets %llu\n",
               (unsigned long long)pstats.processed_packets);
        printf("M10_METRIC outputs_dropped %llu\n",
               (unsigned long long)pstats.outputs_dropped);
        printf("M10_METRIC bounded_high_water_items %u\n", pstats.high_water_output_items);
        ef_stream_processor_destroy(processor);
        ef_stream_destroy(stream);
        ef_scheduler_destroy(scheduler);
        ef_pipeline_plan_destroy(plan);
    }
    PASS_CASE("stream_processing_m6_m5_continuous_output");

    printf("M10 ABI OK: packet/clock/GAP/EOS/schema, bounded rings/overflow/ownership, and bounded continuous M6/M5 processing passed\n");
    return 0;
}
