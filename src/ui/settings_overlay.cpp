// Clean-Room F2 In-Game Settings Overlay (ImGui) for StrangleholdRecomp.
#include "ui/settings_overlay.h"

#include <algorithm>
#include <array>
#include <string>

#include <imgui.h>
#include <rex/logging/log_category.h>

#include "hooks/aspect_hooks.h"
#include "hooks/timing_hooks.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace stranglehold::ui {

namespace {

SettingsOverlayContext g_ctx;

constexpr std::array<config::GameLanguage, 5> kSupportedLanguages = {
    config::GameLanguage::kEnglish,
    config::GameLanguage::kFrench,
    config::GameLanguage::kGerman,
    config::GameLanguage::kSpanish,
    config::GameLanguage::kItalian,
};

constexpr std::array<config::AspectRatioMode, 5> kSupportedAspectRatios = {
    config::AspectRatioMode::kAuto,
    config::AspectRatioMode::k16x9,
    config::AspectRatioMode::k16x10,
    config::AspectRatioMode::k21x9,
    config::AspectRatioMode::k32x9,
};

class SettingsOverlay final : public rex::ui::DialogBase {
 public:
  bool WantsExclusiveInput() const override { return true; }

  bool Draw(ImGuiIO& io) override {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight)) {
      return false;
    }

    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    const float max_w = std::max(280.0f, io.DisplaySize.x - 32.0f);
    ImGui::SetNextWindowSize(ImVec2(std::min(430.0f, max_w), 0.0f), ImGuiCond_Appearing);

