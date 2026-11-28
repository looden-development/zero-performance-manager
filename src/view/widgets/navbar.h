/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_widget.h"
#include "base_viewmodel.h"
#include "icon_button.h"
#include "linux_input.h"

#include <array>
#include <memory>

namespace view::widgets {

class NavBar : public BaseWidgets {
public:
    NavBar(lv_obj_t* parent, viewmodel::BaseViewModel& view_model);
    ~NavBar() override;

    void build() override;

private:
    viewmodel::BaseViewModel& view_model_;
    std::array<std::unique_ptr<IconButton>, platform::kNavKeyCount> buttons_;
};

} // namespace view::widgets
