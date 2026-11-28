#pragma once

#include "base_screen.h"

namespace screen {
class EnergyScreen final : public BaseScreen {
public:
    EnergyScreen(viewmodel::BaseViewModel& vm, app::AssetManager& assets);
private:
    void build_content(lv_obj_t* content) override;
    void refresh();
    void update_time_panel();
    lv_obj_t *power_{}, *mode_{}, *average_{}, *time_title_{}, *runtime_{}, *hint_{}, *session_{};
    lv_obj_t *upper_{}, *lower_{}, *chart_{};
    lv_chart_series_t* series_{};
    std::optional<telemetry::Clock::time_point> rendered_;
};
} // namespace screen
