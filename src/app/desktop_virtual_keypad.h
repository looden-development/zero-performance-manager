/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#if USE_DESKTOP

#include "linux_input.h"

#include <cstdint>

struct SDL_Renderer;

namespace app {

class DesktopVirtualKeypad {
public:
    DesktopVirtualKeypad() = default;
    void reset();

    DesktopVirtualKeypad(const DesktopVirtualKeypad&) = delete;
    DesktopVirtualKeypad& operator=(const DesktopVirtualKeypad&) = delete;

    bool handle_pointer(int32_t x, int32_t y, bool pressed);
    void emit_key(uint32_t key);
    void emit_key_state(uint32_t key, bool pressed);
    void render(SDL_Renderer* renderer) const;

private:
    enum class Mode : uint8_t {
        Base,
        Shift,
        Sym,
    };

    void handle_key(uint8_t key_index);
    void set_mode(Mode mode);
    void clear_one_shot_modifiers();

    platform::KeySource source_;
    bool fn_active_{false};
    bool ctrl_active_{false};
    bool alt_active_{false};
    int16_t pressed_key_{-1};
    uint32_t held_pointer_key_{0};
    Mode mode_{Mode::Base};
};

} // namespace app

#endif
