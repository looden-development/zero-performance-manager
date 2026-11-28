/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "titlebar.h"

#include "bindings.h"
#include "fonts/display_fonts.h"
#include "theme.h"

namespace view::widgets {

TitleBar::TitleBar(lv_obj_t* parent, viewmodel::BaseViewModel& view_model)
    : BaseWidgets(parent), view_model_(view_model) {}

void TitleBar::build() {
    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_set_size(core_obj_, kScreenWidth, kTitleBarHeight);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);
    reactive::bind_theme(core_obj_, view_model_.dark_mode_subject(), reactive::ThemeRole::Bar);
    lv_obj_set_style_border_side(core_obj_, LV_BORDER_SIDE_BOTTOM, 0);

    auto* title = lv_label_create(core_obj_);
    lv_label_set_text(title, view_model_.current_page() == model::AppPage::Monitor ? "Zero Performance Manager" : "Zero Performance");
    lv_obj_set_style_text_font(title, &zpm_montserrat_13, 0);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 6, 0);
    reactive::bind_theme(title, view_model_.dark_mode_subject(), reactive::ThemeRole::Text);

    auto* source = lv_label_create(core_obj_);
    if (view_model_.current_page() == model::AppPage::Monitor) {
        auto& tuning = view_model_.tuning();
        tuning.refresh_policy(false);
        lv_obj_set_style_text_font(source, &lv_font_montserrat_12, 0);
        reactive::observe_obj(source, tuning.changed(), [](lv_observer_t* o, lv_subject_t*) {
            auto* label = lv_observer_get_target_obj(o);
            auto* state = static_cast<viewmodel::CpuTuning*>(lv_observer_get_user_data(o));
            lv_label_set_text_fmt(label, USE_DESKTOP ? "Sim: %s" : "Active: %s", state->active_name());
        }, &tuning);
    } else {
        lv_label_set_text(source, view_model_.current_page() == model::AppPage::Battery ? "Battery 1/2" :
                                  view_model_.current_page() == model::AppPage::Energy ? "Energy 2/2" :
                                  view_model_.current_page() == model::AppPage::VideoMem ? "VideoMem 2/2" : "Tuning 1/2");
        lv_obj_set_style_text_font(source, &lv_font_montserrat_10, 0);
    }
    lv_obj_align(source, LV_ALIGN_RIGHT_MID, -8, 0);
    reactive::bind_theme(source, view_model_.dark_mode_subject(), reactive::ThemeRole::Text);
}

} // namespace view::widgets
