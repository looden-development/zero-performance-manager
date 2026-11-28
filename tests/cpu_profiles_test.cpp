#include "mock_policy.h"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace {
using namespace cpufreq;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

class FaultPolicy : public MockPolicy {
public:
    Policy& policy() { return state_; }
    void initial(const Limits& limits) { state_.current = requested_ = limits; }
    const Limits& requested() const { return requested_; }
    std::vector<Attribute> stores;
    std::vector<Limits> observations_at_store;
    std::vector<int> fail_writes;
    int delay_reads = 0;
    int remaining_reads = 0;
    int external_read = 0;
    int max_cap = 1000000;

    void publish() {
        state_.current = requested_;
        state_.current.max_khz = std::min(requested_.max_khz, max_cap);
        state_.current.min_khz = std::min(requested_.min_khz, state_.current.max_khz);
    }
    int ignore_write = 0;
    int fail_after_write = 0;
    int fail_read = 0;
    int reads = 0;
    int writes = 0;

    Policy read() override {
        if (++reads == fail_read) throw std::runtime_error("Read failed");
        if (remaining_reads && --remaining_reads == 0) publish();
        if (reads == external_read) {
            requested_.governor = "schedutil";
            publish();
        }
        return MockPolicy::read();
    }
    void write(Attribute field, const Limits& value) override {
        ++writes;
        stores.push_back(field);
        observations_at_store.push_back(state_.current);
        if (std::find(fail_writes.begin(), fail_writes.end(), writes) != fail_writes.end())
            throw std::system_error(std::make_error_code(std::errc::permission_denied));
        if (writes != ignore_write) {
            const auto previously_visible = state_.current;
            MockPolicy::write(field, value); // checks ordering on the requests, including pending ones
            remaining_reads = delay_reads;
            if (remaining_reads) state_.current = previously_visible;
            else publish();
        }
        if (writes == fail_after_write) throw std::runtime_error("Close failed");
    }
};

void transitions() {
    const std::array<Limits, 5> expected{{
        {"powersave", 600000, 600000}, {"conservative", 600000, 800000}, {"ondemand", 600000, 1000000},
        {"ondemand", 800000, 1000000}, {"performance", 1000000, 1000000}
    }};
    for (size_t i = 0; i < profiles.size(); ++i) {
        check(identify(expected[i]) == &profiles[i], "Incorrect profile definition");
        for (const auto& to : profiles) {
            FaultPolicy backend;
            backend.initial(expected[i]);
            const bool same = expected[i] == to.limits;
            auto result = apply(backend, to.id);
            check(result.outcome == (same ? Outcome::AlreadyActive : Outcome::Applied), "Transition failed");
            check(backend.read().current == to.limits, "Unexpected final limits");
            const int required = (expected[i].min_khz != to.limits.min_khz) +
                                 (expected[i].max_khz != to.limits.max_khz) +
                                 (expected[i].governor != to.limits.governor);
            check(backend.writes == required, "Redundant or missing write");
        }
    }
}

void capabilities() {
    FaultPolicy backend;
    const auto expect_rejection = [&](const char* id) {
        check(apply(backend, id).outcome == Outcome::Rejected && backend.writes == 0, "Fail-closed check");
    };
    backend.policy().governors.erase("performance");
    expect_rejection("performance");
    backend.policy().frequencies.erase(800000);
    expect_rejection("eco");
    expect_rejection("power");
    check(apply(backend, "balanced").outcome == Outcome::AlreadyActive, "Available profile disabled");
    backend.policy().current = {"schedutil", 600000, 900000};
    check(!identify(backend.policy().current), "Custom governor misidentified");
    backend.policy().current = {"ondemand", 600000, 900000};
    check(!identify(backend.policy().current), "Custom limits misidentified");
    const auto valid = backend.policy();
    backend.policy().current.governor = "userspace";
    expect_rejection("balanced");
    backend.policy() = valid;
    backend.policy().current.min_khz = 1000000;
    expect_rejection("balanced");
    backend.policy() = valid;
    backend.policy().related_cpus.erase(3);
    expect_rejection("balanced");
    backend.policy() = valid;
    backend.policy().driver = "other";
    expect_rejection("balanced");
    backend.policy() = valid;
    backend.policy().cm0 = false;
    expect_rejection("balanced");
    backend.policy() = valid;
    backend.policy().frequencies.insert(1100000);
    expect_rejection("balanced");
}

