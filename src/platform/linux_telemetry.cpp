#include "linux_telemetry.h"

#if defined(__linux__)
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <string_view>
#include <utility>

namespace telemetry {
namespace {

std::optional<std::uint64_t> unsigned_value(std::string_view text) {
    std::uint64_t value{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec == std::errc{} && result.ptr == text.data() + text.size()) {
        return value;
    }
    return std::nullopt;
}

std::optional<std::uint64_t> read_number(const std::filesystem::path& path) {
    std::ifstream file(path);
    std::string token;
    std::string extra;
    if (file >> token && !(file >> extra)) {
        return unsigned_value(token);
    }
    return std::nullopt;
}

bool add_counter(std::uint64_t& total, std::uint64_t value) {
    if (value > std::numeric_limits<std::uint64_t>::max() - total) {
        return false;
    }
    total += value;
    return true;
}

std::optional<CpuCounters> read_cpu_counters(std::istream& input) {
    CpuCounters result{};
    std::string token;
    // user, nice, system, idle, iowait, irq, softirq, steal.
    // guest and guest_nice are already included in user and nice.
    for (std::size_t i = 0; i < 8; ++i) {
        if (!(input >> token)) {
            return i >= 4 ? std::optional{result} : std::nullopt;
        }
        const auto value = unsigned_value(token);
        if (!value || !add_counter(i == 3 || i == 4 ? result.idle : result.active, *value)) {
            return std::nullopt;
        }
    }
    return result;
}

Percent cpu_percent(const std::optional<CpuCounters>& previous,
                    const std::optional<CpuCounters>& current) {
    if (!previous || !current || current->active < previous->active ||
        current->idle < previous->idle) {
        return std::nullopt;
    }
    const auto busy = current->active - previous->active;
    const auto idle = current->idle - previous->idle;
    if (busy == 0 && idle == 0) {
        return std::nullopt;
    }
    return static_cast<std::uint8_t>(std::round(100.0L * busy / (static_cast<long double>(busy) + idle)));
}

std::optional<MemoryUsage> memory_usage(const std::optional<std::uint64_t>& total,
                                        const std::optional<std::uint64_t>& available) {
    if (total && available && *available <= *total) {
        return MemoryUsage{*total - *available, *total};
    }
    return std::nullopt;
}

std::optional<std::uint64_t> read_frequency(const std::filesystem::path& sys) {
    std::uint64_t sum = 0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < kCpuCount; ++i) {
        const auto folder = sys / "devices/system/cpu" / ("cpu" + std::to_string(i)) / "cpufreq";
        auto value = read_number(folder / "scaling_cur_freq");
        if (!value || *value == 0) {
            value = read_number(folder / "cpuinfo_cur_freq");
        }
        if (value && *value > 0 && add_counter(sum, *value)) {
            ++count;
        }
    }
    if (count) {
        return sum / count;
    }
    return std::nullopt;
}

// Power-supply attributes are short, single values. Reject extra lines and oversized reads.
std::string battery_value(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    char bytes[64];
    file.read(bytes, sizeof(bytes));
    if (file.bad() || !file.eof()) return {};
    std::string value(bytes, static_cast<size_t>(file.gcount()));
    if (!value.empty() && value.back() == '\n') value.pop_back();
    return value;
}

std::optional<int> battery_integer(const std::filesystem::path& path, bool allow_negative = false) {
    const auto text = battery_value(path);
    int value{};
    const char* end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end || (!allow_negative && value < 0)) return {};
    return value;
}

std::optional<BatteryStatus> read_battery_status(const std::string& text) {
    if (text == "Charging") return BatteryStatus::Charging;
    if (text == "Discharging") return BatteryStatus::Discharging;
    if (text == "Full") return BatteryStatus::Full;
    if (text == "Not charging") return BatteryStatus::NotCharging;
    if (text == "Unknown") return BatteryStatus::Unknown;
    return {};
}

BatteryReading read_battery(const std::filesystem::path& supplies) {
    // Prefer the onboard gauge, even when it explicitly reports the pack absent.
    auto selected = supplies / "bq27220-0";
    std::error_code error;
    if (!std::filesystem::is_directory(selected, error)) {
        selected.clear();
        std::filesystem::path absent;
        for (std::filesystem::directory_iterator it(supplies, error), end; !error && it != end; it.increment(error)) {
            const auto& path = it->path();
            if (battery_value(path / "type") != "Battery" || battery_value(path / "scope") == "Device") continue;
            if (battery_integer(path / "present") == 0) absent = path;
            else if (selected.empty() || path < selected) selected = path;
        }
        if (selected.empty()) selected = absent;
    }
    BatteryReading result;
    if (selected.empty()) return result;
    const auto present = battery_integer(selected / "present");
    if (present == 0 || present == 1) result.present = (*present == 1);
    if (result.present == false) return result;

    auto capacity = battery_integer(selected / "capacity");
    if (capacity && *capacity <= 100) result.soc = static_cast<std::uint8_t>(*capacity);
    result.status = read_battery_status(battery_value(selected / "status"));
    const auto health = battery_value(selected / "health");
    for (const auto* known : {"Unknown", "Good", "Overheat", "Dead", "Over voltage", "Unspecified failure",
                              "Cold", "Watchdog timer expire", "Safety timer expire", "Over current",
                              "Calibration required", "Warm", "Cool", "Hot", "No battery"}) {
        if (health == known) result.health = health;
    }
    result.voltage_uv = battery_integer(selected / "voltage_now");
    result.current_ua = battery_integer(selected / "current_now", true);
    result.power_avg_uw = battery_integer(selected / "power_avg", true);
    result.temperature_decic = battery_integer(selected / "temp", true);
    result.charge_now_uah = battery_integer(selected / "charge_now");
    result.charge_full_uah = battery_integer(selected / "charge_full");
    result.charge_design_uah = battery_integer(selected / "charge_full_design");
    result.time_to_full_seconds = battery_integer(selected / "time_to_full_now");
    result.cycles = battery_integer(selected / "cycle_count");
    return result;
}

