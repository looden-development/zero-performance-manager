#include "linux_input.h"

#include <array>
#include <cstdint>
#include <cstring>

#ifdef __linux__
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifndef APP_KEY_INPUT_DEVICE
#define APP_KEY_INPUT_DEVICE ""
#endif

namespace platform {
namespace {

std::array<lv_obj_t*, kNavKeyCount> nav_buttons{};
std::map<uint32_t, unsigned> held_keys;
KeyReleaseListener key_release_listener = nullptr;
void* key_release_listener_user_data = nullptr;
GlobalKeyListener global_key_listener = nullptr;
void* global_key_listener_user_data = nullptr;

#ifdef __linux__
struct EvdevKeypad {
    int fd{-1};
    KeySource source;
    bool dropped{};
    bool esc_needs_release{};
};
#endif

size_t nav_key_to_index(uint32_t key) {
    switch (key) {
        case '4':
            return 0;
        case '6':
            return 1;
        case '8':
            return 2;
        case '9':
            return 3;
        default:
            return kNavKeyCount;
    }
}

void dispatch_nav_key(uint32_t key) {
    const auto index = nav_key_to_index(key);
    if (index >= nav_buttons.size()) {
        return;
    }

    auto* button = nav_buttons[index];
    if (!button || !lv_obj_is_valid(button) || !lv_obj_has_flag(button, LV_OBJ_FLAG_CLICKABLE)) {
        return;
    }

    lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
}

#ifdef __linux__
uint32_t map_evdev_key(uint16_t code) {
    switch (code) {
        case KEY_ESC:
            return LV_KEY_ESC;
        case KEY_LEFT:
            return LV_KEY_LEFT;
        case KEY_RIGHT:
            return LV_KEY_RIGHT;
        case KEY_UP: return LV_KEY_UP;
        case KEY_DOWN: return LV_KEY_DOWN;
        case KEY_ENTER: case KEY_KPENTER: return LV_KEY_ENTER;
        case KEY_X: return 'x';
        case KEY_F: return 'f';
        case KEY_Z:
            return 'z';
        case KEY_C:
            return 'c';
        case KEY_0: return '0';
        case KEY_1: return '1';
        case KEY_2: return '2';
        case KEY_3: return '3';
        case KEY_9: return '9';
        case KEY_4:
            return '4';
        case KEY_5:
            return '5';
        case KEY_6:
            return '6';
        case KEY_7:
            return '7';
        case KEY_8:
            return '8';
        case KEY_SYSRQ:
            return kKeyPrintScreen;
        case KEY_F1:
        case KEY_HELP:
            return kKeyHelp;
        default:
            return 0;
    }
}

void evdev_read_cb(lv_indev_t* indev, lv_indev_data_t* data) {
    auto* keypad = static_cast<EvdevKeypad*>(lv_indev_get_driver_data(indev));
    data->continue_reading = false;
    data->state = LV_INDEV_STATE_RELEASED;
    if (!keypad || keypad->fd < 0) return;

    input_event input{};
    ssize_t bytes;
    while ((bytes = read(keypad->fd, &input, sizeof(input))) == sizeof(input)) {
        if (input.type == EV_SYN && input.code == SYN_DROPPED) {
            keypad->source.reset();
            keypad->esc_needs_release = true;
            keypad->dropped = true;
        } else if (input.type == EV_SYN && input.code == SYN_REPORT) {
            keypad->dropped = false;
        } else if (!keypad->dropped && input.type == EV_KEY && (input.value == 0 || input.value == 1)) {
            // Lost transitions cannot establish a fresh press. Only a real up rearms Esc.
            if (input.code == KEY_ESC && keypad->esc_needs_release) {
                if (input.value != 0) continue;
                keypad->esc_needs_release = false;
            }
            keypad->source.event(input.code, map_evdev_key(input.code), input.value == 1);
        }
    }
    if (bytes >= 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
        keypad->source.reset();
        close(keypad->fd);
        keypad->fd = -1;
    }
}

void evdev_delete_cb(lv_event_t* event) {
    auto* indev = static_cast<lv_indev_t*>(lv_event_get_target(event));
    auto* keypad = static_cast<EvdevKeypad*>(lv_indev_get_driver_data(indev));
    if (!keypad) {
        return;
    }

    if (keypad->fd >= 0) {
        close(keypad->fd);
    }
    delete keypad;
}

#endif
} // namespace

#ifdef __linux__
lv_indev_t* create_evdev_keypad(int fd, bool exclusive) {
    if (exclusive) {
        // APPLaunch also monitors this evdev node for a process-group exit gesture.
        // Acquire before the first press, and retain the fd across page/modal changes.
        unsigned long keys[KEY_MAX / (8 * sizeof(unsigned long)) + 1]{};
        if (ioctl(fd, EVIOCGRAB, 1) < 0 ||
            ioctl(fd, EVIOCGKEY(sizeof(keys)), keys) < 0 ||
            (keys[0] & (1UL << KEY_ESC))) {
            LV_LOG_ERROR("cannot take keyboard ownership with Esc released");
            close(fd); // also releases a successful grab
            return nullptr;
        }
    }
    auto* keypad = new EvdevKeypad;
    keypad->fd = fd;

    auto* indev = lv_indev_create();
    if (!indev) {
        delete keypad;
        close(fd);
        return nullptr;
    }

    lv_indev_set_type(indev, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_read_cb(indev, evdev_read_cb);
    lv_indev_set_driver_data(indev, keypad);
    lv_indev_add_event_cb(indev, evdev_delete_cb, LV_EVENT_DELETE, nullptr);
    return indev;
}

#endif

namespace {
#if !USE_DESKTOP
bool has_nav_keys(int fd) {
    unsigned long key_bits[(KEY_MAX / (sizeof(unsigned long) * 8)) + 1] = {};
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) < 0) {
        return false;
    }

    auto has_key = [&](int code) {
        const auto bits_per_word = static_cast<int>(sizeof(unsigned long) * 8);
        return (key_bits[code / bits_per_word] & (1UL << (code % bits_per_word))) != 0;
    };

    return has_key(KEY_ESC) || has_key(KEY_LEFT) || has_key(KEY_RIGHT) || has_key(KEY_Z) ||
           has_key(KEY_C) || has_key(KEY_4) || has_key(KEY_5) || has_key(KEY_6) ||
           has_key(KEY_7) || has_key(KEY_8) || has_key(KEY_SYSRQ) || has_key(KEY_HELP);
}

lv_indev_t* try_create_keypad(const char* path, bool exclusive) {
    if (!path || path[0] == '\0') {
        return nullptr;
    }

    const int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        LV_LOG_WARN("failed to open input device %s: %s", path, strerror(errno));
        return nullptr;
    }

