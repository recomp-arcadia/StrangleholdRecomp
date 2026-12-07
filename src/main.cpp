// stranglehold - ReXGlue Recompiled Project (Clean-Room Host)

#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <rex/app/title_app.h>
#include <rex/filesystem/file_system.h>
#include <rex/filesystem/mount.h>
#include <rex/gpu/graphics_system.h>
#include <rex/input_keys.h>
#include <rex/kernel/kernel_settings.h>
#include <rex/kernel/title_paths.h>
#include <rex/logging/log_category.h>
#include <rex/path_settings.h>
#include <rex/ui/ui_event.h>
#include <rex/ui/ui_system.h>

#include "assets/asset_manager.h"
#include "config/user_config.h"
#include "generated/default/stranglehold_init.h"
#include "hooks/aspect_hooks.h"
#include "platform/platform_paths.h"
#include "ui/settings_overlay.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace {

struct LaunchOptions {
  std::filesystem::path config_path;
  std::filesystem::path cli_game_path;
  std::filesystem::path data_dir;
  bool config_explicit = false;
  bool recomp_launcher = false;
  bool no_wizard = false;
  bool check_assets_only = false;
  bool help_or_version = false;
  rex::CLIArgList forwarded_args;
};

std::optional<std::string> GetEnvString(const char* name) {
#ifdef _WIN32
  char* buf = nullptr;
  std::size_t len = 0;
  if (_dupenv_s(&buf, &len, name) == 0 && buf != nullptr) {
    std::string val(buf);
    std::free(buf);
    if (!val.empty()) return val;
  }
  return std::nullopt;
#else
  if (const char* v = std::getenv(name); v != nullptr && *v != '\0') {
    return std::string(v);
  }
  return std::nullopt;
#endif
}

bool MatchFlagValue(std::span<const std::string> raw, std::size_t& idx, std::string_view flag,
                    std::string& out_value) {
  const std::string& arg = raw[idx];
  if (arg == flag && idx + 1 < raw.size()) {
    out_value = raw[++idx];
    return true;
  }
  if (arg.size() > flag.size() + 1 && arg.compare(0, flag.size(), flag) == 0 &&
      arg[flag.size()] == '=') {
    out_value = arg.substr(flag.size() + 1);
    return true;
  }
  return false;
}

LaunchOptions ParseLaunchOptions(const rex::CLIArgList& args) {
  LaunchOptions opts;
  opts.config_path = stranglehold::config::DefaultConfigPath();

  if (auto rl = GetEnvString("RECOMPLAUNCHER"); rl && *rl == "1") {
    opts.recomp_launcher = true;
  }
  if (auto rl_data = GetEnvString("RECOMPLAUNCHER_DATA")) {
    opts.data_dir = std::filesystem::path(*rl_data);
  }

  const auto raw = args.GetAll();
  std::vector<std::string> forwarded;
  forwarded.reserve(raw.size());

  for (std::size_t i = 0; i < raw.size(); ++i) {
    const std::string& arg = raw[i];
    std::string val;
    if (MatchFlagValue(raw, i, "--config", val)) {
      opts.config_path = std::filesystem::path(val);
      opts.config_explicit = true;
    } else if (MatchFlagValue(raw, i, "--game-path", val) || MatchFlagValue(raw, i, "--game", val)) {
      opts.cli_game_path = std::filesystem::path(val);
    } else if (MatchFlagValue(raw, i, "--data", val)) {
      opts.data_dir = std::filesystem::path(val);
    } else if (arg == "--no-wizard") {
      opts.no_wizard = true;
    } else if (arg == "--check-assets") {
      opts.check_assets_only = true;
    } else {
      if (arg == "--help" || arg == "-h" || arg == "--version") {
        opts.help_or_version = true;
      }
      forwarded.push_back(arg);
    }
  }

  if (!opts.data_dir.empty() && !opts.config_explicit) {
    opts.config_path = opts.data_dir / "config.toml";
  }

  opts.forwarded_args = rex::CLIArgList::Parse(forwarded);
  return opts;
}

