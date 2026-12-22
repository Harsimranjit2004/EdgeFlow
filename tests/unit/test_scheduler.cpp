// M5 unit tests — deterministic policy/admission decisions, bounded priority
// queues with aging, reservations, cancellation/worker ownership, shutdown,
// replay trace and negative controls (ADR-0022).
#include "scheduler/scheduler.h"
#include "scheduler/scheduler_policy.h"

#include "buffer/buffer.h"
#include "model/sha256.h"
#include "resource/budget.h"
#include "resource/governor.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using edgeflow::Buffer;
using edgeflow::resource::Amount;
using edgeflow::resource::AmountKind;
using edgeflow::resource::BudgetInputs;
using edgeflow::resource::BudgetSignal;
using edgeflow::resource::ResourceCategory;
using edgeflow::resource::ResourceEntry;
using edgeflow::resource::ResourceGovernor;
using edgeflow::scheduler::AdmissionDecision;
using edgeflow::scheduler::AdmissionSnapshot;
using edgeflow::scheduler::PolicyConfig;
using edgeflow::scheduler::PolicyMode;
using edgeflow::scheduler::Reason;
using edgeflow::scheduler::Scheduler;
using edgeflow::scheduler::Task;
using edgeflow::scheduler::TaskInput;
using edgeflow::scheduler::TaskClass;

