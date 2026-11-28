#pragma once

#include "base_screen.h"

namespace screen {

class BatteryScreen final : public BaseScreen {
public:
    BatteryScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);

private:
    void build_content(lv_obj_t* content) override;
    void refresh();
    void update_status_color();
    lv_obj_t *soc_{}, *status_{}, *track_{}, *fill_{};
    std::array<lv_obj_t*, 5> values_{};
};

} // namespace screen