void ShowUserErrorMessage(const std::string& msg, bool allow_gui_dialog) {
  std::fprintf(stderr, "\n%s\n", msg.c_str());
  std::fflush(stderr);
#ifdef _WIN32
  if (allow_gui_dialog) {
    MessageBoxA(nullptr, msg.c_str(), "StrangleholdRecomp — Spieldateien erforderlich",
                MB_OK | MB_ICONERROR);
  }
#else
  (void)allow_gui_dialog;
#endif
}

}  // namespace

class StrangleholdApp : public rex::app::TitleApp {
 public:
  StrangleholdApp() : TitleApp("stranglehold", kPPCImageConfig) {}

  void SetPreparedAssets(stranglehold::assets::PreparedAssets assets,
                         std::filesystem::path config_path) {
    prepared_assets_ = std::move(assets);
    config_path_ = std::move(config_path);
  }

  void SetDataDir(std::filesystem::path data_dir) { data_dir_ = std::move(data_dir); }

 protected:
  rex::Result<void> OnConfigure(rex::SettingsRegistry& settings) override {
    if (auto res = TitleApp::OnConfigure(settings); !res) {
      return res;
    }
    if (!data_dir_.empty()) {
      if (auto root_res = this->root.Set(data_dir_); !root_res) {
        return root_res;
      }
      if (auto cache_res = REX_PATHS().cache_root.Set(data_dir_ / "cache" / "shaders");
          !cache_res) {
        return cache_res;
      }
    } else {
#if defined(__linux__)
      if (this->root.Get().empty()) {
        const auto base_dir = stranglehold::platform::GetPortableOrXdgBaseDir();
        if (auto root_res = this->root.Set(base_dir); !root_res) {
          return root_res;
        }
        if (REX_PATHS().cache_root.Get().empty()) {
          if (auto cache_res = REX_PATHS().cache_root.Set(base_dir / "cache" / "shaders");
              !cache_res) {
            return cache_res;
          }
        }
      } else if (REX_PATHS().cache_root.Get().empty()) {
        (void)REX_PATHS().cache_root.Set("{app.root}/cache");
      }
#else
      if (REX_PATHS().cache_root.Get().empty()) {
        (void)REX_PATHS().cache_root.Set("{app.root}/cache");
      }
#endif
    }
    if (prepared_assets_.ok) {
      if (!prepared_assets_.host_game_root.empty()) {
        if (auto set_res =
                GetTitleRuntime().GetTitlePaths().game_root.Set(prepared_assets_.host_game_root);
            !set_res) {
          return set_res;
        }
      }
      (void)GetTitleRuntime().GetKernelSettings().user_language.Set(
          static_cast<rex::u32>(prepared_assets_.config.language));

      const int scale =
          stranglehold::config::ClampResolutionScale(prepared_assets_.config.resolution_scale);
      const std::string scale_str = std::to_string(scale);
      (void)settings.SetText(rex::SettingLayer::kTitle, "gpu.resolution_scale_x", scale_str);
      (void)settings.SetText(rex::SettingLayer::kTitle, "gpu.resolution_scale_y", scale_str);
      (void)settings.SetText(
          rex::SettingLayer::kTitle, "ui.aspect_ratio",
          stranglehold::config::AspectRatioReXGlueValue(prepared_assets_.config.aspect_ratio));
      // Boot at 16:9 so intro Bink videos and the main menu are not stretched;
      // aspect_hooks switches to wide Hor+ automatically when 3D gameplay renders.
      (void)settings.SetText(rex::SettingLayer::kTitle, "gpu.xenos.present_letterbox", "true");
      (void)settings.SetText(rex::SettingLayer::kTitle, "gpu.xenos.present_aspect", "16:9");
    }
    return rex::Ok();
  }