    if (!has_nav_keys(fd)) {
        close(fd);
        return nullptr;
    }

    LV_LOG_INFO("using evdev key input %s", path);
    return create_evdev_keypad(fd, exclusive);
}

bool discover_keypads(lv_display_t* display) {
    constexpr char configured[] = APP_KEY_INPUT_DEVICE;
    const char* onboard = configured[0] ? configured : "/dev/input/by-path/platform-3f804000.i2c-event";
    auto* primary = try_create_keypad(onboard, true);
    if (!primary) {
        LV_LOG_ERROR("required session keyboard unavailable: %s", onboard);
        return false;
    }
    lv_indev_set_display(primary, display);
    if (configured[0]) return true;

    // Keep additional navigation devices shared. Skip the onboard node's eventN alias.
    struct stat onboard_stat{};
    auto* driver = static_cast<EvdevKeypad*>(lv_indev_get_driver_data(primary));
    if (fstat(driver->fd, &onboard_stat) < 0) return true;
    auto* dir = opendir("/dev/input");
    if (!dir) return true;
    while (auto* entry = readdir(dir)) {
        if (std::strncmp(entry->d_name, "event", 5) != 0) {
            continue;
        }

        std::string path = "/dev/input/";
        path += entry->d_name;
        struct stat candidate{};
        if (stat(path.c_str(), &candidate) < 0 || candidate.st_rdev == onboard_stat.st_rdev) continue;
        auto* indev = try_create_keypad(path.c_str(), false);
        if (indev) {
            lv_indev_set_display(indev, display);
        }
    }

    closedir(dir);
    return true;
}
#endif

} // namespace

bool init_key_input(lv_display_t* display) {
#if !USE_DESKTOP
    return discover_keypads(display);
#else
    LV_UNUSED(display);
    return true;
#endif
}

void drain_key_input() {
    for (auto* indev = lv_indev_get_next(nullptr); indev; indev = lv_indev_get_next(indev)) {
        if (lv_indev_get_type(indev) == LV_INDEV_TYPE_KEYPAD) lv_indev_read(indev);
    }
}

namespace {
void release_logical_key(uint32_t key) {
    if (!key) return; // already released on focus loss
    if (--held_keys.at(key) == 0) held_keys.erase(key);
    if (key_release_listener) key_release_listener(key, key_release_listener_user_data);
}
} // namespace

void KeySource::event(uint32_t physical_key, uint32_t key, bool pressed) {
    if (!key) return;
    if (pressed) {
        if (!down_.emplace(physical_key, key).second || ++held_keys[key] != 1) return;
        if (!global_key_listener || !global_key_listener(key, global_key_listener_user_data))
            dispatch_nav_key(key);
    } else {
        auto it = down_.find(physical_key);
        if (it == down_.end()) return;
        release_logical_key(it->second);
        down_.erase(it);
    }
}

void KeySource::suspend() {
    for (auto& entry : down_) {
        release_logical_key(entry.second);
        entry.second = 0; // require a key-up even if focus returns while still held
    }
}

void KeySource::reset() {
    suspend();
    down_.clear();
}

void register_nav_button(size_t index, lv_obj_t* button) {
    if (index >= nav_buttons.size()) {
        return;
    }

    nav_buttons[index] = button;
}

void unregister_nav_button(size_t index, lv_obj_t* button) {
    if (index >= nav_buttons.size()) {
        return;
    }

    if (!button || nav_buttons[index] == button) {
        nav_buttons[index] = nullptr;
    }
}

void set_key_release_listener(KeyReleaseListener listener, void* user_data) {
    key_release_listener = listener;
    key_release_listener_user_data = user_data;
}

void clear_key_release_listener(KeyReleaseListener listener, void* user_data) {
    if (key_release_listener == listener && key_release_listener_user_data == user_data) {
        key_release_listener = nullptr;
        key_release_listener_user_data = nullptr;
    }
}

void set_global_key_listener(GlobalKeyListener listener, void* user_data) {
    global_key_listener = listener;
    global_key_listener_user_data = user_data;
}

void clear_global_key_listener(GlobalKeyListener listener, void* user_data) {
    if (global_key_listener == listener && global_key_listener_user_data == user_data) {
        global_key_listener = nullptr;
        global_key_listener_user_data = nullptr;
    }
}

} // namespace platform
