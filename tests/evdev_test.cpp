#include "linux_input.h"

#include <fcntl.h>
#include <linux/input.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <stdexcept>
#include <vector>

namespace {
using Events = std::vector<int>;
bool press(uint32_t key, void* userdata) {
    static_cast<Events*>(userdata)->push_back(static_cast<int>(key));
    return true;
}
void release(uint32_t key, void* userdata) {
    static_cast<Events*>(userdata)->push_back(-static_cast<int>(key));
}
void check(bool ok, const char* msg) { if (!ok) throw std::runtime_error(msg); }
}

int main() {
    lv_init();
    lv_display_create(320, 170);
    Events events, expected;
    platform::set_global_key_listener(press, &events);
    platform::set_key_release_listener(release, &events);
    int pipefd[2];
    if (pipe2(pipefd, O_NONBLOCK | O_CLOEXEC) != 0) return 1;
    int ungrabbable = dup(pipefd[0]);
    if (ungrabbable < 0 || platform::create_evdev_keypad(ungrabbable, true) ||
        fcntl(ungrabbable, F_GETFD) != -1 || errno != EBADF) return 1;
    auto* keypad = platform::create_evdev_keypad(pipefd[0]);
    if (!keypad) return 1;
    try {
        const auto send = [&](int type, int code, int value) {
            input_event e{};
            e.type = type; e.code = code; e.value = value;
            check(write(pipefd[1], &e, sizeof(e)) == sizeof(e), "pipe write");
        };
        const std::pair<int, int> keys[] = {
            {KEY_UP, LV_KEY_UP}, {KEY_DOWN, LV_KEY_DOWN}, {KEY_LEFT, LV_KEY_LEFT}, {KEY_RIGHT, LV_KEY_RIGHT},
            {KEY_Z, 'z'}, {KEY_X, 'x'}, {KEY_C, 'c'}, {KEY_F, 'f'}, {KEY_ENTER, LV_KEY_ENTER},
            {KEY_ESC, LV_KEY_ESC}, {KEY_0, '0'}, {KEY_4, '4'}, {KEY_6, '6'}, {KEY_8, '8'}
        };
        for (const auto& [code, key] : keys) {
            send(EV_KEY, code, 1);
            send(EV_KEY, code, 2);
            send(EV_KEY, code, 0);
            expected.push_back(key);
            expected.push_back(-key);
        }
        send(EV_KEY, KEY_ESC, 1);
        send(EV_SYN, SYN_DROPPED, 0);
        send(EV_KEY, KEY_ENTER, 1);
        send(EV_SYN, SYN_REPORT, 0);
        send(EV_KEY, KEY_ESC, 2);
        send(EV_KEY, KEY_ESC, 1); // duplicate down after losing sync, still held
        send(EV_KEY, KEY_ESC, 0);
        send(EV_KEY, KEY_ESC, 1);
        expected.insert(expected.end(), {LV_KEY_ESC, -LV_KEY_ESC, LV_KEY_ESC});
        lv_indev_read(keypad);
        check(events == expected, "evdev mapping, repeat or lost synchronization");
        close(pipefd[1]);
        lv_indev_read(keypad);
        expected.push_back(-LV_KEY_ESC);
        check(events == expected, "Disconnect did not cancel hold");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
    lv_indev_delete(keypad);
    platform::clear_global_key_listener(press, &events);
    platform::clear_key_release_listener(release, &events);
    lv_deinit();
}