  rex::Result<void> OnInit() override {
    if (auto res = TitleApp::OnInit(); !res) {
      return res;
    }
    if (prepared_assets_.ok) {
#if defined(__linux__)
      REXCPU_INFO("Linux runtime active: GPU={}, SteamDeck={}", GetGraphics().GetDriverName(),
                  stranglehold::platform::IsSteamDeckEnvironment() ? "yes (1280x800 Gamescope)"
                                                                   : "no");
#endif
      stranglehold::ui::ApplyFpsMode(GetGraphics(), prepared_assets_.config.fps_mode);
      active_aspect_ratio_mode_ = prepared_assets_.config.aspect_ratio;
      stranglehold::ui::ApplyAspectRatioMode(GetUI(), active_aspect_ratio_mode_);

      ui_event_listener_ = std::make_unique<AspectResizeListener>(*this);
      ui_event_guard_ = GetUI().AddEventListener(*ui_event_listener_);

      stranglehold::ui::SettingsOverlayContext ctx;
      ctx.config_path = config_path_;
      ctx.config = prepared_assets_.config;
      ctx.active_language = prepared_assets_.config.language;
      ctx.active_resolution_scale =
          stranglehold::config::ClampResolutionScale(prepared_assets_.config.resolution_scale);
      ctx.graphics = &GetGraphics();
      ctx.apply_fps_mode = [this](stranglehold::config::FpsMode mode) {
        stranglehold::ui::ApplyFpsMode(this->GetGraphics(), mode);
      };
      ctx.apply_aspect_ratio_mode = [this](stranglehold::config::AspectRatioMode mode) {
        this->active_aspect_ratio_mode_ = mode;
        stranglehold::ui::ApplyAspectRatioMode(this->GetUI(), mode);
      };
      ctx.request_restart = [this]() { this->RequestRestart(); };
      stranglehold::ui::SetSettingsOverlayContext(std::move(ctx));

      static constexpr std::array<rex::ui::OverlayConfig, 1> kOverlays = {{
          {
              "stranglehold_settings",
              rex::KeyChord{rex::VirtualKey::kF2, rex::KeyModifiers::kNone},
              &stranglehold::ui::CreateSettingsOverlay,
          },
      }};
      if (auto ov_res = GetUI().AddOverlays(kOverlays); !ov_res) {
        REXCPU_WARN("Failed to register F2 settings overlay");
      } else {
        REXCPU_INFO(
            "Registered F2 settings overlay (language={}, fps_mode={}, aspect_ratio={}, "
            "resolution={})",
            stranglehold::config::GameLanguageLabel(prepared_assets_.config.language),
            stranglehold::config::FpsModeLabel(prepared_assets_.config.fps_mode),
            stranglehold::config::AspectRatioModeLabel(prepared_assets_.config.aspect_ratio),
            stranglehold::config::ResolutionScaleLabel(
                prepared_assets_.config.resolution_scale));
      }
    }
    return rex::Ok();
  }

  rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
    if (auto res = TitleApp::OnTitleLaunch(title); !res) {
      return res;
    }

    auto& fs = title.GetFileSystem();
    if (!prepared_assets_.disc_image_iso.empty()) {
      // ReXGlue resolves mounts in table order ("first matching mount owns a path").
      // \Device\Harddisk0\Partition1 MUST remain ahead of \Device\Harddisk0 (kNull),
      // so we preserve the full mount order when swapping Partition1 to kDiscImage.
      constexpr std::string_view kGameDevice = "\\Device\\Harddisk0\\Partition1";
      auto existing_mounts = fs.GetMounts();
      bool replaced = false;
      for (auto& entry : existing_mounts) {
        if (entry.path == kGameDevice) {
          entry.type = rex::filesystem::ProviderType::kDiscImage;
          entry.source = prepared_assets_.disc_image_iso;
          entry.flags = rex::filesystem::MountFlags::kNone;
          replaced = true;
        }
      }
      if (replaced) {
        for (const auto& entry : existing_mounts) {
          (void)fs.Unmount(entry.path);
        }
        bool all_ok = true;
        for (const auto& entry : existing_mounts) {
          if (auto mount_res = fs.Mount(entry); !mount_res) {
            all_ok = false;
            REXCPU_WARN("Failed to remount '{}' -> '{}'", entry.path, entry.source.string());
          }
        }
        if (all_ok) {
          REXCPU_INFO("Mounted Stranglehold ISO directly at {} (game:\\ and d:\\): {}",
                      kGameDevice, prepared_assets_.disc_image_iso.string());
        } else {
          REXCPU_WARN("Restoring standard host directory mounts at '{}'",
                      prepared_assets_.host_game_root.string());
          (void)fs.ConfigureStandardMounts(prepared_assets_.host_game_root, {},
                                           rex::filesystem::MountFlags::kNone);
        }
      }
    }

