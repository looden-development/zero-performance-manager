#pragma once

#include "lvgl.h"

#include <cstddef>
#include <cstdint>
#include <map>

namespace platform {

constexpr size_t kNavKeyCount = 4;
constexpr uint32_t kSpecialKeyBase = 0x200000U;
constexpr uint32_t kKeyPrintScreen = kSpecialKeyBase | 18U;
constexpr uint32_t kKeyHelp = kSpecialKeyBase | 19U;

using KeyReleaseListener = void (*)(uint32_t key, void* user_data);
using GlobalKeyListener = bool (*)(uint32_t key, void* user_data);

class KeySource {
public:
    KeySource() = default;
    KeySource(const KeySource&) = delete;
    KeySource& operator=(const KeySource&) = delete;
    void event(uint32_t physical_key, uint32_t key, bool pressed);
    void suspend();
    void reset();
    ~KeySource() { reset(); }
private:
    std::map<uint32_t, uint32_t> down_;
};

#ifdef __linux__
// Takes ownership of a nonblocking keyboard event fd.
lv_indev_t* create_evdev_keypad(int fd, bool exclusive = false);
#endif
bool init_key_input(lv_display_t* display);
void drain_key_input();
void register_nav_button(size_t index, lv_obj_t* button);
void unregister_nav_button(size_t index, lv_obj_t* button);
void set_key_release_listener(KeyReleaseListener listener, void* user_data);
void clear_key_release_listener(KeyReleaseListener listener, void* user_data);
void set_global_key_listener(GlobalKeyListener listener, void* user_data);
void clear_global_key_listener(GlobalKeyListener listener, void* user_data);

} // namespace platform
