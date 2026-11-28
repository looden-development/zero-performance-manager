#pragma once

#include "base_screen.h"
#include "native_dialog.h"

namespace screen {

class TuningScreen final : public BaseScreen {
public:
    TuningScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);

private:
    static void clicked(lv_event_t* e);
    void refresh();
    void refresh_video();
    bool video_;
    lv_obj_t* split_bar_{};
    view::widgets::NativeDialog dialog_;
    std::array<lv_obj_t*, 4> actions_{};
    lv_obj_t *active_{}, *boot_{}, *selector_{}, *selection_{}, *detail_{}, *feedback_{};
    lv_obj_t *previous_{}, *next_{}, *title_{}, *body_{}, *accept_{}, *cancel_{};
    void build_content(lv_obj_t* content) override;
};

} // namespace screen
