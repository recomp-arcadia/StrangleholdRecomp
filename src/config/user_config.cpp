// Clean-Room local user configuration (config.toml) parser & writer.
#include "config/user_config.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

#include "platform/platform_paths.h"

namespace stranglehold::config {

namespace {

std::string Trim(std::string_view sv) {
  std::size_t start = 0;
  while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start]))) {
    ++start;
  }
  std::size_t end = sv.size();
  while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1]))) {
    --end;
  }
  return std::string(sv.substr(start, end - start));
}

std::string StripComment(std::string_view line) {
  bool in_quotes = false;
  bool escaped = false;
  for (std::size_t i = 0; i < line.size(); ++i) {
    const char c = line[i];
    if (escaped) {
      escaped = false;
      continue;
    }
    if (c == '\\' && in_quotes) {
      escaped = true;
      continue;
    }
    if (c == '"') {
      in_quotes = !in_quotes;
      continue;
    }
    if (c == '#' && !in_quotes) {
      return std::string(line.substr(0, i));
    }
  }
  return std::string(line);
}

std::string UnquoteTomlString(std::string_view raw) {
  std::string s = Trim(raw);
  if (s.size() >= 2 && s.front() == '"' && s.back() == '"') {
    std::string out;
    out.reserve(s.size() - 2);
    for (std::size_t i = 1; i + 1 < s.size(); ++i) {
      if (s[i] == '\\' && i + 2 < s.size()) {
        const char next = s[++i];
        switch (next) {
          case '\\': out.push_back('\\'); break;
          case '"': out.push_back('"'); break;
          case 'n': out.push_back('\n'); break;
          case 't': out.push_back('\t'); break;
          default: out.push_back(next); break;
        }
      } else {
        out.push_back(s[i]);
      }
    }
    return out;
  }
  if (s.size() >= 2 && s.front() == '\'' && s.back() == '\'') {
    return s.substr(1, s.size() - 2);
  }
  return s;
}

std::string EscapeTomlString(const std::filesystem::path& p) {
  const std::string s = p.generic_string();
  std::string out;
  out.reserve(s.size() + 4);
  for (char c : s) {
    if (c == '\\' || c == '"') {
      out.push_back('\\');
    }
    out.push_back(c);
  }
  return out;
}

}  // namespace

const char* FpsModeCode(FpsMode mode) noexcept {
  switch (mode) {
    case FpsMode::kOriginal30: return "original";
    case FpsMode::k60Fps: return "60";
    case FpsMode::kUnlimited: return "unlimited";
  }
  return "original";
}

const char* FpsModeLabel(FpsMode mode) noexcept {
  switch (mode) {
    case FpsMode::kOriginal30: return "Original 30 FPS";
    case FpsMode::k60Fps: return "60 FPS";
    case FpsMode::kUnlimited: return "Unlimited (Experimental)";
  }
  return "Original 30 FPS";
}

FpsMode ParseFpsMode(std::string_view code) noexcept {
  std::string low;
  low.reserve(code.size());
  for (char c : code) {
    low.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
  }
  if (low == "60" || low == "60fps") return FpsMode::k60Fps;
  if (low == "unlimited" || low == "uncapped" || low == "0") return FpsMode::kUnlimited;
  return FpsMode::kOriginal30;
}

const char* AspectRatioModeCode(AspectRatioMode mode) noexcept {
  switch (mode) {
    case AspectRatioMode::kAuto: return "auto";
    case AspectRatioMode::k16x9: return "16:9";
    case AspectRatioMode::k16x10: return "16:10";
    case AspectRatioMode::k21x9: return "21:9";
    case AspectRatioMode::k32x9: return "32:9";
  }
  return "16:9";
}

