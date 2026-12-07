// Clean-Room F2 In-Game Settings Overlay (ImGui) for StrangleholdRecomp.
#pragma once

#include <filesystem>
#include <functional>
#include <memory>

#include <rex/gpu/graphics_system.h>
#include <rex/ui/ui_system.h>

#include "config/user_config.h"

namespace stranglehold::ui {

struct SettingsOverlayContext {
  std::filesystem::path config_path;
  config::UserConfig config;
  config::GameLanguage active_language = config::GameLanguage::kEnglish;
  int active_resolution_scale = 1;
  rex::gpu::IGraphicsSystem* graphics = nullptr;
  std::function<void(config::FpsMode)> apply_fps_mode;
  std::function<void()> request_restart;
};

/** Applies Original (30 FPS), 60 FPS, or Unlimited (Experimental) to ReXGlue's GraphicsSettings. */
void ApplyFpsMode(rex::gpu::IGraphicsSystem& graphics, config::FpsMode mode);

/** Registers the shared overlay context used by the F2 overlay factory. */
void SetSettingsOverlayContext(SettingsOverlayContext ctx);

/** Factory compatible with rex::ui::OverlayConfig::create. */
std::unique_ptr<rex::ui::IDialog> CreateSettingsOverlay(rex::ui::IUISystem& ui);

}  // namespace stranglehold::ui