    bool open = true;
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize;
    if (ImGui::Begin("StrangleholdRecomp — Einstellungen [F2]", &open, flags)) {
      // Live performance status
      if (g_ctx.graphics != nullptr) {
        const auto stats = g_ctx.graphics->GetFrameStats();
        ImGui::Text("Aktuell: %.1f FPS (%.2f ms)  |  Backend: %s", stats.fps, stats.frame_time_ms,
                    g_ctx.graphics->GetDriverName().c_str());
        ImGui::Separator();
      }

      // 1. Framerate (Original 30 FPS vs 60 FPS vs Unlimited)
      ImGui::Spacing();
      ImGui::TextUnformatted("Framerate (FPS)");
      int fps_idx = 0;
      if (g_ctx.config.fps_mode == config::FpsMode::k60Fps) {
        fps_idx = 1;
      } else if (g_ctx.config.fps_mode == config::FpsMode::kUnlimited) {
        fps_idx = 2;
      }
      bool fps_changed = false;
      if (ImGui::RadioButton("Original (30 FPS)", &fps_idx, 0)) {
        fps_changed = true;
      }
      ImGui::SameLine(200.0f);
      if (ImGui::RadioButton("60 FPS", &fps_idx, 1)) {
        fps_changed = true;
      }
      if (ImGui::RadioButton("Unlimited (Experimental)", &fps_idx, 2)) {
        fps_changed = true;
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Deaktiviert VSync und das FPS-Limit. Kann zu Physik- oder Timing-Effekten fuehren.");
      }
      if (g_ctx.config.fps_mode == config::FpsMode::kUnlimited) {
        ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.25f, 1.0f),
                           "Hinweis: Unbegrenzte FPS koennen Physik-/Timing-Effekte verursachen.");
      }
      if (fps_changed) {
        if (fps_idx == 1) {
          g_ctx.config.fps_mode = config::FpsMode::k60Fps;
        } else if (fps_idx == 2) {
          g_ctx.config.fps_mode = config::FpsMode::kUnlimited;
        } else {
          g_ctx.config.fps_mode = config::FpsMode::kOriginal30;
        }
        if (g_ctx.apply_fps_mode) {
          g_ctx.apply_fps_mode(g_ctx.config.fps_mode);
        }
        SaveNow("Framerate gespeichert.");
      }

      ImGui::Spacing();
      ImGui::Separator();
      ImGui::Spacing();

      // 2. Resolution multiplier (1x 720p .. 4x 5K)
      ImGui::TextUnformatted("Aufloesung (Multiplikator)");
      const char* current_res_label = config::ResolutionScaleLabel(g_ctx.config.resolution_scale);
      ImGui::SetNextItemWidth(-1.0f);
      if (ImGui::BeginCombo("##ResolutionScaleCombo", current_res_label)) {
        for (int scale = 1; scale <= 4; ++scale) {
          const bool selected = (scale == g_ctx.config.resolution_scale);
          if (ImGui::Selectable(config::ResolutionScaleLabel(scale), selected)) {
            if (g_ctx.config.resolution_scale != scale) {
              g_ctx.config.resolution_scale = scale;
              SaveNow("Aufloesung gespeichert (Neustart erforderlich).");
            }
          }
          if (selected) {
            ImGui::SetItemDefaultFocus();
          }
        }
        ImGui::EndCombo();
      }

      ImGui::Spacing();
      ImGui::Separator();
      ImGui::Spacing();

      // 3. Aspect Ratio (Auto / 16:9 / 16:10 / 21:9 / 32:9, Hor+ FOV)
      ImGui::TextUnformatted("Seitenverhaeltnis (Hor+)");
      const char* current_ar_label = config::AspectRatioModeLabel(g_ctx.config.aspect_ratio);
      ImGui::SetNextItemWidth(-1.0f);
      if (ImGui::BeginCombo("##AspectRatioCombo", current_ar_label)) {
        for (const auto mode : kSupportedAspectRatios) {
          const bool selected = (mode == g_ctx.config.aspect_ratio);
          if (ImGui::Selectable(config::AspectRatioModeLabel(mode), selected)) {
            if (g_ctx.config.aspect_ratio != mode) {
              g_ctx.config.aspect_ratio = mode;
              if (g_ctx.apply_aspect_ratio_mode) {
                g_ctx.apply_aspect_ratio_mode(mode);
              }
              SaveNow("Seitenverhaeltnis gespeichert.");
            }
          }
          if (selected) {
            ImGui::SetItemDefaultFocus();
          }
        }
        ImGui::EndCombo();
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Erweitert das horizontale 3D-Sichtfeld (Hor+). 2D-HUD und FMVs koennen bei "
            "Nicht-16:9 gestreckt bleiben.");
      }

      ImGui::Spacing();
      ImGui::Separator();
      ImGui::Spacing();

      // 3. Language selector (En, Fr, De, Es, It)
      ImGui::TextUnformatted("Sprache (En / Fr / De / Es / It)");
      const char* current_label = config::GameLanguageLabel(g_ctx.config.language);
      ImGui::SetNextItemWidth(-1.0f);
      if (ImGui::BeginCombo("##LanguageCombo", current_label)) {
        for (const auto lang : kSupportedLanguages) {
          const bool selected = (lang == g_ctx.config.language);
          if (ImGui::Selectable(config::GameLanguageLabel(lang), selected)) {
            if (g_ctx.config.language != lang) {
              g_ctx.config.language = lang;
              SaveNow("Sprache gespeichert (Neustart erforderlich).");
            }
          }
          if (selected) {
            ImGui::SetItemDefaultFocus();
          }
        }
        ImGui::EndCombo();
      }

      const bool lang_restart_needed = (g_ctx.config.language != g_ctx.active_language);
      const bool res_restart_needed =
          (g_ctx.config.resolution_scale != g_ctx.active_resolution_scale);
      if (lang_restart_needed || res_restart_needed) {
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.25f, 1.0f),
                           "Neustart erforderlich, um Aenderungen anzuwenden:");
        if (res_restart_needed) {
          ImGui::BulletText("Aufloesung: %s",
                            config::ResolutionScaleLabel(g_ctx.config.resolution_scale));
        }
        if (lang_restart_needed) {
          ImGui::BulletText("Sprache: %s", config::GameLanguageLabel(g_ctx.config.language));
        }
        if (g_ctx.request_restart &&
            ImGui::Button("Jetzt neu starten & Aenderungen anwenden", ImVec2(-1.0f, 0.0f))) {
          g_ctx.request_restart();
          open = false;
        }
      }

      if (!status_msg_.empty()) {
        ImGui::Spacing();
        ImGui::TextDisabled("%s", status_msg_.c_str());
      }

      ImGui::Spacing();
      ImGui::Separator();
      ImGui::Spacing();

      if (ImGui::Button("Schliessen (F2 / Esc)", ImVec2(-1.0f, 0.0f))) {
        open = false;
      }
    }
    ImGui::End();
    return open;
  }

 private:
  void SaveNow(const char* ok_msg) {
    if (g_ctx.config_path.empty()) {
      return;
    }
    std::string err;
    if (config::SaveUserConfig(g_ctx.config_path, g_ctx.config, &err)) {
      status_msg_ = ok_msg;
    } else {
      status_msg_ = "Fehler beim Speichern: " + err;
    }
  }

  std::string status_msg_;
};

}  // namespace

