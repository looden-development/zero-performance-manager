#pragma once

#include "theme.h"

namespace view::widgets {

// Owned by the screen so switching pages also removes its modal hit target.
class NativeDialog {
public:
    void build(lv_obj_t* screen, int width, int height);
    lv_obj_t* label(int x, int y, int width, const lv_font_t* font);
    void style(bool dark, bool warning);
    void show(bool visible);
    lv_obj_t* panel{};
private:
    lv_obj_t* shade_{};
};

} // namespace view::widgets
