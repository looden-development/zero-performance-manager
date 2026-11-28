#include "linux_policy.h"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace cpufreq {
namespace {
std::string contents(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::system_error(errno, std::generic_category(), "Read " + path.substr(path.rfind('/') + 1));
    std::string value(4096, '\0');
    input.read(value.data(), value.size());
    if (input.bad() || !input.eof() || input.gcount() == 0) throw std::runtime_error("Invalid policy attribute");
    value.resize(input.gcount());
    return value;
}

std::vector<std::string> words(const char* attribute) {
    std::istringstream input(contents(std::string(policy_dir) + attribute));
    std::vector<std::string> tokens;
    for (std::string token; input >> token;) tokens.push_back(token);
    if (tokens.empty()) throw std::runtime_error("Empty policy attribute");
    return tokens;
}

std::string scalar(const char* attribute) {
    const auto tokens = words(attribute);
    if (tokens.size() != 1) throw std::runtime_error("Invalid policy attribute");
    return tokens.front();
}

int number(const std::string& token) {
    int value = 0;
    const char* end = token.data() + token.size();
    const auto parsed = std::from_chars(token.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end || value < 0)
        throw std::runtime_error("Invalid policy number");
    return value;
}

std::set<int> numbers(const char* attribute) {
    std::set<int> result;
    for (const auto& token : words(attribute))
        if (!result.insert(number(token)).second) throw std::runtime_error("Duplicate policy value");
    return result;
}

Limits read_limits() {
    return {scalar("scaling_governor"), number(scalar("scaling_min_freq")), number(scalar("scaling_max_freq"))};
}
} // namespace

Policy read_linux_policy() {
    const auto compatible = contents("/sys/firmware/devicetree/base/compatible");
    if (compatible.back() != '\0') throw std::runtime_error("Malformed device identity");
    std::istringstream board(compatible);
    bool cm0 = false;
    for (std::string token; std::getline(board, token, '\0');)
        if (token == "raspberrypi,0-compute-module") cm0 = true;
    if (!cm0) throw std::runtime_error("Unsupported compute module");

    for (const auto& entry : std::filesystem::directory_iterator("/sys/devices/system/cpu/cpufreq")) {
        const auto name = entry.path().filename().string();
        if (name.compare(0, 6, "policy") == 0 && name != "policy0")
            throw std::runtime_error("Multiple CPU policies");
    }
    const auto governors = words("scaling_available_governors");
    Policy state{cm0, scalar("scaling_driver"), numbers("related_cpus"), numbers("scaling_available_frequencies"),
                 {governors.begin(), governors.end()}, read_limits()};
    if (governors.size() != state.governors.size() || !(read_limits() == state.current))
        throw std::runtime_error("Inconsistent CPU policy");
    validate(state);
    const int hw_min = number(scalar("cpuinfo_min_freq"));
    const int hw_max = number(scalar("cpuinfo_max_freq"));
    if (hw_min < 600000 || hw_max > 1000000 || hw_min > *state.frequencies.begin() ||
        hw_max < *state.frequencies.rbegin())
        throw std::runtime_error("Unsupported CPU hardware limits");
    return state;
}

} // namespace cpufreq
