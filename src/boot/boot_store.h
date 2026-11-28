#pragma once

#include "profiles.h"
#include <functional>
#include <optional>
#include <sys/types.h>

namespace boot {
struct Preference {
    const cpufreq::Profile* profile{};
    uid_t uid{};
    std::string account;
};
std::string encode(const Preference& value);
Preference parse(std::string_view text);
uid_t parse_uid(std::string_view text);
class Fd {
public:
    explicit Fd(int fd = -1) : fd_(fd) {}
    ~Fd();
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    void close_checked();
    int get() const { return fd_; }
private:
    int fd_;
};

// Production opens only /etc. Tests supply an isolated parent descriptor.
int open_etc();
void verify_system_paths(); // for root entrypoints only
const cpufreq::Profile* config_target(int argc, const char* const argv[]); // nullptr = disable, invalid throws
class Store {
public:
    Store(int parent, uid_t owner);
    bool present() const { return dir_.get() >= 0; }
    Preference read() const;
    int lock() const; // hold returned fd through revalidation, write or boot readback
    void replace_locked(const Preference& next) const;
private:
    Fd dir_;
    uid_t owner_;
};
using Enrolled = std::function<std::string(uid_t)>;
std::string enrolled_account(uid_t uid); // throws unless currently in both groups
void configure(Store& store, const cpufreq::Profile* profile, std::optional<uid_t> caller,
               const Enrolled& enrolled, const std::function<void(const cpufreq::Profile&)>& validate_save);
int startup(Store& store, const Enrolled& enrolled,
            const std::function<int(const cpufreq::Profile&)>& apply,
            const std::function<cpufreq::Policy()>& observe);
}
