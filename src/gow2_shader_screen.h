// SPDX-License-Identifier: BSD-3-Clause
//
// "Preparing shaders" with a progress bar while the start waits for them (rex/ui/loading_progress.h).
#pragma once

#include <memory>

namespace rex::ui {
class ImGuiDialog;
class ImGuiDrawer;
}  // namespace rex::ui

namespace rex::glue {

std::unique_ptr<rex::ui::ImGuiDialog> CreateShaderScreen(rex::ui::ImGuiDrawer* drawer);
// The loading picture melting into the title (rex/ui/start_picture.h). Create it before the touch controls, so that it
// lies under them.
std::unique_ptr<rex::ui::ImGuiDialog> CreateStartPicture(rex::ui::ImGuiDrawer* drawer);

}  // namespace rex::glue