void ApplyFpsMode(rex::gpu::IGraphicsSystem& graphics, config::FpsMode mode) {
  auto& gs = graphics.GetSettings();
  if (mode == config::FpsMode::k60Fps) {
    hooks::SetUnlock60Fps(true);
    (void)gs.vsync.Set(true);
    (void)gs.vblank_rate.Set(60.0);
    (void)gs.frame_limit.Set(60.0);
    REXCPU_INFO(
        "FPS mode set to 60 FPS (UE3 30-FPS sleep bypassed, vsync=true, vblank_rate=60Hz, "
        "frame_limit=60)");
  } else if (mode == config::FpsMode::kUnlimited) {
    hooks::SetUnlock60Fps(true);
    (void)gs.vsync.Set(false);
    (void)gs.vblank_rate.Set(0.0);
    (void)gs.frame_limit.Set(0.0);
    REXCPU_INFO(
        "FPS mode set to Unlimited (Experimental) (UE3 30-FPS sleep bypassed, vsync=false, "
        "vblank_rate=0, frame_limit=0)");
  } else {
    hooks::SetUnlock60Fps(false);
    (void)gs.vsync.Set(true);
    (void)gs.vblank_rate.Set(0.0);
    (void)gs.frame_limit.Set(0.0);
    REXCPU_INFO("FPS mode set to Original 30 FPS (UE3 native cap, vsync=true, frame_limit=0)");
  }
}

float ResolveDisplayAspectRatio(rex::ui::IUISystem& ui) {
#ifdef _WIN32
  if (auto nw = ui.GetNativeWindow();
      nw && nw->type == rex::NativeWindow::Type::kWin32 && nw->window != nullptr) {
    RECT rc{};
    if (GetClientRect(static_cast<HWND>(nw->window), &rc)) {
      const int w = rc.right - rc.left;
      const int h = rc.bottom - rc.top;
      if (w > 0 && h > 0) {
        return static_cast<float>(w) / static_cast<float>(h);
      }
    }
  }
#endif
  const auto displays = ui.GetDisplays();
  if (!displays.empty()) {
    const int target_mon = ui.GetSettings().monitor.Get();
    for (const auto& mon : displays) {
      if (mon.index == target_mon && mon.width > 0 && mon.height > 0) {
        return static_cast<float>(mon.width) / static_cast<float>(mon.height);
      }
    }
    if (displays.front().width > 0 && displays.front().height > 0) {
      return static_cast<float>(displays.front().width) /
             static_cast<float>(displays.front().height);
    }
  }
  return 16.0f / 9.0f;
}

void ApplyAspectRatioMode(rex::ui::IUISystem& ui, config::AspectRatioMode mode) {
  const char* rex_ar = config::AspectRatioReXGlueValue(mode);
  (void)ui.GetSettings().aspect_ratio.Set(rex_ar);

  const bool is_auto = (mode == config::AspectRatioMode::kAuto);
  const bool enable_wide = (mode != config::AspectRatioMode::k16x9);
  const char* letterbox = is_auto ? "false" : "true";
  const char* present_aspect = is_auto ? "" : config::AspectRatioModeCode(mode);
  hooks::SetPresentationConfig(enable_wide, is_auto, present_aspect);

  const float target_aspect =
      is_auto ? ResolveDisplayAspectRatio(ui) : config::AspectRatioModeValue(mode);
  hooks::SetTargetAspectRatio(target_aspect);
  REXCPU_INFO(
      "Aspect ratio set to {} (ui.aspect_ratio={}, present_letterbox={}, present_aspect='{}', "
      "target_aspect={:.4f}, hor_plus_scale={:.4f})",
      config::AspectRatioModeLabel(mode), rex_ar, letterbox, present_aspect, target_aspect,
      hooks::GetHorPlusAspectScale());
}

void SetSettingsOverlayContext(SettingsOverlayContext ctx) {
  g_ctx = std::move(ctx);
}

std::unique_ptr<rex::ui::IDialog> CreateSettingsOverlay(rex::ui::IUISystem& /*ui*/) {
  return std::make_unique<SettingsOverlay>();
}

}  // namespace stranglehold::ui
