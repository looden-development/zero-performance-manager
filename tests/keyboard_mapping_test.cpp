#include "app.h"
#include "lvgl.h"
#include "screenshot_service.h"

#include <SDL_events.h>
#ifdef __linux__
#include "linux_input.h"
#include <fcntl.h>
#include <linux/input.h>
#include <unistd.h>
#endif
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string_view>
#include <vector>

namespace {
using namespace std::chrono;
enum Action { Tap, Down, Up, Repeat, Wait, LostFocus, GainFocus, ShellTap, Stop, HideCountdown, HoldToQuit };

struct Step {
    const char* visible;
    Action action;
    SDL_Keycode key{};
    unsigned wait_ms{40};
    const char* capture{};
    const char* absent{};
};

constexpr auto balanced = "Active: Balanced   /   ondemand  600-1000 MHz";
constexpr auto power = "Active: Power   /   ondemand  800-1000 MHz";
constexpr auto warning = "Higher CPU temperatures and increased battery drain may occur.";

const std::vector<Step> navigation{
    {"Selected: Balanced", Tap, SDLK_LEFT}, {"Selected: Eco", Tap, SDLK_c},
    {"Selected: Balanced", Tap, SDLK_RIGHT}, {"Selected: Power", Tap, SDLK_z},
    {"Selected: Balanced", Tap, SDLK_x}, {"Tuning 1/2", Tap, SDLK_RETURN},
    {"Apply Balanced?", Tap, SDLK_ESCAPE}, {"Tuning 1/2", Tap, SDLK_f},
    {"Tuning 1/2", Tap, SDLK_RETURN}, {"Apply Balanced?", Tap, SDLK_ESCAPE},
    {"Tuning 1/2", Tap, SDLK_DOWN}, {"Apply now", Tap, SDLK_RETURN},
    {"Apply Balanced?", Tap, SDLK_ESCAPE}, {"Tuning 1/2", Tap, SDLK_UP},
    {"Tuning 1/2", Tap, SDLK_RETURN}, {"Apply Balanced?", Tap, SDLK_ESCAPE},
    {"Tuning 1/2", Tap, SDLK_2}, {"Selected: Balanced", Tap, SDLK_3},
    {"Selected: Balanced", ShellTap, SDLK_5}, {"Tuning 1/2", Down, SDLK_4},
    {"CPU 0", Repeat, SDLK_4, 850}, {"CPU 0", Up, SDLK_4},
    {"CPU 0", ShellTap, SDLK_8}, {"Tuning 1/2", Tap, SDLK_ESCAPE},
    {"CPU 0", ShellTap, SDLK_4}, {"CPU 0", Tap, SDLK_9},
    {"State of charge", Down, SDLK_9}, {"Energy 2/2", Repeat, SDLK_9},
    {"Energy 2/2", Up, SDLK_9}, {"Energy 2/2", Tap, SDLK_6},
    {"Energy 2/2", Tap, SDLK_9}, {"Battery 1/2", Tap, SDLK_9},
    {"Energy 2/2", Tap, SDLK_8}, {"Tuning 1/2", Tap, SDLK_9},
    {"Battery 1/2", Tap, SDLK_9}, {"Energy 2/2", Tap, SDLK_4},
    {"CPU 0", Stop}
};

const std::vector<Step> video_keys{
    {"Tuning 1/2", Down, SDLK_8}, {"VideoMem 2/2", Repeat, SDLK_8},
    {"8 CPU <", Up, SDLK_8}, {"VideoMem 2/2", Tap, SDLK_c},
    {"Selected: 16 MiB  ·  Limited mode", Down, SDLK_RETURN},
    {"Camera unavailable on tested OS. Other multimedia features may be limited.", Repeat, SDLK_RETURN},
    {"Press Enter to confirm.", Up, SDLK_RETURN}, {"Press Enter to confirm.", Down, SDLK_ESCAPE},
    {"VideoMem 2/2", Repeat, SDLK_ESCAPE}, {"VideoMem 2/2", Up, SDLK_ESCAPE},
    {"Configured: 128 MiB", Tap, SDLK_0}, {"Restore VideoMem Default?", Tap, SDLK_ESCAPE},
    {"VideoMem 2/2", Tap, SDLK_x}, {"Save for next boot", Tap, SDLK_c},
    {"Restore Default", Tap, SDLK_RETURN}, {"Restore VideoMem Default?", Tap, SDLK_RETURN},
    {"Configured value verified", Tap, SDLK_6}, {"VideoMem 2/2", Tap, SDLK_8},
    {"Tuning 1/2", Tap, SDLK_8}, {"VideoMem 2/2", Tap, SDLK_ESCAPE}, {"CPU 0", Stop}
};

const std::vector<Step> boot_grid{
    {"Boot: Disabled", Tap, SDLK_c}, {"Selected: Power", Tap, SDLK_x},
    {"Selected: Power", Tap, SDLK_RIGHT}, {"Set boot profile", Down, SDLK_RETURN},
    {warning, Repeat, SDLK_RETURN}, {warning, Up, SDLK_RETURN},
    {warning, Tap, SDLK_ESCAPE}, {"Boot: Disabled", Tap, SDLK_RETURN},
    {warning, Tap, SDLK_RETURN}, {"Boot: Power", Tap, SDLK_DOWN},
    {"Restore Default", Tap, SDLK_z}, {"Disable boot profile", Tap, SDLK_RETURN},
    {"Disable boot profile?", Tap, SDLK_ESCAPE}, {"Boot: Power", Tap, SDLK_RETURN},
    {"Disable boot profile?", Tap, SDLK_RETURN}, {"Boot: Disabled", Tap, SDLK_0},
    {"Restore Default?", Tap, SDLK_ESCAPE}, {balanced, Stop}
};

const std::vector<Step> dialogs{
    {balanced, Tap, SDLK_c}, {"Selected: Power", Down, SDLK_RETURN},
    {warning, Repeat, SDLK_RETURN, 80, "power-warning"}, {warning, Down, SDLK_RETURN},
    {balanced, Tap, SDLK_c}, {warning, Up, SDLK_RETURN},
    {warning, Tap, SDLK_RETURN}, {power, Tap, SDLK_RIGHT},
    {"Selected: Performance", Tap, SDLK_RETURN}, {warning, Down, SDLK_ESCAPE, 40, "performance-warning"},
    {"Tuning 1/2", Repeat, SDLK_ESCAPE, 40, nullptr, warning}, {power, Up, SDLK_ESCAPE},
    {power, Tap, SDLK_0}, {"Restore Default?", Tap, SDLK_ESCAPE, 40, "restore-default"},
    {"Selected: Performance", Tap, SDLK_0}, {"Press Enter to apply default settings.", Tap, SDLK_RETURN},
    {balanced, Wait}, {"Selected: Performance", Tap, SDLK_RETURN}, {warning, Tap, SDLK_RETURN},
    {"Active: Performance   /   performance  1000-1000 MHz", Stop}
};

const std::vector<Step> countdown{
    {"Tuning 1/2", Down, SDLK_ESCAPE, 3100}, {"CPU 0", Repeat, SDLK_ESCAPE, 40, nullptr, "Hold Esc to exit"},
    {"CPU 0", Up, SDLK_ESCAPE}, {"CPU 0", Down, SDLK_ESCAPE}, {"3s", Repeat, SDLK_ESCAPE, 1100},
    {"2s", Wait, 0, 1000, "hold-esc"}, {"1s", Up, SDLK_ESCAPE},
    {"CPU 0", Down, SDLK_ESCAPE, 40, nullptr, "Hold Esc to exit"}, {"3s", LostFocus},
    {"CPU 0", GainFocus, 0, 40, nullptr, "Hold Esc to exit"}, {"CPU 0", Down, SDLK_ESCAPE},
    {"CPU 0", Repeat, SDLK_ESCAPE, 40, nullptr, "Hold Esc to exit"},
    {"CPU 0", Up, SDLK_ESCAPE, 40, nullptr, "Hold Esc to exit"},
    {"CPU 0", HoldToQuit, SDLK_ESCAPE}
};

// Use the production evdev reader and actual LVGL screen lifecycle. Duplicate
// down and kernel repeat events arrive both before and after deferred navigation.
const std::vector<Step> physical_esc{
    {"Tuning 1/2", Tap, SDLK_9}, {"State of charge", Down, SDLK_9},
    {"Energy 2/2", Repeat, SDLK_9}, {"Energy 2/2", Up, SDLK_9},
    {"Energy 2/2", Tap, SDLK_ESCAPE}, {"CPU 0", Tap, SDLK_8},
    {"Tuning 1/2", Tap, SDLK_RETURN}, {"Apply Balanced?", Down, SDLK_ESCAPE},
    {"Tuning 1/2", Repeat, SDLK_ESCAPE}, {"Tuning 1/2", Down, SDLK_ESCAPE, 3150},
    {"Tuning 1/2", Up, SDLK_ESCAPE, 40, nullptr, "Apply Balanced?"},
    {"Tuning 1/2", Down, SDLK_ESCAPE}, {"CPU 0", Repeat, SDLK_ESCAPE},
    {"CPU 0", Down, SDLK_ESCAPE, 3150, nullptr, "Hold Esc to exit"},
    {"CPU 0", Up, SDLK_ESCAPE, 40, nullptr, "Hold Esc to exit"},
    {"CPU 0", Down, SDLK_ESCAPE}, {"3s", Repeat, SDLK_ESCAPE, 1050}, {"2s", Up, SDLK_ESCAPE},
    {"CPU 0", Down, SDLK_ESCAPE, 40, nullptr, "Hold Esc to exit"},
    {"3s", HideCountdown, 0, 3150}, {"CPU 0", Repeat, SDLK_ESCAPE, 40, nullptr, "Hold Esc to exit"},
    {"CPU 0", Up, SDLK_ESCAPE}, {"CPU 0", HoldToQuit, SDLK_ESCAPE, 100},
    {"3s", Wait, 0, 1050}, {"2s", Wait, 0, 1000}, {"1s", Wait}
};

struct Run {
    const std::vector<Step>& steps;
    size_t index{};
    std::filesystem::path captures;
    bool light{};
#ifdef __linux__
    int evdev_writer{-1};
#endif
    steady_clock::time_point final_press{};
};

lv_obj_t* find_label(lv_obj_t* obj, std::string_view text) {
    if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return nullptr;
    if (lv_obj_check_type(obj, &lv_label_class) && lv_label_get_text(obj) == text) return obj;
    for (uint32_t i = 0; i < lv_obj_get_child_count(obj); ++i)
        if (auto* match = find_label(lv_obj_get_child(obj, i), text)) return match;
    return nullptr;
}

void check_label_bounds(lv_obj_t* obj) {
    if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return;
    if (lv_obj_check_type(obj, &lv_label_class)) {
        lv_area_t label{}, parent{};
        lv_obj_get_coords(obj, &label);
        lv_obj_get_coords(lv_obj_get_parent(obj), &parent);
        if (label.x1 < parent.x1 || label.x2 > parent.x2 || label.y1 < parent.y1 || label.y2 > parent.y2) {
            std::fprintf(stderr, "Clipped label [%s] at %d,%d..%d,%d\n", lv_label_get_text(obj),
                         label.x1, label.y1, label.x2, label.y2);
            std::exit(1);
        }
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(obj); ++i) check_label_bounds(lv_obj_get_child(obj, i));
}

void push(SDL_Event event) {
    if (SDL_PushEvent(&event) != 1) std::exit(1);
}

void key(SDL_Keycode sym, Uint32 type, bool repeat = false) {
    SDL_Event event{};
    event.type = type;
    event.key.keysym.sym = sym;
    event.key.repeat = repeat;
    push(event);
}

void next_step(lv_timer_t* timer) {
    auto& run = *static_cast<Run*>(lv_timer_get_user_data(timer));
    const auto& step = run.steps.at(run.index);
    lv_obj_update_layout(lv_screen_active());
    check_label_bounds(lv_screen_active());
    if (!find_label(lv_screen_active(), step.visible) || (step.absent && find_label(lv_screen_active(), step.absent))) {
        std::fprintf(stderr, "Step %zu expected [%s], excluded [%s]\n", run.index, step.visible,
                     step.absent ? step.absent : "");
        std::exit(1);
    }
    if (step.capture && !run.captures.empty()) {
        const auto path = run.captures / (std::string(step.capture) + (run.light ? "-light" : "") + "-320x170.png");
        if (!platform::screenshot::capture_active_screen(path.string()).success) std::exit(1);
    }
    auto send_key = [&](SDL_Keycode sym, Uint32 type, bool repeat = false) {
#ifdef __linux__
        if (&run.steps == &physical_esc) {
            if (run.evdev_writer < 0) {
                int fds[2];
                if (pipe2(fds, O_NONBLOCK | O_CLOEXEC) || !platform::create_evdev_keypad(fds[0])) std::exit(1);
                run.evdev_writer = fds[1];
            }
            input_event packet[2]{};
            packet[0].type = EV_KEY;
            switch (sym) {
                case SDLK_ESCAPE: packet[0].code = KEY_ESC; break;
                case SDLK_9: packet[0].code = KEY_9; break;
                case SDLK_8: packet[0].code = KEY_8; break;
                case SDLK_RETURN: packet[0].code = KEY_ENTER; break;
                default: std::exit(1);
            }
            packet[0].value = type == SDL_KEYUP ? 0 : repeat ? 2 : 1;
            packet[1].type = EV_SYN;
            packet[1].code = SYN_REPORT;
            if (write(run.evdev_writer, packet, sizeof(packet)) != sizeof(packet)) std::exit(1);
            return;
        }
#endif
        key(sym, type, repeat);
    };
    SDL_Event event{};
    switch (step.action) {
        case Tap: send_key(step.key, SDL_KEYDOWN); send_key(step.key, SDL_KEYUP); break;
        case Down: send_key(step.key, SDL_KEYDOWN); break;
        case Up: send_key(step.key, SDL_KEYUP); break;
        case Repeat: send_key(step.key, SDL_KEYDOWN, true); break;
        case Wait: break;
        case LostFocus: case GainFocus:
            event.type = SDL_WINDOWEVENT;
            event.window.event = step.action == LostFocus ? SDL_WINDOWEVENT_FOCUS_LOST : SDL_WINDOWEVENT_FOCUS_GAINED;
            push(event);
            break;
        case ShellTap:
            event.button.button = SDL_BUTTON_LEFT;
            event.button.x = 33 + 57 * (step.key - SDLK_1);
            event.button.y = 218;
            event.type = SDL_MOUSEBUTTONDOWN; push(event);
            event.type = SDL_MOUSEBUTTONUP; push(event);
            break;
        case HoldToQuit:
            run.final_press = steady_clock::now();
            send_key(step.key, SDL_KEYDOWN);
            break;
        case HideCountdown: {
            auto* title = find_label(lv_screen_active(), "Hold Esc to exit");
            if (!title) std::exit(1);
            lv_obj_add_flag(lv_obj_get_parent(lv_obj_get_parent(title)), LV_OBJ_FLAG_HIDDEN);
            break;
        }
        case Stop: event.type = SDL_QUIT; push(event); break;
    }
    if (++run.index == run.steps.size()) lv_timer_pause(timer);
    else lv_timer_set_period(timer, step.wait_ms);
}
} // namespace

int main(int argc, char** argv) {
    const std::string_view scenario = argc > 1 ? argv[1] : "navigation";
    Run run{scenario == "video" ? video_keys : scenario == "boot-grid" ? boot_grid : scenario == "evdev-esc" ? physical_esc : scenario == "countdown" ? countdown : scenario == "modals" ? dialogs : navigation};
    if (argc > 2) run.captures = argv[2];
    run.light = argc > 3;
    lv_init();
    lv_timer_create(next_step, 50, &run);
    app::RunOptions options;
    options.mock = options.tuning = true;
    options.light = run.light;
    const int result = app::Application{}.run(options);
#ifdef __linux__
    if (run.evdev_writer >= 0) close(run.evdev_writer);
#endif
    if ((scenario == "countdown" || scenario == "evdev-esc") && steady_clock::now() - run.final_press < seconds(3)) return 1;
    return result == 0 && run.index == run.steps.size() ? 0 : 1;
}