#if defined(__linux__)
// sysfs zone numbers can be reused. Read both attributes relative to one open
// directory, so disappearance or renumbering cannot mix two different sensors.
bool cpu_zone_sample(const std::filesystem::path& path, std::optional<int>& temperature) {
    const int zone = open(path.c_str(), O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    if (zone < 0) return false;
    std::array<char, 32> buf{};
    auto attribute = [&](const char* name) -> std::string_view {
        const int fd = openat(zone, name, O_RDONLY | O_CLOEXEC);
        if (fd < 0) return {};
        size_t used = 0;
        while (used < buf.size()) {
            const auto n = ::read(fd, buf.data() + used, buf.size() - used);
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) used = 0;
            if (n <= 0) break;
            used += static_cast<size_t>(n);
        }
        close(fd);
        if (used == buf.size()) return {};
        if (used && buf[used - 1] == '\n') --used;
        return {buf.data(), used};
    };
    const bool cpu = attribute("type") == "cpu-thermal";
    if (cpu) {
        const auto text = attribute("temp");
        int mc{};
        if (!text.empty()) {
            const auto parsed = std::from_chars(text.data(), text.data() + text.size(), mc);
            if (parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() &&
                mc >= -40000 && mc <= 150000) temperature = mc;
        }
    }
    close(zone);
    return cpu;
}
#endif

} // namespace

CpuReadings parse_cpu_stat(std::istream& input) {
    CpuReadings result{};
    constexpr std::array<std::string_view, kCpuCount + 1> keys{"cpu", "cpu0", "cpu1", "cpu2", "cpu3"};
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty()) {
            continue;
        }
        if (line.compare(0, 3, "cpu") != 0) {
            break;
        }
        std::istringstream row(line);
        std::string key;
        row >> key;
        for (std::size_t i = 0; i < keys.size(); ++i) {
            if (key == keys[i]) {
                result[i] = read_cpu_counters(row);
                break;
            }
        }
    }
    return result;
}

void parse_meminfo(std::istream& input, Sample& sample) {
    std::optional<std::uint64_t> total, available, swap_total, swap_free;
    std::string line;
    while (std::getline(input, line)) {
        std::istringstream row(line);
        std::string key, value, unit, extra;
        if (!(row >> key >> value >> unit) || unit != "kB" || row >> extra) {
            continue;
        }
        if (key == "MemTotal:") total = unsigned_value(value);
        if (key == "MemAvailable:") available = unsigned_value(value);
        if (key == "SwapTotal:") swap_total = unsigned_value(value);
        if (key == "SwapFree:") swap_free = unsigned_value(value);
    }
    sample.ram = total && *total > 0 ? memory_usage(total, available) : std::nullopt;
    sample.swap = memory_usage(swap_total, swap_free);
}

LinuxProvider::LinuxProvider(std::filesystem::path proc, std::filesystem::path sys)
    : proc_(std::move(proc)), sys_(std::move(sys)) {}

std::optional<int> LinuxProvider::read_cpu_temperature() {
    std::optional<int> temperature;
#if defined(__linux__)
    if (!cpu_zone_.empty()) {
        if (cpu_zone_sample(cpu_zone_, temperature)) return temperature;
        cpu_zone_.clear();
    }
    const auto now = Clock::now();
    if (now < next_zone_search_) return {};
    std::error_code error;
    for (std::filesystem::directory_iterator it(sys_ / "class/thermal", error), end;
         !error && it != end; it.increment(error)) {
        const auto& path = it->path();
        const auto name = path.filename().string();
        constexpr std::string_view prefix = "thermal_zone";
        if (name.compare(0, prefix.size(), prefix) == 0 &&
            unsigned_value(std::string_view(name).substr(prefix.size())) &&
            cpu_zone_sample(path, temperature)) {
            cpu_zone_ = path;
            return temperature;
        }
    }
    next_zone_search_ = now + std::chrono::seconds(5);
#endif
    return temperature;
}

Sample LinuxProvider::read() {
    Sample sample;
    std::ifstream stat(proc_ / "stat");
    const auto current = parse_cpu_stat(stat);
    sample.total_cpu = cpu_percent(previous_[0], current[0]);
    for (std::size_t i = 0; i < sample.cpu.size(); ++i) {
        sample.cpu[i] = cpu_percent(previous_[i + 1], current[i + 1]);
    }
    previous_ = current;

    std::ifstream memory(proc_ / "meminfo");
    parse_meminfo(memory, sample);
    sample.frequency_khz = read_frequency(sys_);
    sample.cpu_temperature_mc = read_cpu_temperature();
    const auto now = Clock::now();
    if (now >= next_battery_read_) {
        sample.battery_fresh = true;
        battery_ = read_battery(sys_ / "class/power_supply");
        next_battery_read_ = now + std::chrono::seconds(5);
    }
    sample.battery = battery_;
    return sample;
}

} // namespace telemetry
