// Clean-Room local user configuration (config.toml) for StrangleholdRecomp.
#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace stranglehold::config {

enum class MountMode {
  kDiscImage,  // Mount user's .iso directly via ReXGlue ProviderType::kDiscImage (with local default.xex)
  kExtract,    // Use extracted host directory (extracts ISO if source_path is an .iso)
};

enum class FpsMode {
  kOriginal30,  // Original Xbox 360 30 FPS (60 Hz guest vblank)
  k60Fps,       // 60 FPS (120 Hz guest vblank + 60 FPS cap)
  kUnlimited,   // Unlimited / uncapped FPS (experimental)
};

enum class GameLanguage : unsigned int {
  kEnglish = 1,  // XLanguage::kEnglish
  kGerman = 3,   // XLanguage::kGerman
  kFrench = 4,   // XLanguage::kFrench
  kSpanish = 5,  // XLanguage::kSpanish
  kItalian = 6,  // XLanguage::kItalian
};

struct UserConfig {
  std::filesystem::path source_path;  // User's Stranglehold .iso OR extracted game folder
  std::filesystem::path data_dir;     // Local working/extracted directory (gitignored / user-local)
  MountMode mount_mode = MountMode::kDiscImage;
  FpsMode fps_mode = FpsMode::kOriginal30;
  GameLanguage language = GameLanguage::kEnglish;
  int resolution_scale = 1;  // 1 = 720p (Original), 2 = 1440p, 3 = 4K (2160p), 4 = 5K (2880p)
};

const char* FpsModeCode(FpsMode mode) noexcept;
const char* FpsModeLabel(FpsMode mode) noexcept;
FpsMode ParseFpsMode(std::string_view code) noexcept;
const char* GameLanguageCode(GameLanguage lang) noexcept;
const char* GameLanguageLabel(GameLanguage lang) noexcept;
GameLanguage ParseGameLanguage(std::string_view code) noexcept;
int ClampResolutionScale(int scale) noexcept;
const char* ResolutionScaleLabel(int scale) noexcept;

/** Loads [assets] section from a local config.toml file. */
std::optional<UserConfig> LoadUserConfig(const std::filesystem::path& config_path,
                                         std::string* error_out = nullptr);

/** Writes [assets] section to a local config.toml file. */
bool SaveUserConfig(const std::filesystem::path& config_path, const UserConfig& cfg,
                    std::string* error_out = nullptr);

/** Returns default config.toml path next to the executable (or current working directory). */
std::filesystem::path DefaultConfigPath();

/** Returns default local extracted data directory next to config_path. */
std::filesystem::path DefaultDataDir(const std::filesystem::path& config_path);

}  // namespace stranglehold::config
