// SPDX-License-Identifier: BSD-3-Clause

#include "gow2_shader_screen.h"

#include <algorithm>
#include <chrono>

#include <imgui.h>

#include <rex/platform.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/immediate_drawer.h>
#include <rex/ui/loading_progress.h>
#include <rex/ui/start_picture.h>

#include "gow2_options_overlay.h"
#include "gow2_shader_screen_draw.h"

namespace rex::glue {

namespace {

constexpr float kMeltSeconds = 0.3f;

float NowSeconds() {
  using Clock = std::chrono::steady_clock;
  static const Clock::time_point start = Clock::now();
  return std::chrono::duration<float>(Clock::now() - start).count();
}

class ShaderScreen final : public rex::ui::ImGuiDialog {
 public:
  explicit ShaderScreen(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {}

#if REX_PLATFORM_ANDROID
  // The waiting loop paints it (graphics_system.cpp of the SDK); after that, until the game's first picture, it paints
  // itself.
  bool WantsContinuousPaint() const override { return rex::ui::LoadingProgress() >= 1.0f || full_since_ >= 0.0f; }
#endif

 protected:
  void OnDraw(ImGuiIO& io) override {
    float progress = rex::ui::LoadingProgress();
    if (io.DisplaySize.y <= 0) return;
    const float seconds = NowSeconds();
    float alpha = 1.0f;
    if (progress < 0.0f) {
      if (full_since_ < 0.0f) return;
      // The game's first picture is there: melt into it.
      if (melt_since_ < 0.0f) melt_since_ = seconds;
      alpha = 1.0f - (seconds - melt_since_) / kMeltSeconds;
      if (alpha <= 0.0f) {
        full_since_ = melt_since_ = -1.0f;
        return;
      }
      progress = 1.0f;
    }
    if (alpha < 1.0f) {
    } else if (progress < 1.0f) {
      full_since_ = -1.0f;
    } else if (full_since_ < 0.0f) {
      full_since_ = seconds;
    } else if (seconds - full_since_ > 8.0f) {
      rex::ui::SetLoadingProgress(-1.0f);  // no picture came: do not cover what else there may be
      return;
    }
    const bool spanish = options::MenuLang() == options::Lang::kEs;
    const shader_screen::Words words =
        spanish ? shader_screen::Words{"PREPARANDO SHADERS", "Mantén el juego abierto."}
                : shader_screen::Words{"PREPARING SHADERS", "Please keep the game open."};
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    const int first = draw->VtxBuffer.Size;
    shader_screen::Draw(draw, io.DisplaySize, options::TypewriterFont(),
                        options::OptionsFont(false), progress, seconds, words);
    if (alpha < 1.0f)
      for (int i = first; i < draw->VtxBuffer.Size; ++i)
        draw->VtxBuffer[i].col = gears_style::Fade(draw->VtxBuffer[i].col, alpha);
  }

 private:
  float full_since_ = -1.0f;
  float melt_since_ = -1.0f;
};

class StartPictureDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit StartPictureDialog(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {}

#if REX_PLATFORM_ANDROID
  bool WantsContinuousPaint() const override { return rex::ui::GetStartStage() != rex::ui::StartStage::kOff; }
#endif

 protected:
  void OnDraw(ImGuiIO& io) override {
    using rex::ui::StartStage;
    const StartStage stage = rex::ui::GetStartStage();
    if (stage == StartStage::kOff) {
      texture_.reset();
      return;
    }
    const float seconds = NowSeconds();
    if (since_ < 0.0f) since_ = seconds;
    rex::ui::StartPicture picture;
    if (rex::ui::TakeStartPicture(picture)) Load(picture);
    if (stage == StartStage::kWaiting) texture_.reset();  // the loading picture goes on by itself
    float alpha = 1.0f;
    if (stage == StartStage::kScene) {
      if (melt_since_ < 0.0f) melt_since_ = seconds;
      alpha = 1.0f - (seconds - melt_since_) / kMeltSeconds;
    }
    if (alpha <= 0.0f || (stage == StartStage::kScene && !texture_) || seconds - since_ > 30.0f) {
      rex::ui::SetStartStage(StartStage::kOff);  // the texture goes with the next frame
      return;
    }
    if (!texture_) return;
    const ImVec2 size = io.DisplaySize;
    ImGui::GetBackgroundDrawList()->AddImage(
        reinterpret_cast<ImTextureID>(texture_.get()), {rect_[0] * size.x, rect_[1] * size.y},
        {rect_[2] * size.x, rect_[3] * size.y}, {0, 0}, {1, 1},
        IM_COL32(255, 255, 255, int(255.0f * std::clamp(alpha, 0.0f, 1.0f))));
  }

 private:
  void Load(rex::ui::StartPicture& picture) {
    auto& image = picture.image;
    rex::ui::ImmediateDrawer* drawer = imgui_drawer()->immediate_drawer();
    if (!drawer || !image.width || !image.height || image.stride != size_t(image.width) * 4) return;
    for (size_t i = 3; i < image.data.size(); i += 4) image.data[i] = 255;
    texture_ = drawer->CreateTexture(image.width, image.height, rex::ui::ImmediateTextureFilter::kLinear, false,
                                     image.data.data());
    std::copy(std::begin(picture.rect), std::end(picture.rect), rect_);
  }

  std::unique_ptr<rex::ui::ImmediateTexture> texture_;
  float rect_[4] = {0.0f, 0.0f, 1.0f, 1.0f};
  float since_ = -1.0f;
  float melt_since_ = -1.0f;
};

}  // namespace

std::unique_ptr<rex::ui::ImGuiDialog> CreateShaderScreen(rex::ui::ImGuiDrawer* drawer) {
  if (!drawer) return nullptr;
  return std::make_unique<ShaderScreen>(drawer);
}

std::unique_ptr<rex::ui::ImGuiDialog> CreateStartPicture(rex::ui::ImGuiDrawer* drawer) {
  if (!drawer) return nullptr;
  return std::make_unique<StartPictureDialog>(drawer);
}

}  // namespace rex::glue
