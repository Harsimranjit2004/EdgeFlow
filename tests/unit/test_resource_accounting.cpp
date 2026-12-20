// W5-A01 — resource accounting tests (ADR-0009 D3–D6).
//
// Hand-checkable 100-unit fixtures: categories, tri-state amounts, shared-weight
// dedupe, exactly-once release and snapshots. No OS memory is touched.
#include "resource/accounting.h"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace edgeflow::resource;

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

void expect_ok(const std::string& error, const char* what) {
    if (!error.empty()) throw std::runtime_error(std::string(what) + ": " + error);
}

void expect_error(const std::string& error, const std::string& prefix, const char* what) {
    if (error.empty()) throw std::runtime_error(std::string(what) + ": expected an error");
    if (error.rfind(prefix, 0) != 0) {
        throw std::runtime_error(std::string(what) + ": expected error starting \"" + prefix +
                                 "\", got \"" + error + "\"");
    }
}

void expect_contains(const std::string& text, const std::string& needle, const char* what) {
    if (text.find(needle) == std::string::npos) {
        throw std::runtime_error(std::string(what) + ": \"" + needle + "\" not found in:\n" + text);
    }
}

ResourceEntry entry(const std::string& id, ResourceCategory category, AmountKind kind,
                    std::uint64_t bytes, const std::string& owner,
                    const std::string& sharing_key = "") {
    ResourceEntry value;
    value.id = id;
    value.identity = owner;
    value.category = category;
    value.amount = Amount{kind, bytes};
    value.owner = owner;
    value.sharing_key = sharing_key;
    return value;
}

const CategoryTotals& totals_for(const AccountingSnapshot& snapshot, ResourceCategory category) {
    return snapshot.by_category[static_cast<std::size_t>(category)];
}

void test_first_allocation() {
    ResourceLedger ledger;
    expect_ok(ledger.register_resource(entry("buf-1", ResourceCategory::EdgeflowBuffer,
                                             AmountKind::Exact, 100, "session-a")),
              "first registration");

    const AccountingSnapshot snapshot = ledger.snapshot();
    check(snapshot.committed == 100, "committed bytes");
    check(snapshot.pending == 0, "pending must be zero in the ledger");
    check(snapshot.unknown_bytes == 0, "unknown bytes");
    check(snapshot.active_resources == 1, "active resources");
    check(totals_for(snapshot, ResourceCategory::EdgeflowBuffer).exact == 100, "category exact");
    check(totals_for(snapshot, ResourceCategory::SharedWeights).total() == 0, "other category");
    check(ledger.contains("buf-1"), "contains");
}

void test_invalid_registrations() {
    ResourceLedger ledger;
    expect_error(ledger.register_resource(entry("", ResourceCategory::EdgeflowBuffer,
                                                AmountKind::Exact, 100, "session-a")),
                 "id:", "empty id");
    expect_error(ledger.register_resource(entry("buf-1", ResourceCategory::EdgeflowBuffer,
                                                AmountKind::Exact, 100, "")),
                 "owner:", "empty owner");
    expect_error(ledger.register_resource(entry("buf-2", ResourceCategory::Unobservable,
                                                AmountKind::Unknown, 0, "session-a")),
                 "amount:", "unknown amount without a bound");
    expect_error(ledger.register_resource(entry("buf-3", ResourceCategory::EdgeflowBuffer,
                                                AmountKind::Exact, 0, "session-a")),
                 "amount:", "zero bytes");
    check(ledger.snapshot().committed == 0, "failed registrations changed accounting");

    expect_ok(ledger.register_resource(entry("buf-1", ResourceCategory::EdgeflowBuffer,
                                             AmountKind::Exact, 100, "session-a")),
              "first registration");
    expect_error(ledger.register_resource(entry("buf-1", ResourceCategory::EdgeflowBuffer,
                                                AmountKind::Exact, 50, "session-b")),
                 "id:", "duplicate id");
    check(ledger.snapshot().committed == 100, "duplicate id changed accounting");
}

void test_shared_weights_counted_once() {
    ResourceLedger ledger;
    expect_ok(ledger.register_resource(entry("w-a", ResourceCategory::SharedWeights,
                                             AmountKind::Exact, 1000, "session-a",
                                             "tinycnn@b1b35f77")),
              "first shared registration");
    check(ledger.snapshot().committed == 1000, "first session shared weight");

    expect_ok(ledger.register_resource(entry("w-b", ResourceCategory::SharedWeights,
                                             AmountKind::Exact, 1000, "session-b",
                                             "tinycnn@b1b35f77")),
              "second shared registration");
    check(ledger.snapshot().committed == 1000,
          "the same sharing key must be counted once across sessions");
    check(ledger.snapshot().active_resources == 2, "both registrations are active");
    check(ledger.counted_entries().size() == 1, "one counted representative");

    // Each session also counts its private workspace separately.
    expect_ok(ledger.register_resource(entry("ws-a", ResourceCategory::SessionPrivateState,
                                             AmountKind::Exact, 100, "session-a")),
              "session-a workspace");
    expect_ok(ledger.register_resource(entry("ws-b", ResourceCategory::SessionPrivateState,
                                             AmountKind::Exact, 100, "session-b")),
              "session-b workspace");
    check(ledger.snapshot().committed == 1200, "shared + two private workspaces");

    // Releasing the first registration keeps the shared bytes counted (the
    // second registration is promoted and still owns the blob).
    expect_ok(ledger.release_resource("w-a"), "release shared registration a");
    check(ledger.snapshot().committed == 1200, "shared weight must stay counted");
    check(ledger.snapshot().active_resources == 3, "active resources after release");

    // Releasing the last registration of the key releases the shared bytes.
    expect_ok(ledger.release_resource("w-b"), "release shared registration b");
    check(ledger.snapshot().committed == 200, "shared bytes released with the last owner");
}

