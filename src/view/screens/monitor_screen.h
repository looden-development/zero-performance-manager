#pragma once

#include "base_screen.h"
#include "native_dialog.h"
#include "monitor_presentation.h"

#include <array>

namespace screen {

class MonitorScreen final : public BaseScreen {
public:
    MonitorScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);

    bool countdown_visible() const { return progress_ && lv_obj_is_visible(progress_); }

private:
    void build_content(lv_obj_t* content) override;
    void build_history(lv_obj_t* content);
    void refresh();
    void refresh_history(const telemetry::History& history);
    void apply_theme();
    void refresh_countdown(int progress);
    view::widgets::NativeDialog exit_dialog_;
    lv_obj_t *seconds_{}, *progress_{};

    struct Gauge {
        lv_obj_t* card;
        lv_obj_t* value;
        lv_obj_t* bar;
        lv_obj_t* missing_indicator;
        telemetry::Percent utilization;
    };

    std::array<Gauge, telemetry::kCpuCount> gauges_{};
    lv_obj_t *frequency_{}, *temperature_{};
    CpuLoadBand temperature_band_ = CpuLoadBand::Missing;
    struct MemoryRow { lv_obj_t *usage{}, *capacity{}, *remaining{}; };
    std::array<MemoryRow, 2> memory_{};
    void refresh_memory(std::size_t index, const std::optional<telemetry::MemoryUsage>& memory);
    lv_obj_t* chart_{};
    lv_chart_series_t* cpu_series_{};
    lv_chart_series_t* ram_series_{};
    lv_obj_t* cpu_legend_{};
    lv_obj_t* ram_legend_{};
};

} // namespace screen
