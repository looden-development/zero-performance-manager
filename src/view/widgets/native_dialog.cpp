#include "native_dialog.h"

namespace view::widgets {

void NativeDialog::build(lv_obj_t* screen, int width, int height) {
    shade_ = lv_obj_create(screen);
    lv_obj_remove_style_all(shade_);
    lv_obj_set_size(shade_, LV_PCT(100), LV_PCT(100));
    lv_obj_remove_flag(shade_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(shade_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(shade_, LV_OPA_60, 0);
    panel = lv_obj_create(shade_);
    lv_obj_remove_style_all(panel);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(panel, width, height);
    lv_obj_center(panel);
    lv_obj_set_style_radius(panel, 6, 0);
    lv_obj_set_style_border_width(panel, 2, 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    show(false);
}

lv_obj_t* NativeDialog::label(int x, int y, int width, const lv_font_t* font) {
    auto* text = lv_label_create(panel);
    lv_label_set_text(text, "");
    lv_obj_set_pos(text, x, y);
    lv_obj_set_width(text, width);
    lv_obj_set_style_text_font(text, font, 0);
    return text;
}

void NativeDialog::style(bool dark, bool warning) {
    const auto colors = palette(dark);
    lv_obj_set_style_bg_color(panel, warning ? lv_color_mix(colors.warning, colors.surface, 24) : colors.surface, 0);
    lv_obj_set_style_border_color(panel, warning ? colors.warning : colors.primary, 0);
    lv_obj_set_style_text_color(panel, colors.text, 0);
}

void NativeDialog::show(bool visible) {
    lv_obj_set_flag(shade_, LV_OBJ_FLAG_HIDDEN, !visible);
}

} // namespace view::widgets