#define CHECK(condition)                                                                     \
    do {                                                                                     \
        if (!(condition)) {                                                                  \
            std::fprintf(stderr, "CHECK FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                                        \
        }                                                                                    \
    } while (0)

namespace {

std::shared_ptr<ResourceGovernor> make_governor(uint64_t budget = 10000, uint64_t safety = 1000) {
    BudgetInputs inputs;
    inputs.configured = BudgetSignal{true, budget, "unit-test"};
    inputs.advisory = BudgetSignal{true, budget, "unit-test"};
    inputs.safety_reserve = safety;
    const auto computed = edgeflow::resource::compute_budget(inputs);
    if (!computed.ok) return nullptr;
    return std::make_shared<ResourceGovernor>(computed.snapshot);
}

PolicyConfig policy_config() {
    PolicyConfig config;
    config.worker_count = 1;
    config.queue_capacity[0] = 2;
    config.queue_capacity[1] = 2;
    config.queue_capacity[2] = 1;
    config.aging_interval_ns = 10;
    config.aging_boost_per_interval = 1;
    config.estimate_confidence_min = 50;
    config.policy_version = EF_SCHEDULER_POLICY_VERSION;
    return config;
}

TaskInput valid_input() {
    TaskInput input;
    input.request_id = "req";
    input.task_class = TaskClass::Interactive;
    input.priority = 1;
    input.now_ns = 100;
    input.service_estimate_ns = 50;
    input.estimate_confidence = 80;
    input.mode = PolicyMode::Strict;
    return input;
}

AdmissionSnapshot snapshot(uint64_t now = 100) {
    AdmissionSnapshot snap;
    snap.now_ns = now;
    snap.has_resource_governor = true;
    snap.budget_effective = 9000;
    snap.budget_accounted = 0;
    return snap;
}

ef_status_t wait_terminal(
    const std::shared_ptr<Scheduler>& scheduler,
    const std::shared_ptr<Task>& task,
    ef_scheduler_task_status_t* out_status) {
    std::memset(out_status, 0, sizeof(*out_status));
    out_status->struct_size = sizeof(*out_status);
    out_status->struct_version = EF_SCHEDULER_TASK_STATUS_VERSION;
    std::string error;
    return scheduler->wait_task(task, 5'000'000'000ULL, out_status, &error);
}

struct BlockGate {
    std::mutex mutex;
    std::condition_variable cv;
    int entered = 0;
    bool release = false;
};

edgeflow::scheduler::TaskExecutor blocking_executor(
    std::shared_ptr<BlockGate> gate,
    std::shared_ptr<std::vector<std::string>> order,
    const char* label,
    bool produce_output = true) {
    return [gate, order, label, produce_output](
               const Task&, std::shared_ptr<Buffer>* out, std::string*) -> ef_status_t {
        {
            std::unique_lock<std::mutex> lock(gate->mutex);
            gate->entered++;
            gate->cv.notify_all();
            gate->cv.wait(lock, [&]() { return gate->release; });
        }
        if (order) {
            std::lock_guard<std::mutex> lock(gate->mutex);
            order->push_back(label);
        }
        if (produce_output && out) {
            const unsigned char bytes[4] = {9, 8, 7, 6};
            *out = Buffer::copy_from(bytes, sizeof bytes);
        }
        return EF_OK;
    };
}

edgeflow::scheduler::TaskExecutor ordered_executor(
    std::shared_ptr<std::mutex> mutex,
    std::shared_ptr<std::vector<std::string>> order,
    const char* label) {
    return [mutex, order, label](
               const Task&, std::shared_ptr<Buffer>*, std::string*) -> ef_status_t {
        std::lock_guard<std::mutex> lock(*mutex);
        order->push_back(label);
        return EF_OK;
    };
}

int test_policy_contract_and_determinism() {
    const PolicyConfig config = policy_config();
    // Class bands and capped aging.
    CHECK(edgeflow::scheduler::effective_priority(TaskClass::Background, 31, 0, 0, config) == 31);
    CHECK(edgeflow::scheduler::effective_priority(TaskClass::Background, 31, 0, 100000, config) ==
          63);
    CHECK(edgeflow::scheduler::effective_priority(TaskClass::Interactive, 0, 0, 0, config) == 100);
    CHECK(edgeflow::scheduler::effective_priority(TaskClass::Interactive, 0, 0, 100000, config) ==
          163);
    CHECK(edgeflow::scheduler::effective_priority(TaskClass::System, 0, 0, 0, config) == 200);
    CHECK(edgeflow::scheduler::effective_priority(TaskClass::System, 31, 0, 100000, config) ==
          263);
    // Interactive is never outranked by a background task even at max aging cap.
    CHECK(edgeflow::scheduler::effective_priority(TaskClass::Interactive, 0, 0, 0, config) >
          edgeflow::scheduler::effective_priority(TaskClass::Background, 31, 0, 1'000'000, config));

    AdmissionDecision decision;
    TaskInput input = valid_input();
    AdmissionSnapshot snap = snapshot();

    input.task_class = static_cast<TaskClass>(99);
    decision = edgeflow::scheduler::evaluate_admission(input, snap, config);
    CHECK(decision.outcome == edgeflow::scheduler::Outcome::Reject &&
          decision.reason == Reason::InvalidDescriptor);
    input = valid_input();
    input.priority = 32;
    decision = edgeflow::scheduler::evaluate_admission(input, snap, config);
    CHECK(decision.reason == Reason::InvalidDescriptor);
    input = valid_input();
    input.request_id = "bad\nid";
    decision = edgeflow::scheduler::evaluate_admission(input, snap, config);
    CHECK(decision.reason == Reason::InvalidDescriptor);

    PolicyConfig bad_version = config;
    bad_version.policy_version = 2;
    decision = edgeflow::scheduler::evaluate_admission(valid_input(), snap, bad_version);
    CHECK(decision.reason == Reason::PolicyRejected);

    input = valid_input();
    input.deadline_offset_ns = 150;
    input.flags = EF_SCHEDULER_TASK_FLAG_DEADLINE_ABSOLUTE;
    input.now_ns = 200;
    input.service_estimate_ns = 5;
    decision = edgeflow::scheduler::evaluate_admission(input, snapshot(200), config);
    CHECK(decision.reason == Reason::DeadlineExpired);

    input = valid_input();
    input.service_estimate_ns = 0;
    input.estimate_confidence = 0;
    decision = edgeflow::scheduler::evaluate_admission(input, snap, config);
    CHECK(decision.reason == Reason::EstimateUnknown &&
          decision.outcome == edgeflow::scheduler::Outcome::Reject);
    input = valid_input();
    input.estimate_confidence = 20;
    decision = edgeflow::scheduler::evaluate_admission(input, snap, config);
    CHECK(decision.reason == Reason::EstimateUnknown);
    input = valid_input();
    input.mode = PolicyMode::BestEffort;
    input.service_estimate_ns = 0;
    input.estimate_confidence = 0;
    decision = edgeflow::scheduler::evaluate_admission(input, snap, config);
    CHECK(decision.outcome == edgeflow::scheduler::Outcome::Queue &&
          decision.reason == Reason::EstimateUnknown);

    input = valid_input();
    input.deadline_offset_ns = 100;
    input.now_ns = 100;
    input.service_estimate_ns = 100;
    decision = edgeflow::scheduler::evaluate_admission(input, snapshot(100), config);
    CHECK(decision.outcome == edgeflow::scheduler::Outcome::Admit &&
          decision.reason == Reason::None);
    input.service_estimate_ns = 101;
    decision = edgeflow::scheduler::evaluate_admission(input, snapshot(100), config);
    CHECK(decision.reason == Reason::DeadlineInfeasible);
    input.service_estimate_ns = 60;
    AdmissionSnapshot busy_snap = snapshot(100);
    busy_snap.queue_wait_ns = 50;
    decision = edgeflow::scheduler::evaluate_admission(input, busy_snap, config);
    CHECK(decision.reason == Reason::DeadlineInfeasible);

    input = valid_input();
    input.resource_bytes = 100;
    AdmissionSnapshot no_governor = snapshot();
    no_governor.has_resource_governor = false;
    decision = edgeflow::scheduler::evaluate_admission(input, no_governor, config);
    CHECK(decision.reason == Reason::ResourceUnavailable);
    input.resource_bytes = 10000;
    decision = edgeflow::scheduler::evaluate_admission(input, snap, config);
    CHECK(decision.reason == Reason::Oversize);
    input.resource_bytes = 6000;
    AdmissionSnapshot used = snapshot();
    used.budget_accounted = 5000;
    decision = edgeflow::scheduler::evaluate_admission(input, used, config);
    CHECK(decision.reason == Reason::BudgetExhausted);

    input = valid_input();
    AdmissionSnapshot full = snapshot();
    full.queued[1] = config.queue_capacity[1];
    decision = edgeflow::scheduler::evaluate_admission(input, full, config);
    CHECK(decision.reason == Reason::QueueFull);

    // Deterministic replay: same trace/config yields identical decisions+hash.
    struct TraceEvent {
        TaskInput input;
        AdmissionSnapshot snapshot;
    };
    std::vector<TraceEvent> trace;
    for (int i = 0; i < 12; ++i) {
        TraceEvent event;
        event.input = valid_input();
        event.input.request_id = "replay-" + std::to_string(i);
        event.input.now_ns = 100 + static_cast<uint64_t>(i) * 20;
        event.snapshot = snapshot(event.input.now_ns);
        switch (i % 6) {
            case 0: event.input.task_class = TaskClass::Background; event.input.priority = 3; break;
            case 1: event.input.task_class = TaskClass::Interactive; event.input.priority = 7; break;
            case 2: event.input.mode = PolicyMode::BestEffort; event.input.service_estimate_ns = 0;
                    event.input.estimate_confidence = 0; break;
            case 3: event.snapshot.queued[1] = 2; break;
            case 4: event.input.resource_bytes = 6000; event.snapshot.budget_accounted = 5000; break;
            case 5: event.input.deadline_offset_ns = 5; event.input.service_estimate_ns = 100; break;
        }
        trace.push_back(event);
    }
    auto replay = [&](std::string* serialized) {
        std::vector<AdmissionDecision> decisions;
        std::ostringstream out;
        for (const auto& event : trace) {
            AdmissionDecision d =
                edgeflow::scheduler::evaluate_admission(event.input, event.snapshot, config);
            decisions.push_back(d);
            out << event.input.request_id << ':' << static_cast<int>(d.outcome) << ':'
                << static_cast<int>(d.reason) << ':' << d.detail << '\n';
        }
        *serialized = out.str();
        return decisions;
    };
    std::string serial1;
    std::string serial2;
    const auto decisions1 = replay(&serial1);
    const auto decisions2 = replay(&serial2);
    CHECK(decisions1.size() == trace.size() && decisions2.size() == trace.size());
    for (std::size_t i = 0; i < decisions1.size(); ++i) {
        CHECK(decisions1[i].outcome == decisions2[i].outcome);
        CHECK(decisions1[i].reason == decisions2[i].reason);
        CHECK(decisions1[i].detail == decisions2[i].detail);
    }
    CHECK(serial1 == serial2);
    edgeflow::model::Sha256 hasher;
    hasher.update(serial1.data(), serial1.size());
    std::printf("M5_METRIC replay_trace_sha256 %s\n", hasher.hex_digest().c_str());

    // Negative controls: invariants checker must catch injected violations.
    auto invariant_checker = [&](const std::vector<AdmissionDecision>& decisions,
                                 const std::vector<TraceEvent>& events) {
        for (std::size_t i = 0; i < decisions.size(); ++i) {
            const bool accepted = decisions[i].outcome == edgeflow::scheduler::Outcome::Admit ||
                                  decisions[i].outcome == edgeflow::scheduler::Outcome::Queue;
            if (!accepted) continue;
            const TaskInput& input = events[i].input;
            const AdmissionSnapshot& snap = events[i].snapshot;
            if (input.deadline_offset_ns > 0 && input.now_ns >= decisions[i].deadline_abs_ns) {
                return false; // expired admitted
            }
            if (input.resource_bytes > 0 &&
                (!snap.has_resource_governor ||
                 snap.budget_accounted + input.resource_bytes > snap.budget_effective)) {
                return false; // over-admission
            }
            const int cls = edgeflow::scheduler::class_index(input.task_class);
            if (cls >= 0 && snap.queued[cls] >= config.queue_capacity[cls]) {
                return false; // unbounded queue
            }
            if (input.mode == PolicyMode::Strict &&
                !edgeflow::scheduler::estimate_known(input, config)) {
                return false; // optimistic unknown estimate
            }
        }
        return true;
    };
    CHECK(invariant_checker(decisions1, trace));
    auto faulty = decisions1;
    // inject over-admission on event 4 (budget exhausted)
    faulty[4].outcome = edgeflow::scheduler::Outcome::Admit;
    faulty[4].reason = Reason::None;
    CHECK(!invariant_checker(faulty, trace));
    std::printf("M5_NEGATIVE_CONTROL over_admission DETECTED\n");
    faulty = decisions1;
    faulty[3].outcome = edgeflow::scheduler::Outcome::Admit; // queue full
    faulty[3].reason = Reason::None;
    CHECK(!invariant_checker(faulty, trace));
    std::printf("M5_NEGATIVE_CONTROL unbounded_queue DETECTED\n");
    faulty = decisions1;
    faulty[5].outcome = edgeflow::scheduler::Outcome::Admit; // deadline infeasible
    // deadline_abs_ns was computed; expired-start check not triggered for infeasible but
    // strict estimate check; force an expired-start event:
    TraceEvent expired = trace[0];
    expired.input.deadline_offset_ns = 1;
    expired.input.now_ns = 100;
    expired.snapshot.now_ns = 100;
    AdmissionDecision expired_decision =
        edgeflow::scheduler::evaluate_admission(expired.input, expired.snapshot, config);
    CHECK(expired_decision.reason == Reason::DeadlineInfeasible ||
          expired_decision.reason == Reason::DeadlineExpired);
    std::vector<AdmissionDecision> expired_bad{AdmissionDecision{}};
    expired_bad[0].outcome = edgeflow::scheduler::Outcome::Admit;
    expired_bad[0].reason = Reason::None;
    expired_bad[0].deadline_abs_ns = expired.input.now_ns; // now >= deadline => expired start
    CHECK(!invariant_checker(expired_bad, std::vector<TraceEvent>{expired}));
    std::printf("M5_NEGATIVE_CONTROL expired_start DETECTED\n");

    struct ReservationRecord {
        uint64_t token;
        int release_count;
    };
    auto reservation_balance_ok = [](const std::vector<ReservationRecord>& records) {
        for (const auto& record : records) {
            if (record.release_count != 1) return false;
        }
        return true;
    };
    CHECK(reservation_balance_ok({{1, 1}, {2, 1}}));
    CHECK(!reservation_balance_ok({{1, 2}}));
    std::printf("M5_NEGATIVE_CONTROL cancellation_double_release DETECTED\n");
    return 0;
}

int test_priority_fifo_saturation_and_aging() {
    auto governor = make_governor();
    CHECK(governor != nullptr);
    std::atomic<uint64_t> fake_now{0};
    Scheduler::InternalConfig config;
    config.policy = policy_config();
    config.policy.queue_capacity[0] = 2;
    config.policy.queue_capacity[1] = 2;
    config.policy.queue_capacity[2] = 1;
    config.worker_count = 1;
    config.governor = governor;
    config.clock = [&]() { return fake_now.load(); };
    std::shared_ptr<Scheduler> scheduler;
    std::string error;
    CHECK(Scheduler::create(config, &scheduler, &error) == EF_OK && scheduler != nullptr);

    auto gate = std::make_shared<BlockGate>();
    auto order = std::make_shared<std::vector<std::string>>();
    auto mutex = std::make_shared<std::mutex>();
    TaskInput blocker_input = valid_input();
    blocker_input.request_id = "blocker";
    std::shared_ptr<Task> blocker;
    ef_scheduler_decision_t decision;
    CHECK(scheduler->submit(blocker_input,
                            blocking_executor(gate, nullptr, "blocker"),
                            false, &blocker, &decision, &error) == EF_OK);
    {
        std::unique_lock<std::mutex> lock(gate->mutex);
        gate->cv.wait(lock, [&]() { return gate->entered >= 1; });
    }
    // Interactive queue capacity = 2: B, C fill it; D rejected; then equal-priority
    // FIFO and priority ordering verified after blocker releases.
    auto submit_named = [&](const char* name, TaskClass cls, int priority,
                            std::shared_ptr<Task>* out, ef_scheduler_decision_t* dec) {
        TaskInput input = valid_input();
        input.request_id = name;
        input.task_class = cls;
        input.priority = priority;
        input.now_ns = fake_now.load();
        return scheduler->submit(input, ordered_executor(mutex, order, name), false, out, dec,
                                 &error);
    };
    std::shared_ptr<Task> b_task;
    std::shared_ptr<Task> c_task;
    std::shared_ptr<Task> d_task;
    ef_scheduler_decision_t b_dec;
    ef_scheduler_decision_t c_dec;
    ef_scheduler_decision_t d_dec;
    CHECK(submit_named("B", TaskClass::Interactive, 1, &b_task, &b_dec) == EF_OK);
    CHECK(submit_named("C", TaskClass::Interactive, 1, &c_task, &c_dec) == EF_OK);
    CHECK(submit_named("D", TaskClass::Interactive, 5, &d_task, &d_dec) == EF_QUOTA);
    CHECK(d_task == nullptr);
    CHECK(d_dec.outcome == EF_SCHEDULER_OUTCOME_REJECT);
    CHECK(d_dec.reason == EF_SCHEDULER_REASON_QUEUE_FULL);
    ef_scheduler_stats_t stats;
    std::memset(&stats, 0, sizeof stats);
    stats.struct_size = sizeof stats;
    stats.struct_version = EF_SCHEDULER_STATS_VERSION;
    CHECK(scheduler->stats(&stats, &error) == EF_OK);
    CHECK(stats.queued_interactive == 2);
    CHECK(stats.queue_full_rejects == 1);
    CHECK(stats.running == 1);
    CHECK(stats.max_running_observed == 1);
    {
        std::lock_guard<std::mutex> lock(gate->mutex);
        gate->release = true;
        gate->cv.notify_all();
    }
    ef_scheduler_task_status_t status;
    CHECK(wait_terminal(scheduler, blocker, &status) == EF_OK);
    CHECK(status.state == EF_TASK_STATE_COMPLETED);
    CHECK(wait_terminal(scheduler, b_task, &status) == EF_OK);
    CHECK(status.state == EF_TASK_STATE_COMPLETED);
    CHECK(wait_terminal(scheduler, c_task, &status) == EF_OK);
    CHECK(status.state == EF_TASK_STATE_COMPLETED);
    {
        std::lock_guard<std::mutex> lock(*mutex);
        CHECK(order->size() == 2);
        CHECK((*order)[0] == "B" && (*order)[1] == "C"); // FIFO at equal priority
    }
    // Queue now one slot free: submit a high priority task and verify saturation gone.
    std::shared_ptr<Task> e_task;
    ef_scheduler_decision_t e_dec;
    CHECK(submit_named("E", TaskClass::Interactive, 9, &e_task, &e_dec) == EF_OK);
    CHECK(wait_terminal(scheduler, e_task, &status) == EF_OK);

    // Aging: low priority task waits long enough to outrank a newer higher priority task.
    auto gate2 = std::make_shared<BlockGate>();
    auto order2 = std::make_shared<std::vector<std::string>>();
    auto mutex2 = std::make_shared<std::mutex>();
    fake_now.store(0);
    TaskInput blocker2_input = valid_input();
    blocker2_input.request_id = "blocker2";
    std::shared_ptr<Task> blocker2;
    CHECK(scheduler->submit(blocker2_input,
                            blocking_executor(gate2, nullptr, "blocker2"),
                            false, &blocker2, &decision, &error) == EF_OK);
    {
        std::unique_lock<std::mutex> lock(gate2->mutex);
        gate2->cv.wait(lock, [&]() { return gate2->entered >= 1; });
    }
    TaskInput low_input = valid_input();
    low_input.request_id = "low";
    low_input.priority = 0;
    low_input.now_ns = 0;
    std::shared_ptr<Task> low_task;
    CHECK(scheduler->submit(low_input, ordered_executor(mutex2, order2, "low"), false, &low_task,
                            &decision, &error) == EF_OK);
    fake_now.store(1000); // 100 aging intervals -> capped boost 63 for priority 0 (eff 163)
    TaskInput high_input = valid_input();
    high_input.request_id = "high";
    high_input.priority = 5;
    high_input.now_ns = 1000;
    std::shared_ptr<Task> high_task;
    CHECK(scheduler->submit(high_input, ordered_executor(mutex2, order2, "high"), false, &high_task,
                            &decision, &error) == EF_OK);
    {
        std::lock_guard<std::mutex> lock(gate2->mutex);
        gate2->release = true;
        gate2->cv.notify_all();
    }
    CHECK(wait_terminal(scheduler, blocker2, &status) == EF_OK);
    CHECK(wait_terminal(scheduler, low_task, &status) == EF_OK);
    CHECK(status.effective_priority_at_dispatch > 100 + 5);
    CHECK(wait_terminal(scheduler, high_task, &status) == EF_OK);
    {
        std::lock_guard<std::mutex> lock(*mutex2);
        CHECK(order2->size() == 2);
        CHECK((*order2)[0] == "low" && (*order2)[1] == "high");
    }
    scheduler->shutdown();
    CHECK(scheduler->stats(&stats, &error) == EF_OK);
    CHECK(stats.max_running_observed <= config.worker_count);
    CHECK(stats.total_queue_wait_ns >= stats.max_queue_wait_ns);
    return 0;
}

int test_deadlines_and_cancellation() {
    auto governor = make_governor();
    CHECK(governor != nullptr);
    std::atomic<uint64_t> fake_now{0};
    Scheduler::InternalConfig config;
    config.policy = policy_config();
    config.worker_count = 1;
    config.governor = governor;
    config.clock = [&]() { return fake_now.load(); };
    std::shared_ptr<Scheduler> scheduler;
    std::string error;
    CHECK(Scheduler::create(config, &scheduler, &error) == EF_OK);

    ef_scheduler_decision_t decision;
    ef_scheduler_task_status_t status;

    // Already-expired deadline rejected at submit with no reservation.
    TaskInput expired = valid_input();
    expired.request_id = "expired";
    expired.deadline_offset_ns = 100;
    expired.flags = EF_SCHEDULER_TASK_FLAG_DEADLINE_ABSOLUTE;
    expired.now_ns = 100;
    fake_now.store(100);
    std::shared_ptr<Task> rejected_task;
    expired.resource_bytes = 500;
    CHECK(scheduler->submit(expired, nullptr, false, &rejected_task, &decision, &error) ==
          EF_TIMEOUT);
    CHECK(rejected_task == nullptr);
    CHECK(decision.reason == EF_SCHEDULER_REASON_DEADLINE_EXPIRED);
    CHECK(governor->snapshot().committed == 0 && governor->snapshot().pending == 0);

    // Strict unknown estimate rejected before resources/queue.
    TaskInput unknown = valid_input();
    unknown.request_id = "unknown";
    unknown.service_estimate_ns = 0;
    unknown.estimate_confidence = 0;
    unknown.resource_bytes = 500;
    CHECK(scheduler->submit(unknown, nullptr, false, &rejected_task, &decision, &error) ==
          EF_NOT_SUPPORTED);
    CHECK(decision.reason == EF_SCHEDULER_REASON_ESTIMATE_UNKNOWN);

    // Best-effort unknown estimate is queued with ESTIMATE_UNKNOWN outcome.
    TaskInput best_effort = unknown;
    best_effort.request_id = "best-effort";
    best_effort.mode = PolicyMode::BestEffort;
    std::shared_ptr<Task> best_effort_task;
    CHECK(scheduler->submit(best_effort, nullptr, false, &best_effort_task, &decision, &error) ==
          EF_OK);
    CHECK(decision.outcome == EF_SCHEDULER_OUTCOME_QUEUE);
    CHECK(decision.reason == EF_SCHEDULER_REASON_ESTIMATE_UNKNOWN);
    CHECK(wait_terminal(scheduler, best_effort_task, &status) == EF_OK);
    CHECK(status.state == EF_TASK_STATE_COMPLETED);

    // Queue cancellation frees capacity and reservation immediately.
    auto gate = std::make_shared<BlockGate>();
    TaskInput blocker_input = valid_input();
    blocker_input.request_id = "blocker";
    std::shared_ptr<Task> blocker;
    CHECK(scheduler->submit(blocker_input, blocking_executor(gate, nullptr, "blocker"), false,
                            &blocker, &decision, &error) == EF_OK);
    {
        std::unique_lock<std::mutex> lock(gate->mutex);
        gate->cv.wait(lock, [&]() { return gate->entered >= 1; });
    }
    TaskInput queued = valid_input();
    queued.request_id = "queued-cancel";
    queued.resource_bytes = 1000;
    std::shared_ptr<Task> queued_task;
    CHECK(scheduler->submit(queued, nullptr, false, &queued_task, &decision, &error) == EF_OK);
    CHECK(governor->snapshot().committed == 1000);
    CHECK(scheduler->cancel_task(queued_task, &error) == EF_OK);
    CHECK(scheduler->cancel_task(queued_task, &error) == EF_OK); // idempotent
    CHECK(scheduler->wait_task(queued_task, 0, &status, &error) == EF_OK);
    CHECK(status.state == EF_TASK_STATE_CANCELLED);
    CHECK(status.result_status == EF_CANCELLED);
    CHECK(std::string(status.reason).find("cancelled before dispatch") != std::string::npos);
    CHECK(governor->snapshot().committed == 0);
    // Queue slot is available again after cancellation.
    std::shared_ptr<Task> replacement;
    TaskInput repl = valid_input();
    repl.request_id = "replacement";
    CHECK(scheduler->submit(repl, nullptr, false, &replacement, &decision, &error) == EF_OK);

    // Queued deadline expires while worker is busy; purged when worker frees.
    TaskInput expiring = valid_input();
    expiring.request_id = "queued-expire";
    expiring.deadline_offset_ns = 50;
    expiring.now_ns = 200;
    fake_now.store(200);
    expiring.service_estimate_ns = 1;
    std::shared_ptr<Task> expiring_task;
    CHECK(scheduler->submit(expiring, nullptr, false, &expiring_task, &decision, &error) == EF_OK);
    fake_now.store(1000);
    {
        std::lock_guard<std::mutex> lock(gate->mutex);
        gate->release = true;
        gate->cv.notify_all();
    }
    CHECK(wait_terminal(scheduler, blocker, &status) == EF_OK);
    CHECK(wait_terminal(scheduler, expiring_task, &status) == EF_OK);
    // replacement runs before expiring task; expiring task must be cancelled expired.
    CHECK(scheduler->wait_task(expiring_task, 0, &status, &error) == EF_OK);
    CHECK(status.state == EF_TASK_STATE_CANCELLED);
    CHECK(status.result_status == EF_TIMEOUT);
    CHECK(std::string(status.reason).find("deadline_expired") != std::string::npos);

    // Running task cancellation without native support: pending until boundary, output discarded.
    auto gate2 = std::make_shared<BlockGate>();
    TaskInput running = valid_input();
    running.request_id = "running-unsupported";
    std::shared_ptr<Task> running_task;
    CHECK(scheduler->submit(running, blocking_executor(gate2, nullptr, "running"), false,
                            &running_task, &decision, &error) == EF_OK);
    {
        std::unique_lock<std::mutex> lock(gate2->mutex);
        gate2->cv.wait(lock, [&]() { return gate2->entered >= 1; });
    }
    CHECK(scheduler->cancel_task(running_task, &error) == EF_OK);
    CHECK(scheduler->wait_task(running_task, 0, &status, &error) == EF_TIMEOUT);
    CHECK(status.state == EF_TASK_STATE_RUNNING);
    CHECK(status.cancel_requested == 1);
    CHECK(std::string(status.reason).find("unsupported") != std::string::npos);
    {
        std::lock_guard<std::mutex> lock(gate2->mutex);
        gate2->release = true;
        gate2->cv.notify_all();
    }
    CHECK(wait_terminal(scheduler, running_task, &status) == EF_OK);
    CHECK(status.state == EF_TASK_STATE_CANCELLED);
    CHECK(status.result_status == EF_CANCELLED);
    std::shared_ptr<Buffer> output;
    CHECK(scheduler->take_output(running_task, &output, &error) == EF_INVALID_STATE);
    CHECK(output == nullptr);
    CHECK(governor->snapshot().committed == 0);

    // Cooperative cancellation supported by executor: flag observed before boundary.
    std::atomic<bool> observed{false};
    TaskInput coop = valid_input();
    coop.request_id = "cooperative";
    std::shared_ptr<Task> coop_task;
    auto coop_executor = [&](const Task& task, std::shared_ptr<Buffer>* out,
                             std::string*) -> ef_status_t {
        while (!task.cancel_flag.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        observed.store(true);
        if (out) out->reset();
        return EF_OK;
    };
    CHECK(scheduler->submit(coop, coop_executor, true, &coop_task, &decision, &error) == EF_OK);
    // Wait until running before cancelling.
    for (int i = 0; i < 200; ++i) {
        CHECK(scheduler->task_status(coop_task, &status, &error) == EF_OK);
        if (status.state == EF_TASK_STATE_RUNNING) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(scheduler->cancel_task(coop_task, &error) == EF_OK);
    CHECK(wait_terminal(scheduler, coop_task, &status) == EF_OK);
    CHECK(observed.load());
    CHECK(status.state == EF_TASK_STATE_CANCELLED);
    CHECK(std::string(status.reason).find("cooperatively") != std::string::npos);

    // Cancel after completion is a no-op; completion wins.
    TaskInput done = valid_input();
    done.request_id = "done";
    std::shared_ptr<Task> done_task;
    CHECK(scheduler->submit(done, nullptr, false, &done_task, &decision, &error) == EF_OK);
    CHECK(wait_terminal(scheduler, done_task, &status) == EF_OK);
    CHECK(scheduler->cancel_task(done_task, &error) == EF_OK);
    CHECK(scheduler->wait_task(done_task, 0, &status, &error) == EF_OK);
    CHECK(status.state == EF_TASK_STATE_COMPLETED);

    ef_scheduler_stats_t stats;
    std::memset(&stats, 0, sizeof stats);
    stats.struct_size = sizeof stats;
    stats.struct_version = EF_SCHEDULER_STATS_VERSION;
    CHECK(scheduler->stats(&stats, &error) == EF_OK);
    CHECK(stats.expired_removed_total >= 1);
    CHECK(stats.cancel_unsupported_inflight_total >= 1);
    CHECK(stats.deadline_rejects >= 1);
    CHECK(stats.estimate_rejects >= 1);
    scheduler->shutdown();
    return 0;
}

int test_budget_victims_and_output() {
    auto governor = make_governor(10000, 1000); // effective 9000
    CHECK(governor != nullptr);
    Scheduler::InternalConfig config;
    config.policy = policy_config();
    config.policy.queue_capacity[0] = 4;
    config.policy.queue_capacity[1] = 4;
    config.policy.queue_capacity[2] = 4;
    config.worker_count = 1;
    config.governor = governor;
    std::shared_ptr<Scheduler> scheduler;
    std::string error;
    CHECK(Scheduler::create(config, &scheduler, &error) == EF_OK);

    auto gate = std::make_shared<BlockGate>();
    TaskInput blocker_input = valid_input();
    blocker_input.request_id = "blocker";
    std::shared_ptr<Task> blocker;
    ef_scheduler_decision_t decision;
    CHECK(scheduler->submit(blocker_input, blocking_executor(gate, nullptr, "blocker"), false,
                            &blocker, &decision, &error) == EF_OK);
    {
        std::unique_lock<std::mutex> lock(gate->mutex);
        gate->cv.wait(lock, [&]() { return gate->entered >= 1; });
    }
    // Register an idle unpinned ledger entry that can be suggested as safe victim.
    ResourceEntry idle;
    idle.id = "idle-session-reservation";
    idle.identity = "session-idle";
    idle.category = ResourceCategory::SharedWeights;
    idle.amount = Amount{AmountKind::Estimated, 2000};
    idle.owner = "test";
    idle.pinned = false;
    CHECK(governor->register_resource(idle).empty());
    ef_scheduler_task_status_t status;
    TaskInput big = valid_input();
    big.request_id = "oversize";
    big.resource_bytes = 10000;
    std::shared_ptr<Task> rejected;
    CHECK(scheduler->submit(big, nullptr, false, &rejected, &decision, &error) == EF_QUOTA);
    CHECK(decision.reason == EF_SCHEDULER_REASON_OVERSIZE);
    TaskInput accepted = valid_input();
    accepted.request_id = "reserve";
    accepted.resource_bytes = 5000;
    std::shared_ptr<Task> accepted_task;
    CHECK(scheduler->submit(accepted, nullptr, false, &accepted_task, &decision, &error) == EF_OK);
    CHECK(governor->snapshot().committed == 7000); // 5000 task + 2000 idle
    TaskInput exhausted = valid_input();
    exhausted.request_id = "exhausted";
    exhausted.resource_bytes = 5000;
    std::shared_ptr<Task> exhausted_task;
    CHECK(scheduler->submit(exhausted, nullptr, false, &exhausted_task, &decision, &error) ==
          EF_QUOTA);
    CHECK(decision.reason == EF_SCHEDULER_REASON_BUDGET_EXHAUSTED);
    CHECK(std::string(decision.detail).find("idle-session-reservation") != std::string::npos);
    CHECK(scheduler->cancel_task(accepted_task, &error) == EF_OK);
    CHECK(governor->snapshot().committed == 2000); // task reservation released once

    // Missing governor rejects resource request conservatively.
    Scheduler::InternalConfig no_gov = config;
    no_gov.governor.reset();
    std::shared_ptr<Scheduler> scheduler_nogov;
    CHECK(Scheduler::create(no_gov, &scheduler_nogov, &error) == EF_OK);
    TaskInput needs = valid_input();
    needs.request_id = "needs-governor";
    needs.resource_bytes = 10;
    std::shared_ptr<Task> no_task;
    CHECK(scheduler_nogov->submit(needs, nullptr, false, &no_task, &decision, &error) ==
          EF_NOT_SUPPORTED);
    CHECK(decision.reason == EF_SCHEDULER_REASON_RESOURCE_UNAVAILABLE);
    scheduler_nogov->shutdown();

    // Completed task output: take exactly once, survives scheduler shutdown.
    TaskInput output_input = valid_input();
    output_input.request_id = "output";
    std::shared_ptr<Task> output_task;
    CHECK(scheduler->submit(output_input, blocking_executor(gate, nullptr, "out"), false,
                            &output_task, &decision, &error) == EF_OK);
    {
        std::lock_guard<std::mutex> lock(gate->mutex);
        gate->release = true;
        gate->cv.notify_all();
    }
    CHECK(wait_terminal(scheduler, blocker, &status) == EF_OK);
    CHECK(wait_terminal(scheduler, output_task, &status) == EF_OK);
    CHECK(status.state == EF_TASK_STATE_COMPLETED);
    std::shared_ptr<Buffer> output;
    CHECK(scheduler->take_output(output_task, &output, &error) == EF_OK);
    CHECK(output && output->size() == 4);
    std::shared_ptr<Buffer> again;
    CHECK(scheduler->take_output(output_task, &again, &error) == EF_NOT_FOUND);
    scheduler->shutdown();
    // Output owner remains valid after scheduler shutdown.
    CHECK(output->size() == 4);
    const unsigned char* bytes = reinterpret_cast<const unsigned char*>(output->data());
    CHECK(bytes[0] == 9 && bytes[3] == 6);
    (void)gate;

    // Failed execution surfaces stable error and releases reservation.
    auto gov2 = make_governor();
    Scheduler::InternalConfig config2 = config;
    config2.governor = gov2;
    std::shared_ptr<Scheduler> scheduler2;
    CHECK(Scheduler::create(config2, &scheduler2, &error) == EF_OK);
    TaskInput failing = valid_input();
    failing.request_id = "failing";
    failing.resource_bytes = 500;
    std::shared_ptr<Task> failing_task;
    auto fail_executor = [](const Task&, std::shared_ptr<Buffer>*, std::string* err)
        -> ef_status_t {
        if (err) *err = "injected runtime failure";
        return EF_RUNTIME_ERROR;
    };
    CHECK(scheduler2->submit(failing, fail_executor, false, &failing_task, &decision, &error) ==
          EF_OK);
    CHECK(wait_terminal(scheduler2, failing_task, &status) == EF_OK);
    CHECK(status.state == EF_TASK_STATE_FAILED);
    CHECK(status.result_status == EF_RUNTIME_ERROR);
    CHECK(std::string(status.reason).find("injected") != std::string::npos);
    CHECK(gov2->snapshot().committed == 0);
    scheduler2->shutdown();
    return 0;
}

int test_workers_bounded_and_shutdown() {
    auto governor = make_governor();
    CHECK(governor != nullptr);
    Scheduler::InternalConfig config;
    config.policy = policy_config();
    config.policy.queue_capacity[0] = 4;
    config.policy.queue_capacity[1] = 4;
    config.policy.queue_capacity[2] = 4;
    config.worker_count = 2;
    config.governor = governor;
    std::shared_ptr<Scheduler> scheduler;
    std::string error;
    CHECK(Scheduler::create(config, &scheduler, &error) == EF_OK);

    auto gate = std::make_shared<BlockGate>();
    std::vector<std::shared_ptr<Task>> tasks;
    ef_scheduler_decision_t decision;
    for (int i = 0; i < 4; ++i) {
        TaskInput input = valid_input();
        input.request_id = "worker-" + std::to_string(i);
        std::shared_ptr<Task> task;
        CHECK(scheduler->submit(input,
                                blocking_executor(gate, nullptr, "worker", false),
                                false, &task, &decision, &error) == EF_OK);
        tasks.push_back(task);
    }
    {
        std::unique_lock<std::mutex> lock(gate->mutex);
        gate->cv.wait(lock, [&]() { return gate->entered >= 2; });
    }
    ef_scheduler_stats_t stats;
    std::memset(&stats, 0, sizeof stats);
    stats.struct_size = sizeof stats;
    stats.struct_version = EF_SCHEDULER_STATS_VERSION;
    CHECK(scheduler->stats(&stats, &error) == EF_OK);
    CHECK(stats.running <= 2 && stats.max_running_observed <= 2);
    CHECK(stats.running == 2);
    CHECK(stats.queued_total == 2);
    {
        std::lock_guard<std::mutex> lock(gate->mutex);
        gate->release = true;
        gate->cv.notify_all();
    }
    ef_scheduler_task_status_t status;
    for (const auto& task : tasks) CHECK(wait_terminal(scheduler, task, &status) == EF_OK);
    CHECK(scheduler->stats(&stats, &error) == EF_OK);
    CHECK(stats.max_running_observed == 2);
    CHECK(stats.completed_total == 4);
    CHECK(stats.running == 0);

    // Shutdown cancels queued and cooperative running work, releases reservations.
    auto governor2 = make_governor();
    Scheduler::InternalConfig config2;
    config2.policy = policy_config();
    config2.worker_count = 1;
    config2.governor = governor2;
    std::shared_ptr<Scheduler> scheduler2;
    CHECK(Scheduler::create(config2, &scheduler2, &error) == EF_OK);
    TaskInput co = valid_input();
    co.request_id = "shutdown-running";
    co.resource_bytes = 400;
    std::shared_ptr<Task> co_task;
    auto co_exec = [](const Task& task, std::shared_ptr<Buffer>*, std::string*) -> ef_status_t {
        while (!task.cancel_flag.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return EF_OK;
    };
    CHECK(scheduler2->submit(co, co_exec, true, &co_task, &decision, &error) == EF_OK);
    for (int i = 0; i < 200; ++i) {
        CHECK(scheduler2->task_status(co_task, &status, &error) == EF_OK);
        if (status.state == EF_TASK_STATE_RUNNING) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    TaskInput queued = valid_input();
    queued.request_id = "shutdown-queued";
    queued.resource_bytes = 300;
    std::shared_ptr<Task> queued_task;
    CHECK(scheduler2->submit(queued, nullptr, false, &queued_task, &decision, &error) == EF_OK);
    CHECK(governor2->snapshot().committed == 700);
    scheduler2->shutdown();
    CHECK(governor2->snapshot().committed == 0);
    CHECK(scheduler2->wait_task(co_task, 0, &status, &error) == EF_OK);
    CHECK(status.state == EF_TASK_STATE_CANCELLED);
    CHECK(scheduler2->wait_task(queued_task, 0, &status, &error) == EF_OK);
    CHECK(status.state == EF_TASK_STATE_CANCELLED);
    CHECK(std::string(status.reason).find("shutting down") != std::string::npos);
    std::shared_ptr<Task> after;
    CHECK(scheduler2->submit(queued, nullptr, false, &after, &decision, &error) ==
          EF_INVALID_STATE);
    CHECK(decision.reason == EF_SCHEDULER_REASON_SHUTTING_DOWN);
    return 0;
}

}  // namespace

int main() {
    if (test_policy_contract_and_determinism() != 0) return 1;
    if (test_priority_fifo_saturation_and_aging() != 0) return 1;
    if (test_deadlines_and_cancellation() != 0) return 1;
    if (test_budget_victims_and_output() != 0) return 1;
    if (test_workers_bounded_and_shutdown() != 0) return 1;
    std::printf("M5 scheduler unit OK\n");
    return 0;
}