const char* AspectRatioModeLabel(AspectRatioMode mode) noexcept {
  switch (mode) {
    case AspectRatioMode::kAuto: return "Auto (Display)";
    case AspectRatioMode::k16x9: return "16:9 (Original)";
    case AspectRatioMode::k16x10: return "16:10";
    case AspectRatioMode::k21x9: return "21:9 (Ultrawide)";
    case AspectRatioMode::k32x9: return "32:9 (Super Ultrawide)";
  }
  return "16:9 (Original)";
}

const char* AspectRatioReXGlueValue(AspectRatioMode mode) noexcept {
  switch (mode) {
    case AspectRatioMode::kAuto: return "stretch";
    case AspectRatioMode::k16x9: return "16:9";
    case AspectRatioMode::k16x10: return "16:10";
    case AspectRatioMode::k21x9: return "21:9";
    case AspectRatioMode::k32x9: return "32:9";
  }
  return "16:9";
}

float AspectRatioModeValue(AspectRatioMode mode) noexcept {
  switch (mode) {
    case AspectRatioMode::kAuto: return 0.0f;
    case AspectRatioMode::k16x9: return 16.0f / 9.0f;
    case AspectRatioMode::k16x10: return 16.0f / 10.0f;
    case AspectRatioMode::k21x9: return 21.0f / 9.0f;
    case AspectRatioMode::k32x9: return 32.0f / 9.0f;
  }
  return 16.0f / 9.0f;
}

AspectRatioMode ParseAspectRatioMode(std::string_view code) noexcept {
  std::string low;
  low.reserve(code.size());
  for (char c : code) {
    low.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
  }
  if (low == "auto" || low == "stretch") return AspectRatioMode::kAuto;
  if (low == "16:10" || low == "16x10") return AspectRatioMode::k16x10;
  if (low == "21:9" || low == "21x9" || low == "ultrawide") return AspectRatioMode::k21x9;
  if (low == "32:9" || low == "32x9") return AspectRatioMode::k32x9;
  return AspectRatioMode::k16x9;
}

const char* GameLanguageCode(GameLanguage lang) noexcept {
  switch (lang) {
    case GameLanguage::kEnglish: return "en";
    case GameLanguage::kFrench: return "fr";
    case GameLanguage::kGerman: return "de";
    case GameLanguage::kSpanish: return "es";
    case GameLanguage::kItalian: return "it";
  }
  return "en";
}

const char* GameLanguageLabel(GameLanguage lang) noexcept {
  switch (lang) {
    case GameLanguage::kEnglish: return "English (En)";
    case GameLanguage::kFrench: return "Francais (Fr)";
    case GameLanguage::kGerman: return "Deutsch (De)";
    case GameLanguage::kSpanish: return "Espanol (Es)";
    case GameLanguage::kItalian: return "Italiano (It)";
  }
  return "English (En)";
}

GameLanguage ParseGameLanguage(std::string_view code) noexcept {
  std::string low;
  low.reserve(code.size());
  for (char c : code) {
    low.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
  }
  if (low == "de" || low == "ger" || low == "german" || low == "3") return GameLanguage::kGerman;
  if (low == "fr" || low == "fra" || low == "french" || low == "4") return GameLanguage::kFrench;
  if (low == "es" || low == "spa" || low == "spanish" || low == "5") return GameLanguage::kSpanish;
  if (low == "it" || low == "ita" || low == "italian" || low == "6") return GameLanguage::kItalian;
  return GameLanguage::kEnglish;
}

int ClampResolutionScale(int scale) noexcept {
  return std::clamp(scale, 1, 4);
}

const char* ResolutionScaleLabel(int scale) noexcept {
  switch (ClampResolutionScale(scale)) {
    case 1: return "1x - 720p (1280x720, Original)";
    case 2: return "2x - 1440p (2560x1440)";
    case 3: return "3x - 4K (3840x2160)";
    case 4: return "4x - 5K (5120x2880)";
  }
  return "1x - 720p (1280x720, Original)";
}