void test_distinct_versions_counted_separately() {
    ResourceLedger ledger;
    expect_ok(ledger.register_resource(entry("w-1", ResourceCategory::SharedWeights,
                                             AmountKind::Exact, 1000, "session-a", "tinycnn@v1")),
              "version 1");
    expect_ok(ledger.register_resource(entry("w-2", ResourceCategory::SharedWeights,
                                             AmountKind::Exact, 1000, "session-a", "tinycnn@v2")),
              "version 2");
    check(ledger.snapshot().committed == 2000, "distinct versions must be counted separately");
}

void test_missing_sharing_key_never_assumed_shared() {
    ResourceLedger ledger;
    expect_ok(ledger.register_resource(entry("w-1", ResourceCategory::SharedWeights,
                                             AmountKind::Exact, 100, "session-a")),
              "first keyless weight");
    expect_ok(ledger.register_resource(entry("w-2", ResourceCategory::SharedWeights,
                                             AmountKind::Exact, 100, "session-b")),
              "second keyless weight");
    check(ledger.snapshot().committed == 200,
          "a missing sharing key must be counted conservatively per registration");
}

void test_amount_kinds_stay_distinct() {
    ResourceLedger ledger;
    expect_ok(ledger.register_resource(entry("e-1", ResourceCategory::EdgeflowBuffer,
                                             AmountKind::Exact, 100, "session-a")),
              "exact");
    expect_ok(ledger.register_resource(entry("s-1", ResourceCategory::SessionPrivateState,
                                             AmountKind::Estimated, 50, "session-a")),
              "estimated");
    expect_ok(ledger.register_resource(entry("u-1", ResourceCategory::Unobservable,
                                             AmountKind::Unknown, 30, "session-a")),
              "unknown");

    const AccountingSnapshot snapshot = ledger.snapshot();
    check(snapshot.committed == 180, "committed total");
    check(snapshot.unknown_bytes == 30, "unknown bytes must not be zero");

    check(totals_for(snapshot, ResourceCategory::EdgeflowBuffer).exact == 100, "exact bucket");
    check(totals_for(snapshot, ResourceCategory::EdgeflowBuffer).estimated == 0, "no merge");
    check(totals_for(snapshot, ResourceCategory::SessionPrivateState).estimated == 50,
          "estimated bucket");
    check(totals_for(snapshot, ResourceCategory::Unobservable).unknown == 30, "unknown bucket");

    const std::string text = describe(snapshot);
    expect_contains(text, "committed: 180", "describe committed");
    expect_contains(text, "unknown: 30", "describe unknown");
    expect_contains(text, "edgeflow_buffer: exact 100, estimated 0, unknown 0", "describe category");
    expect_contains(text, "unobservable: exact 0, estimated 0, unknown 30", "describe unknown cat");
}

void test_release_and_duplicate_release() {
    ResourceLedger ledger;
    expect_ok(ledger.register_resource(entry("buf-1", ResourceCategory::EdgeflowBuffer,
                                             AmountKind::Exact, 100, "session-a")),
              "register");
    expect_ok(ledger.release_resource("buf-1"), "release");
    check(ledger.snapshot().committed == 0, "release must reduce committed bytes");
    check(ledger.snapshot().active_resources == 0, "release must reduce active resources");

    expect_error(ledger.release_resource("buf-1"), "id:", "duplicate release");
    expect_error(ledger.release_resource("missing"), "id:", "unknown release");
    check(ledger.snapshot().committed == 0, "failed release changed accounting");
}

void test_pin_and_touch() {
    ResourceLedger ledger;
    expect_ok(ledger.register_resource(entry("buf-1", ResourceCategory::EdgeflowBuffer,
                                             AmountKind::Exact, 100, "session-a")),
              "register");
    check(ledger.set_pinned("buf-1", true), "set_pinned returns true for a known id");
    check(!ledger.set_pinned("missing", true), "set_pinned returns false for an unknown id");

    const std::vector<ResourceEntry> entries = ledger.counted_entries();
    check(entries.size() == 1 && entries[0].pinned, "pinned flag must be visible in entries");

    check(ledger.touch("buf-1", 42), "touch returns true for a known id");
    check(!ledger.touch("missing", 42), "touch returns false for an unknown id");
    check(ledger.counted_entries()[0].last_used_tick == 42, "touch must update last_used_tick");
}

}  // namespace

int main() {
    try {
        test_first_allocation();
        test_invalid_registrations();
        test_shared_weights_counted_once();
        test_distinct_versions_counted_separately();
        test_missing_sharing_key_never_assumed_shared();
        test_amount_kinds_stay_distinct();
        test_release_and_duplicate_release();
        test_pin_and_touch();

        std::cout << "Resource accounting test passed: categories, tri-state amounts, shared-weight "
                     "dedupe, exactly-once release, snapshots\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
