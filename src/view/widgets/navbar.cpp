/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "navbar.h"

#include "bindings.h"
#include "theme.h"

namespace view::widgets {

NavBar::NavBar(lv_obj_t* parent, viewmodel::BaseViewModel& view_model)
    : BaseWidgets(parent), view_model_(view_model) {}

NavBar::~NavBar() {
    for (std::size_t i = 0; i < buttons_.size(); ++i) {
        if (buttons_[i]) {
            platform::unregister_nav_button(i, buttons_[i]->root());
        }
    }
}

void NavBar::build() {
    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_set_size(core_obj_, kScreenWidth, kNavBarHeight);
    lv_obj_align(core_obj_, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(core_obj_, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(core_obj_, 0, 0);
    lv_obj_set_flex_align(core_obj_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    reactive::bind_theme(core_obj_, view_model_.dark_mode_subject(), reactive::ThemeRole::Bar);
    lv_obj_set_style_border_side(core_obj_, LV_BORDER_SIDE_TOP, 0);

    const auto add_button = [this](std::size_t index, const char* text, bool selected, lv_event_cb_t callback) {
        const auto light = palette(false);
        const auto dark = palette(true);
        auto& button = buttons_[index];
        button = std::make_unique<IconButton>(core_obj_, view_model_, kScreenWidth / buttons_.size(), kNavBarHeight - 2, text,
                                              &lv_font_montserrat_10,
                                              selected ? light.primary : light.text,
                                              selected ? dark.primary : dark.text,
                                              callback, &view_model_, selected);
        button->build();
        platform::register_nav_button(index, button->root());
    };

    add_button(0, "4  Monitor", view_model_.current_page() == model::AppPage::Monitor, [](lv_event_t* event) {
        auto& vm = *static_cast<viewmodel::BaseViewModel*>(lv_event_get_user_data(event));
        vm.show_page(model::AppPage::Monitor);
    });
    add_button(1, "6  Theme", false, [](lv_event_t* event) {
        auto& vm = *static_cast<viewmodel::BaseViewModel*>(lv_event_get_user_data(event));
        vm.toggle_dark_mode();
    });
    const auto page = view_model_.current_page();
    const bool cpu = page == model::AppPage::Tuning, video = page == model::AppPage::VideoMem;
    add_button(2, cpu ? "8 VideoMem >" : video ? "8 CPU <" : "8  Tuning", cpu || video, [](lv_event_t* event) {
        auto& vm = *static_cast<viewmodel::BaseViewModel*>(lv_event_get_user_data(event));
        vm.show_page(vm.current_page() == model::AppPage::Tuning ? model::AppPage::VideoMem : model::AppPage::Tuning);
    });
    const bool battery = page == model::AppPage::Battery;
    const bool energy = page == model::AppPage::Energy;
    add_button(3, battery ? "9  Energy >" : energy ? "9  Battery <" : "9  Battery", battery || energy, [](lv_event_t* event) {
        auto& vm = *static_cast<viewmodel::BaseViewModel*>(lv_event_get_user_data(event));
        vm.show_page(vm.current_page() == model::AppPage::Battery ? model::AppPage::Energy : model::AppPage::Battery);
    });
}

} // namespace view::widgets