std::optional<UserConfig> LoadUserConfig(const std::filesystem::path& config_path,
                                         std::string* error_out) {
  const std::filesystem::path resolved_cfg = platform::ResolvePathCaseInsensitive(config_path);
  std::ifstream fp(resolved_cfg);
  if (!fp) {
    if (error_out) {
      *error_out = "Configuration file not found: " + resolved_cfg.string();
    }
    return std::nullopt;
  }

  UserConfig cfg;
  std::string current_section;
  std::string line;
  while (std::getline(fp, line)) {
    std::string clean = Trim(StripComment(line));
    if (clean.empty()) {
      continue;
    }
    if (clean.front() == '[' && clean.back() == ']') {
      current_section = Trim(clean.substr(1, clean.size() - 2));
      continue;
    }
    const std::size_t eq = clean.find('=');
    if (eq == std::string::npos) {
      continue;
    }
    const std::string key = Trim(clean.substr(0, eq));
    const std::string val = UnquoteTomlString(clean.substr(eq + 1));
    if (current_section == "assets" || current_section.empty()) {
      if (key == "source_path" || key == "game_path") {
        cfg.source_path = platform::NormalizeSeparators(val);
      } else if (key == "data_dir" || key == "game_root") {
        cfg.data_dir = platform::NormalizeSeparators(val);
      } else if (key == "mount_mode") {
        if (val == "extract") {
          cfg.mount_mode = MountMode::kExtract;
        } else {
          cfg.mount_mode = MountMode::kDiscImage;
        }
      }
    }
    if (current_section == "gameplay" || current_section.empty()) {
      if (key == "fps_mode") {
        cfg.fps_mode = ParseFpsMode(val);
      } else if (key == "aspect_ratio") {
        cfg.aspect_ratio = ParseAspectRatioMode(val);
      } else if (key == "language") {
        cfg.language = ParseGameLanguage(val);
      } else if (key == "resolution_scale") {
        try {
          cfg.resolution_scale = ClampResolutionScale(std::stoi(val));
        } catch (...) {
          cfg.resolution_scale = 1;
        }
      }
    }
  }
  return cfg;
}

bool SaveUserConfig(const std::filesystem::path& config_path, const UserConfig& cfg,
                    std::string* error_out) {
  std::error_code ec;
  if (config_path.has_parent_path()) {
    std::filesystem::create_directories(config_path.parent_path(), ec);
  }
  std::ofstream fp(config_path, std::ios::trunc);
  if (!fp) {
    if (error_out) {
      *error_out = "Failed to write configuration file: " + config_path.string();
    }
    return false;
  }
  fp << "# StrangleholdRecomp - Local User Configuration (Bring Your Own Game)\n"
     << "# This file references your own local Stranglehold Xbox 360 copy.\n"
     << "# Do not commit this file or any game assets to Git.\n\n"
     << "[assets]\n"
     << "source_path = \"" << EscapeTomlString(cfg.source_path) << "\"\n"
     << "data_dir = \"" << EscapeTomlString(cfg.data_dir) << "\"\n"
     << "mount_mode = \"" << (cfg.mount_mode == MountMode::kExtract ? "extract" : "disc_image")
     << "\"\n\n"
     << "[gameplay]\n"
     << "fps_mode = \"" << FpsModeCode(cfg.fps_mode) << "\"\n"
     << "aspect_ratio = \"" << AspectRatioModeCode(cfg.aspect_ratio) << "\"\n"
     << "language = \"" << GameLanguageCode(cfg.language) << "\"\n"
     << "resolution_scale = " << ClampResolutionScale(cfg.resolution_scale) << "\n";
  return fp.good();
}

std::filesystem::path DefaultConfigPath() {
  return platform::GetPortableOrXdgBaseDir() / "config.toml";
}

std::filesystem::path DefaultDataDir(const std::filesystem::path& config_path) {
  const auto base = config_path.has_parent_path() ? config_path.parent_path()
                                                  : std::filesystem::current_path();
  return base / "game_data";
}

}  // namespace stranglehold::config