void failures() {
    const Limits custom{"schedutil", 600000, 900000};
    for (int step : {1, 2, 3}) {
        FaultPolicy b;
        b.initial(custom);
        b.fail_writes = {step};
        auto result = apply(b, "performance");
        const auto expected = step == 3 ? Outcome::Restored : Outcome::RollbackIncomplete;
        check(result.outcome == expected && b.read().current == custom && b.requested() == custom,
              "Wrong rollback scope after denied store");
        check(result.message.find("Permission denied") != std::string::npos, "Permission error missing");
    }
    for (int step : {1, 2, 3}) {
        FaultPolicy b;
        b.initial(custom);
        b.ignore_write = step;
        auto result = apply(b, "performance");
        const auto expected = step == 3 ? Outcome::Restored : Outcome::RollbackIncomplete;
        check(result.outcome == expected && b.read().current == custom &&
              result.message.find("mismatch") != std::string::npos, "Readback mismatch undetected");
    }
    FaultPolicy b;
    b.initial(custom);
    b.fail_after_write = 2;
    check(apply(b, "performance").outcome == Outcome::Restored && b.read().current == custom,
          "Failed store with side effects");
    FaultPolicy bad;
    bad.initial(custom);
    bad.fail_writes = {2, 3};
    check(apply(bad, "performance").outcome == Outcome::RollbackIncomplete &&
          !(bad.read().current == custom), "Incomplete rollback was hidden");
    FaultPolicy stuck;
    stuck.initial(custom);
    stuck.fail_after_write = 2;
    stuck.ignore_write = 3;
    const auto timeout = apply(stuck, "performance");
    check(timeout.outcome == Outcome::RollbackIncomplete && stuck.writes == 3 &&
          timeout.message.find("timeout") != std::string::npos, "Narrowing after compensation timeout");
    FaultPolicy governor;
    governor.initial(custom);
    governor.fail_after_write = 3;
    governor.fail_writes = {4};
    check(apply(governor, "performance").outcome == Outcome::RollbackIncomplete &&
          governor.writes == 6 && governor.read().current == Limits{"performance", 600000, 900000},
          "Failed governor compensation blocked independent frequency restoration");
    FaultPolicy unreadable;
    unreadable.initial(custom);
    unreadable.fail_read = 3; // first read after the first store
    check(apply(unreadable, "performance").outcome == Outcome::Restored &&
          unreadable.read().current == custom, "Read failure after write");
}

void asynchronous_limits() {
    for (const auto* from : {find_profile("max-battery"), find_profile("performance")}) {
        const auto* to = from == find_profile("performance") ? find_profile("max-battery") : find_profile("performance");
        FaultPolicy b;
        b.initial(from->limits);
        b.delay_reads = 3;
        check(apply(b, to->id).outcome == Outcome::Applied && b.read().current == to->limits,
              "Delayed fixed-frequency transition failed");

        FaultPolicy stale;
        stale.initial(from->limits);
        stale.delay_reads = 4;
        stale.fail_after_write = 2;
        check(apply(stale, to->id).outcome == Outcome::RollbackIncomplete,
              "Stale rollback reported as verified");
        const auto expand = from->limits.max_khz < to->limits.max_khz ? Attribute::Max : Attribute::Min;
        const auto narrow = expand == Attribute::Max ? Attribute::Min : Attribute::Max;
        check(stale.stores == std::vector<Attribute>{expand, narrow, narrow, expand},
              "Rollback skipped a pending request or reversed the wrong limit first");
        check(stale.observations_at_store[2] == stale.observations_at_store[1],
              "Expected old effective value at compensation");
        for (int tick = 0; tick < 10; ++tick) stale.read();
        check(stale.requested() == from->limits && stale.read().current == from->limits,
              "A delayed request survived successful compensation");
    }

    FaultPolicy denied;
    const auto baseline = denied.policy().current;
    denied.delay_reads = 8;
    denied.fail_after_write = 1;
    denied.fail_writes = {2};
    check(apply(denied, "power").outcome == Outcome::RollbackIncomplete &&
          denied.policy().current == baseline && denied.writes == 2,
          "Failed compensation hidden by stale effective match");
    for (int tick = 0; tick < 10; ++tick) denied.read();
    check(denied.read().current == find_profile("power")->limits,
          "Failed to model pending mutation surfacing after return");
}

void constraints() {
    FaultPolicy masked;
    masked.initial({"conservative", 600000, 1000000});
    masked.max_cap = 800000;
    masked.publish();
    check(apply(masked, "eco").outcome == Outcome::AlreadyActive &&
          masked.writes == 0 && masked.requested().max_khz == 1000000, "Hidden request changed on no-op");
    const auto start = std::chrono::steady_clock::now();
    const auto result = apply(masked, "balanced");
    check(result.outcome == Outcome::RollbackIncomplete && result.message.find("timeout") != std::string::npos &&
          std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(200),
          "Masked effective limit did not time out");
    check(masked.stores == std::vector<Attribute>{Attribute::Max, Attribute::Max} &&
          masked.requested().max_khz == 800000, "Compensation must request the captured effective limit");
    masked.max_cap = 1000000;
    masked.publish();
    check(masked.read().current == find_profile("eco")->limits, "Masked forward request leaked");

    for (int read : {2, 3, 4}) {
        FaultPolicy external;
        external.external_read = read;
        if (read == 4) external.fail_read = 3; // concurrent change first seen during rollback
        auto r = apply(external, "performance");
        check(r.outcome == (read == 2 ? Outcome::Rejected : Outcome::RollbackIncomplete) &&
              external.writes == (read == 2 ? 0 : 1) && external.requested().governor == "schedutil",
              "External change went undetected or was overwritten");
    }
}

void arguments() {
    for (const auto& p : profiles) {
        const char* argv[] = {"helper", p.id, "/tmp/another-policy"};
        check(parse_request(2, argv) == &p, "Missing valid CLI");
        check(!parse_request(1, argv) && !parse_request(3, argv), "Invalid argc accepted");
    }
    for (const auto id : {"", "powersave", "1200000", "/tmp/policy0", "eco balanced", "--root", "Eco"}) {
        const char* argv[] = {"helper", id};
        check(!parse_request(2, argv), "Invalid ID accepted");
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        const std::string_view test = argv[1];
        if (test == "transitions") transitions();
        else if (test == "capabilities") capabilities();
        else if (test == "failures") failures();
        else if (test == "async_limits") asynchronous_limits();
        else if (test == "constraints") constraints();
        else if (test == "arguments") arguments();
        else return 2;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
