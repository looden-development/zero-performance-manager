#include "tuning_screen.h"

#include "bindings.h"
#include "fonts/display_fonts.h"

#include <algorithm>
#include <fmt/format.h>

namespace screen {
namespace {
std::string range(const cpufreq::Limits& limits) {
    return fmt::format("{} · {}–{} MHz", limits.governor, limits.min_khz / 1000, limits.max_khz / 1000);
}
bool fits(const char* text, const lv_font_t* font, int width) {
    lv_point_t measured{};
    lv_text_get_size(&measured, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return measured.x <= width;
}
} // namespace

TuningScreen::TuningScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets), video_(view_model.current_page() == model::AppPage::VideoMem) {
    init();
}

void TuningScreen::build_content(lv_obj_t* content) {
    auto* theme = view_model().dark_mode_subject();
    const auto label = [&](lv_obj_t* parent, int x, int y, const char* text, const lv_font_t* font) {
        auto* obj = lv_label_create(parent);
        lv_label_set_text(obj, text);
        lv_obj_set_style_text_font(obj, font, 0);
        lv_obj_set_pos(obj, x, y);
        reactive::bind_theme(obj, theme, reactive::ThemeRole::Text);
        return obj;
    };
    const auto panel = [&](int x, int y, int w, int h) {
        auto* obj = lv_obj_create(content);
        lv_obj_remove_style_all(obj);
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_pos(obj, x, y);
        lv_obj_set_size(obj, w, h);
        reactive::bind_theme(obj, theme, reactive::ThemeRole::Button);
        lv_obj_set_style_radius(obj, 4, 0);
        lv_obj_set_style_border_width(obj, 1, 0);
        lv_obj_set_style_pad_all(obj, 0, 0);
        return obj;
    };
    active_ = label(content, 8, 0, "", &zpm_montserrat_13);
    boot_ = label(content, 8, 15, "", &zpm_montserrat_13);
    selector_ = panel(6, 32, 308, 31);
    lv_obj_remove_flag(selector_, LV_OBJ_FLAG_CLICKABLE);
    previous_ = label(selector_, 6, 5, LV_SYMBOL_LEFT, &lv_font_montserrat_12);
    next_ = label(selector_, 286, 5, LV_SYMBOL_RIGHT, &lv_font_montserrat_12);
    for (auto* arrow : {previous_, next_}) {
        lv_obj_add_flag(arrow, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(arrow, clicked, LV_EVENT_CLICKED, this);
    }
    selection_ = label(selector_, 0, 0, "", &zpm_montserrat_13);
    detail_ = label(selector_, 0, 0, "", &zpm_montserrat_11);
    lv_obj_align(selection_, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_align(detail_, LV_ALIGN_BOTTOM_MID, 0, 0);
    constexpr std::array labels{"Apply now", "Set boot profile", "Disable boot profile", "Restore Default"};
    constexpr std::array video_labels{"Save for next boot", "Restore Default"};
    for (unsigned i=0; i<(video_ ? video_labels.size() : actions_.size()); ++i) {
        auto* obj = actions_[i] = panel(6+156*(i%2), 65+21*(i/2), 152, 20);
        auto* text = label(obj, 0, 0, video_ ? video_labels[i] : labels[i], &lv_font_montserrat_12);
        lv_obj_center(text);
        lv_obj_add_event_cb(obj, clicked, LV_EVENT_CLICKED, this);
    }
    if (video_) {
        split_bar_ = lv_bar_create(content);
        lv_obj_set_pos(split_bar_, 8, 92);
        lv_obj_set_size(split_bar_, 304, 6);
        lv_bar_set_range(split_bar_, 0, 512);
    }
    feedback_ = label(content, 8, 107, "", &zpm_montserrat_11);
    dialog_.build(root(), 290, 140);
    title_ = dialog_.label(12, 9, 260, &zpm_montserrat_15);
    body_ = dialog_.label(12, 36, 260, &zpm_montserrat_13);
    accept_ = dialog_.label(12, 89, 260, &zpm_montserrat_13);
    cancel_ = dialog_.label(12, 111, 260, &zpm_montserrat_13);
    for (auto* action : {accept_, cancel_}) {
        lv_obj_add_flag(action, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(action, clicked, LV_EVENT_CLICKED, this);
    }
    lv_label_set_text(cancel_, "Esc to cancel.");
    if (video_) view_model().video().open();
    else view_model().tuning().open();
    const auto update = [](lv_observer_t* o, lv_subject_t*) {
        static_cast<TuningScreen*>(lv_observer_get_user_data(o))->refresh();
    };
    reactive::observe_obj(content, video_ ? view_model().video().changed() : view_model().tuning().changed(), update, this);
    reactive::observe_obj(content, theme, update, this);
}

void TuningScreen::clicked(lv_event_t* e) {
    auto& self = *static_cast<TuningScreen*>(lv_event_get_user_data(e));
    const auto* obj = lv_event_get_current_target(e);
    if (self.video_) {
        auto& video = self.view_model().video();
        if (obj == self.accept_) video.confirm();
        else if (obj == self.cancel_) video.cancel();
        else if (obj == self.previous_ || obj == self.next_) {
            auto count = platform::video_sizes.size();
            video.select((video.index() + (obj == self.next_ ? 1 : count-1)) % count);
        } else if (obj == self.actions_[0]) video.activate(viewmodel::VideoTuning::Save);
        else if (obj == self.actions_[1]) video.activate(viewmodel::VideoTuning::Default);
        return;
    }
    auto& tuning = self.view_model().tuning();
    if (obj == self.accept_) tuning.confirm();
    else if (obj == self.cancel_) tuning.cancel();
    else if (obj == self.previous_ || obj == self.next_) {
        const auto count = cpufreq::profiles.size();
        tuning.select((tuning.index() + (obj == self.next_ ? 1 : count-1)) % count);
    } else {
        for (unsigned i=0; i<self.actions_.size(); ++i)
            if (obj == self.actions_[i]) tuning.activate(static_cast<viewmodel::CpuTuning::Control>(i+1));
    }
}

void TuningScreen::refresh() {
    if (video_) { refresh_video(); return; }
    using Tuning = viewmodel::CpuTuning;
    const auto& tuning = view_model().tuning();
    const auto& policy = tuning.policy();
    const auto& selected = tuning.selected();
    const bool dark = view_model().is_dark_mode();
    const auto colors = view::palette(dark);
    const auto neutral = lv_color_hex(dark ? 0x9aabba : 0x626974); // Monitor missing-reading color
    const auto active = policy ? fmt::format("Active: {}   /   {}  {}-{} MHz", tuning.active_name(),
        policy->current.governor, policy->current.min_khz/1000, policy->current.max_khz/1000) : "Active: N/A";
    lv_label_set_text(active_, active.c_str());
    lv_obj_set_style_text_font(active_, fits(active.c_str(), &zpm_montserrat_13, 304) ? &zpm_montserrat_13 : &zpm_montserrat_11, 0);
    lv_obj_set_style_text_color(active_, policy ? colors.primary : neutral, 0);
    const auto& boot = tuning.boot_state();
    const char* saved = boot.saved ? boot.saved->name : boot.readable ? "Disabled" : "N/A";
    lv_label_set_text_fmt(boot_, "Boot: %s", saved);
    lv_obj_set_style_text_color(boot_, boot.saved ? colors.info : neutral, 0);
    lv_label_set_text_fmt(selection_, "Selected: %s", selected.name);
    lv_label_set_text(detail_, range(selected.limits).c_str());
    lv_obj_set_style_border_color(selector_, tuning.focus()==Tuning::Control::Profile ? colors.info : colors.border, 0);
    for (unsigned i=0; i<actions_.size(); ++i) {
        auto control = static_cast<Tuning::Control>(i+1);
        bool enabled = tuning.enabled(control);
        auto* obj = actions_[i];
        lv_obj_set_flag(obj, LV_OBJ_FLAG_CLICKABLE, enabled);
        lv_obj_set_style_border_color(obj, control == tuning.focus() ? colors.info : colors.border, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(obj,0), enabled ? colors.text : neutral, 0);
    }
    const char* feedback = tuning.status();
    if (!*feedback) feedback = boot.manageable ? "Z/C  Left/right     F/X  Up/down     Enter  Select" : "Boot controls unavailable";
    lv_obj_set_style_text_font(feedback_, fits(feedback, &zpm_montserrat_11, 304) ? &zpm_montserrat_11 : &lv_font_montserrat_10, 0);
    lv_label_set_text(feedback_, feedback);

    dialog_.show(tuning.confirming());
    if (!tuning.confirming()) return;
    const bool restore = tuning.dialog() == Tuning::Dialog::Restore;
    const bool save = tuning.dialog() == Tuning::Dialog::SetBoot;
    const bool disable = tuning.dialog() == Tuning::Dialog::DisableBoot;
    const bool warn = !restore && !disable && (tuning.index() == 3 || tuning.index() == 4);
    dialog_.style(dark, warn);
    const auto title = restore ? std::string("Restore Default?") :
        disable ? "Disable boot profile?" : fmt::format("{}{} {}?", warn ? LV_SYMBOL_WARNING "  " : "", save ? "Save" : "Apply", selected.name);
    lv_label_set_text(title_, title.c_str());
    lv_obj_set_style_text_color(title_, warn ? (dark ? colors.warning : lv_color_hex(0x845000)) : colors.text, 0);
    const auto& profile = restore ? *cpufreq::find_profile("balanced") : selected;
    auto body = range(profile.limits);
    if (restore) body = std::string("Disable boot profile and apply Balanced.\n") + body;
    if (disable) body = "Leave the runtime CPU profile unchanged.";
    if (save) body = "Use this profile at system startup.\n" + body;
    if (warn) body = "Higher CPU temperatures and increased battery drain may occur.";
    lv_label_set_text(body_, body.c_str());
    lv_label_set_text(accept_, restore ? "Press Enter to apply default settings." : save ? "Press Enter to save for startup." : disable ? "Press Enter to disable." : "Press Enter to apply.");
}

void TuningScreen::refresh_video() {
    using Video = viewmodel::VideoTuning;
    const auto& vm = view_model().video();
    const auto state = vm.state();
    const bool dark = view_model().is_dark_mode();
    const auto colors = view::palette(dark);
    const auto reading = [](int mib) -> std::string {
        if (!mib) return "N/A";
        if (mib < 0) return "Unsupported";
        const auto& sizes = platform::video_sizes;
        if (std::find(sizes.begin(), sizes.end(), mib) == sizes.end()) return fmt::format("{} MiB (unsupported)", mib);
        return fmt::format("{} MiB", mib);
    };
    lv_label_set_text(active_, fmt::format("Active GPU: {}", reading(state.active)).c_str());
    lv_label_set_text(boot_, fmt::format("Configured: {}{}", reading(state.configured),
        vm.reboot_required() ? "   ·   Reboot required" : "").c_str());
    lv_obj_set_style_text_color(active_, state.active > 0 ? colors.primary : colors.text_disabled, 0);
    lv_obj_set_style_text_color(boot_, state.configured > 0 ? colors.info : colors.text_disabled, 0);
    constexpr std::array names{"Limited mode","RAM priority","Balanced memory","GPU priority","Default"};
    lv_label_set_text(selection_, fmt::format("Selected: {} MiB  ·  {}", vm.selected(), names[vm.index()]).c_str());
    lv_label_set_text(detail_, fmt::format("GPU {} MiB   /   ARM {} MiB", vm.selected(), 512-vm.selected()).c_str());
    lv_bar_set_value(split_bar_, vm.selected(), LV_ANIM_OFF);
    lv_obj_set_style_bg_color(split_bar_, colors.border, LV_PART_MAIN);
    lv_obj_set_style_bg_color(split_bar_, colors.info, LV_PART_INDICATOR);
    lv_obj_set_style_border_color(selector_, vm.focus() == Video::Selector ? colors.info : colors.border, 0);
    for (unsigned i=0; i<2; ++i) {
        auto obj = actions_[i];
        lv_obj_set_flag(obj, LV_OBJ_FLAG_CLICKABLE, vm.enabled());
        lv_obj_set_style_border_color(obj, vm.focus() == static_cast<Video::Control>(i+1) ? colors.info : colors.border, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(obj,0), vm.enabled() ? colors.text : colors.text_disabled, 0);
    }
    lv_obj_set_flag(split_bar_, LV_OBJ_FLAG_HIDDEN, vm.held());
    lv_obj_set_y(feedback_, vm.held() ? 87 : 107);
    lv_obj_set_width(feedback_, 304);
    lv_label_set_text(feedback_, vm.held() ? "Uncertain save. Preserve backup.\nAsk admin to inspect before retry or reboot." :
        *vm.status() ? vm.status() : !vm.enabled() ? "Read-only: unavailable or unsupported" :
        USE_DESKTOP ? "Simulation   ·   Enter to select" : "Z/C  Left/right     F/X  Up/down     Enter  Select");
    lv_obj_set_style_text_color(feedback_, vm.held() ? colors.error : colors.text, 0);
    dialog_.show(vm.confirming());
    if (!vm.confirming()) return;
    const bool restore = vm.dialog() == Video::Default;
    const bool limited = !restore && vm.selected() == 16;
    dialog_.style(dark, false);
    if (limited) lv_obj_set_style_border_color(dialog_.panel, colors.error, 0);
    lv_obj_set_style_text_color(title_, limited ? colors.error : colors.text, 0);
    lv_label_set_text(title_, restore ? "Restore VideoMem Default?" :
        fmt::format("{}Save {} MiB?", limited ? LV_SYMBOL_WARNING "  " : "", vm.selected()).c_str());
    lv_label_set_text(body_, limited ? "Camera unavailable on tested OS. Other multimedia features may be limited." :
        restore ? "Set only GPU memory to 128 MiB for the next boot." : "Use the selected GPU memory at the next boot.");
    lv_label_set_text(accept_, "Press Enter to confirm.");
}

} // namespace screen