    for (const auto& m : fs.GetMounts()) {
      REXCPU_INFO("Active VFS mount: {} -> '{}' (provider={})", m.path, m.source.string(),
                  static_cast<int>(m.type));
    }
    return rex::Ok();
  }

  void OnRelease() override {
    ui_event_guard_.Reset();
    ui_event_listener_.reset();
    TitleApp::OnRelease();
  }

 private:
  class AspectResizeListener final : public rex::ui::IUIEventListener {
   public:
    explicit AspectResizeListener(StrangleholdApp& app) : app_(app) {}
    void OnUIEvent(const rex::ui::UIEvent& event) override {
      if (app_.active_aspect_ratio_mode_ != stranglehold::config::AspectRatioMode::kAuto) {
        return;
      }
      const auto t = event.GetType();
      if (t == rex::ui::UIEvent::Type::kResize || t == rex::ui::UIEvent::Type::kMonitorUpdate ||
          t == rex::ui::UIEvent::Type::kOpened) {
        stranglehold::hooks::SetTargetAspectRatio(
            stranglehold::ui::ResolveDisplayAspectRatio(app_.GetUI()));
      }
    }
    void OnInputEvent(rex::InputEvent& /*event*/) override {}

   private:
    StrangleholdApp& app_;
  };

  stranglehold::assets::PreparedAssets prepared_assets_;
  std::filesystem::path config_path_;
  std::filesystem::path data_dir_;
  stranglehold::config::AspectRatioMode active_aspect_ratio_mode_ =
      stranglehold::config::AspectRatioMode::k16x9;
  std::unique_ptr<AspectResizeListener> ui_event_listener_;
  rex::ScopeGuard ui_event_guard_;
};

static int StrangleholdMain(StrangleholdApp& app, const rex::CLIArgList& args) {
  LaunchOptions opts = ParseLaunchOptions(args);

  if (opts.help_or_version) {
    if (app.Init(opts.forwarded_args)) {
      app.Run();
    }
    return app.Shutdown();
  }

  const bool allow_wizard = !opts.no_wizard && !opts.check_assets_only && !opts.recomp_launcher;
  auto prepared = stranglehold::assets::PrepareUserAssets(opts.config_path, opts.cli_game_path,
                                                          allow_wizard);
  if (!prepared.ok) {
    ShowUserErrorMessage(prepared.user_message, allow_wizard);
    return 2;
  }

  if (opts.check_assets_only) {
    std::fprintf(stdout,
                 "[assets] OK: source='%s'\n"
                 "[assets] host_game_root='%s'\n"
                 "[assets] disc_image_iso='%s'\n"
                 "[assets] default.xex SHA-256=%s (%s)\n"
                 "[assets] CookedXenon=.xxx count=%zu, Movies=.bik count=%zu\n",
                 prepared.validation.resolved_source.string().c_str(),
                 prepared.host_game_root.string().c_str(),
                 prepared.disc_image_iso.string().c_str(),
                 prepared.validation.xex_sha256.c_str(),
                 prepared.validation.matched_edition.empty()
                     ? "unrecognized revision"
                     : prepared.validation.matched_edition.c_str(),
                 prepared.validation.cooked_package_count, prepared.validation.movie_count);
    std::fflush(stdout);
    return 0;
  }

  app.SetDataDir(opts.data_dir);
  app.SetPreparedAssets(std::move(prepared), opts.config_path);
  if (app.Init(opts.forwarded_args) && app.LaunchTitle()) {
    app.Run();
  }
  return app.Shutdown();
}

REX_TITLE_APP_MAIN(StrangleholdApp, StrangleholdMain)
