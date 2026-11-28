#include "profiles.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <stdexcept>
#include <thread>
#include <vector>

namespace cpufreq {

const std::array<Profile, 5> profiles{{
    {"max-battery", "Max Battery", "Hold the lowest CPU frequency", {"powersave", 600000, 600000}},
    {"eco", "Eco", "Scale gradually with a lower ceiling", {"conservative", 600000, 800000}},
    {"balanced", "Balanced", "Scale on demand across the full range", {"ondemand", 600000, 1000000}},
    {"power", "Power", "Raise the minimum for faster response", {"ondemand", 800000, 1000000}},
    {"performance", "Performance", "Request the highest supported speed", {"performance", 1000000, 1000000}}
}};

bool operator==(const Limits& a, const Limits& b) {
    return a.governor == b.governor && a.min_khz == b.min_khz && a.max_khz == b.max_khz;
}

const Profile* find_profile(std::string_view id) {
    for (const auto& p : profiles) if (id == p.id) return &p;
    return nullptr;
}

const Profile* identify(const Limits& limits) {
    for (const auto& p : profiles) if (limits == p.limits) return &p;
    return nullptr;
}

const Profile* parse_request(int argc, const char* const argv[]) {
    return argc == 2 ? find_profile(argv[1]) : nullptr;
}

bool supports(const Policy& policy, const Limits& limits) {
    return limits.min_khz <= limits.max_khz && policy.frequencies.count(limits.min_khz) &&
           policy.frequencies.count(limits.max_khz) && policy.governors.count(limits.governor);
}

void validate(const Policy& policy) {
    static const std::set<int> cpus{0, 1, 2, 3};
    static const std::set<int> verified{600000, 700000, 800000, 900000, 1000000};
    if (!policy.cm0 || policy.driver != "cpufreq-dt" || policy.related_cpus != cpus)
        throw std::runtime_error("Unsupported CPU policy");
    static const std::set<std::string> governors{"conservative", "ondemand", "userspace", "powersave",
                                                  "performance", "schedutil"};
    if (!governors.count(policy.current.governor) ||
        !std::includes(verified.begin(), verified.end(), policy.frequencies.begin(), policy.frequencies.end()) ||
        !supports(policy, policy.current))
        throw std::runtime_error("Inconsistent CPU policy");
}

namespace {
enum class Compensation { None, Attempted, Acknowledged };

struct Mutation {
    Attribute field;
    Limits before;
    Limits after;
    bool forward_observed = false;
    Compensation compensation = Compensation::None;
};

std::string pending_compensations(const std::vector<Mutation>& journal) {
    std::string details;
    for (const auto& step : journal) {
        if (step.compensation == Compensation::Acknowledged) continue;
        const char* name = step.field == Attribute::Min ? "min" :
                           step.field == Attribute::Max ? "max" : "governor";
        details += std::string("; ") + name + (step.compensation == Compensation::Attempted ?
                   " compensation unacknowledged" : " compensation outstanding");
    }
    return details;
}

class PolicyChanged : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

Limits observe(Writer& backend, const Policy& original) {
    const auto policy = backend.read();
    validate(policy);
    if (policy.cm0 != original.cm0 || policy.driver != original.driver ||
        policy.related_cpus != original.related_cpus || policy.governors != original.governors ||
        policy.frequencies != original.frequencies)
        throw PolicyChanged("CPU policy capabilities changed");
    return policy.current;
}

// A store changes one field. An unrelated triple cannot be explained by delayed
// visibility of that store. Do not overwrite it by racing another policy writer.
Limits observe_step(Writer& backend, const Policy& original, const Mutation& step) {
    auto current = observe(backend, original);
    if (!(current == step.before) && !(current == step.after))
        throw PolicyChanged("Unexpected effective policy (concurrent writer or constraint)");
    return current;
}

void await_effective(Writer& backend, const Policy& original, const Mutation& step,
                     const Limits& expected) {
    using namespace std::chrono;
    const auto deadline = steady_clock::now() + milliseconds(250);
    for (;;) {
        const auto current = observe_step(backend, original, step);
        const auto now = steady_clock::now();
        if (now <= deadline && current == expected) return;
        if (now >= deadline) throw std::runtime_error("Effective CPU readback mismatch (timeout)");
        std::this_thread::sleep_until(std::min(deadline, now + milliseconds(10)));
    }
}

Result rollback(Writer& backend, const Policy& original, std::vector<Mutation>& journal,
                const std::string& failure) {
    bool unwitnessed_limit = false;
    std::optional<std::string> governor_error;
    std::string remaining_governor = original.current.governor;
    try {
        // Reversing the attempted prefix undoes a potentially pending narrowing
        // before undoing the expansion that made it safe. A failed compensation
        // leaves its request unknown: stop before a dependent narrowing.
        for (auto it = journal.rbegin(); it != journal.rend(); ++it) {
            auto step = *it;
            if (step.field != Attribute::Governor) {
                step.before.governor = remaining_governor;
                step.after.governor = remaining_governor;
            }
            const auto observed = observe_step(backend, original, step);
            if (step.forward_observed && observed == step.before)
                throw PolicyChanged("Previously verified field changed before compensation");
            if (step.field != Attribute::Governor && observed == step.before)
                unwitnessed_limit = true;
            // Even a failed/short store or close may have installed a request.
            // A stale effective value must never suppress its compensating store.
            it->compensation = Compensation::Attempted;
            try {
                backend.write(step.field, step.before);
                it->compensation = Compensation::Acknowledged;
            } catch (const std::exception& error) {
                if (step.field != Attribute::Governor) throw;
                // Limits can still be restored independently of a failed governor
                // store if its observed value remains one of the two known values.
                governor_error = error.what();
                remaining_governor = observe_step(backend, original, step).governor;
                continue;
            }
            await_effective(backend, original, step, step.before);
        }
        const auto final = observe(backend, original);
        if (governor_error)
            throw std::runtime_error("Governor compensation failed: " + *governor_error);
        if (!(final == original.current))
            throw PolicyChanged("Final effective policy changed");
        if (unwitnessed_limit)
            throw std::runtime_error("Compensation acknowledged; original limits observed, "
                                     "but pending or masked update cannot be excluded");
        return {Outcome::Restored, failure + "; compensated; original effective policy observed"};
    } catch (const std::exception& e) {
        return {Outcome::RollbackIncomplete, failure + "; ROLLBACK INCOMPLETE OR UNVERIFIED: " + e.what() +
                pending_compensations(journal)};
    }
}
} // namespace

Result apply(Writer& backend, std::string_view profile_id) {
    const auto* target = find_profile(profile_id);
    if (!target) return {Outcome::Rejected, "Unknown profile"};
    Policy original;
    std::vector<Mutation> journal;
    try {
        original = backend.read();
        validate(original);
        if (original.current.governor == "userspace")
            return {Outcome::Rejected, "Cannot restore userspace governor setpoint"};
        if (!supports(original, target->limits)) return {Outcome::Rejected, "Profile unavailable"};
        if (original.current == target->limits)
            return {Outcome::AlreadyActive, "Already active (effective policy observed)"};

        journal.reserve(3);
        auto expected = original.current;
        const bool expand_max = target->limits.max_khz > expected.max_khz;
        const Attribute first = expand_max ? Attribute::Max : Attribute::Min;
        const Attribute second = expand_max ? Attribute::Min : Attribute::Max;
        for (auto field : {first, second, Attribute::Governor}) {
            auto next = expected;
            switch (field) {
                case Attribute::Min: next.min_khz = target->limits.min_khz; break;
                case Attribute::Max: next.max_khz = target->limits.max_khz; break;
                case Attribute::Governor: next.governor = target->limits.governor; break;
            }
            if (next == expected) continue;
            if (!supports(original, next) || !(observe(backend, original) == expected))
                throw PolicyChanged("Effective policy changed before store");
            journal.push_back({field, expected, next});
            backend.write(field, next);
            await_effective(backend, original, journal.back(), next);
            journal.back().forward_observed = true;
            expected = next;
        }
        return {Outcome::Applied, "Profile applied (effective policy observed)"};
    } catch (const PolicyChanged& conflict) {
        if (journal.empty()) return {Outcome::Rejected, conflict.what()};
        return {Outcome::RollbackIncomplete, std::string(conflict.what()) +
                "; ROLLBACK INCOMPLETE: stopped to preserve external changes" + pending_compensations(journal)};
    } catch (const std::exception& e) {
        if (journal.empty()) return {Outcome::Rejected, e.what()};
        return rollback(backend, original, journal, e.what());
    }
}

} // namespace cpufreq
