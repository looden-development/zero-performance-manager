#include "videomem.h"

#include <stdexcept>

namespace videomem {
namespace {
using View = std::string_view;
constexpr View names = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-";
constexpr View alphanumeric = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
bool supported(View value) {
    return value == "16" || value == "32" || value == "64" || value == "96" || value == "128";
}

bool tokens(View value, bool overlay) {
    // dtoverlay=name[,param[=value]...] or dtparam=param[=value][,...]
    bool first = true;
    for (;;) {
        auto comma = value.find(',');
        auto token = value.substr(0, comma);
        auto equal = token.find('=');
        auto name = token.substr(0, equal);
        if (name.empty() || name.find_first_not_of(names) != View::npos) return false;
        if (equal != View::npos) {
            auto parameter = token.substr(equal + 1);
            if ((overlay && first) || parameter.empty() || parameter.find_first_not_of(names) != View::npos)
                return false;
        }
        if (comma == View::npos) return true;
        first = false;
        value.remove_prefix(comma + 1);
    }
}

bool unrelated(View key, View value) {
    if (key == "dtoverlay" || key == "dtparam") return tokens(value, key == "dtoverlay");
    if (key == "splash_screen") {
        return !value.empty() && alphanumeric.find(value.front()) != View::npos &&
            value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") == View::npos;
    }
    if (key == "max_framebuffers") return value == "1" || value == "2";
    for (auto flag : {"camera_auto_detect", "display_auto_detect", "auto_initramfs",
                      "disable_fw_kms_setup", "arm_64bit", "disable_overscan", "arm_boost",
                      "otg_mode", "enable_uart"}) {
        if (key == flag) return value == "0" || value == "1";
    }
    return false;
}

struct Assignment { size_t begin, length; };
Assignment locate(View text) {
    if (text.empty() || text.size() > 65536) throw std::runtime_error("Invalid config.txt size");
    Assignment match{View::npos, 0};
    bool global = true;
    for (size_t pos = 0; pos < text.size();) {
        const size_t end = text.find('\n', pos);
        View line = text.substr(pos, end == View::npos ? View::npos : end - pos);
        const size_t start = pos;
        pos += line.size() + 1;
        if (end != View::npos && !line.empty() && line.back() == '\r') line.remove_suffix(1);
        for (unsigned char c : line)
            if ((c < 32 && c != '\t') || c > 126) throw std::runtime_error("Non-text config.txt");
        if (line.empty() || line.front() == '#' || line.find_first_not_of(" \t") == View::npos) continue;
        if (line.size() > 98) throw std::runtime_error("Oversize firmware directive");
        if (line == "[all]" || line == "[cm4]" || line == "[cm5]") {
            global = line == "[all]";
            continue;
        }
        const auto eq = line.find('=');
        if (eq == View::npos) throw std::runtime_error("Unsupported config.txt directive");
        const auto key = line.substr(0, eq), value = line.substr(eq + 1);
        if (key == "gpu_mem") {
            if (!global || match.begin != View::npos || !supported(value))
                throw std::runtime_error("Ambiguous or unsupported gpu_mem");
            match = {start + eq + 1, value.size()};
        } else if (!unrelated(key, value)) {
            throw std::runtime_error("Unsupported config.txt setting");
        }
    }
    if (match.begin == View::npos) throw std::runtime_error("Missing global gpu_mem");
    return match;
}
} // namespace

View request(int argc, const char* const argv[]) {
    if (argc == 2 && View(argv[1]) == "restore-default") return "128";
    if ((argc == 3 || argc == 4) && View(argv[1]) == "set") {
        const View value(argv[2]);
        if (supported(value) && (value == "16" ?
            argc == 4 && View(argv[3]) == "--accept-limited-mode" : argc == 3)) return value;
    }
    throw std::invalid_argument("Usage: zpm-videomem set {32|64|96|128} | set 16 --accept-limited-mode | restore-default");
}

std::string replacement(View original, View value) {
    if (!supported(value)) throw std::runtime_error("Unsupported VideoMem");
    const auto old = locate(original);
    std::string result(original);
    result.replace(old.begin, old.length, value);
    const auto current = locate(result);
    const View edited(result);
    if (edited.substr(current.begin, current.length) != value ||
        edited.substr(0, current.begin) != original.substr(0, old.begin) ||
        edited.substr(current.begin + current.length) != original.substr(old.begin + old.length))
        throw std::runtime_error("Unrelated configuration bytes changed");
    return result;
}
} // namespace videomem
