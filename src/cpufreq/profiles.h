#pragma once

#include <array>
#include <set>
#include <string>
#include <string_view>

namespace cpufreq {

struct Limits {
    std::string governor;
    int min_khz;
    int max_khz;
};
bool operator==(const Limits& a, const Limits& b);

struct Profile {
    const char* id;
    const char* name;
    const char* description;
    Limits limits;
};
extern const std::array<Profile, 5> profiles;
const Profile* find_profile(std::string_view id);
const Profile* identify(const Limits& limits);
const Profile* parse_request(int argc, const char* const argv[]);

struct Policy {
    bool cm0;
    std::string driver;
    std::set<int> related_cpus;
    std::set<int> frequencies;
    std::set<std::string> governors;
    Limits current;
};
bool supports(const Policy& policy, const Limits& limits);
void validate(const Policy& policy);

enum class Attribute { Min, Max, Governor };

class Writer {
public:
    virtual ~Writer() = default;
    virtual Policy read() = 0;
    virtual void write(Attribute attribute, const Limits& target) = 0;
};

enum class Outcome { Applied, AlreadyActive, Rejected, Restored, RollbackIncomplete };
struct Result {
    Outcome outcome;
    std::string message;
};
Result apply(Writer& backend, std::string_view profile_id);

} // namespace cpufreq
