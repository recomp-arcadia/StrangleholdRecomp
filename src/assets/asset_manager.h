// Clean-Room BYOG ("Bring Your Own Game") Asset Manager for StrangleholdRecomp.
#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include "assets/xdvdfs.h"
#include "config/user_config.h"

namespace stranglehold::assets {

enum class SourceKind {
  kNone,
  kIsoFile,
  kExtractedDirectory,
};

enum class ChecksumStatus {
  kInvalid,
  kUnrecognizedBuild,
  kVerified,
};

struct ValidationReport {
  bool valid = false;
  SourceKind source_kind = SourceKind::kNone;
  ChecksumStatus checksum_status = ChecksumStatus::kInvalid;
  std::filesystem::path resolved_source;
  std::string xex_sha256;
  std::string matched_edition;
  std::size_t cooked_package_count = 0;
  std::size_t movie_count = 0;
  std::vector<std::string> errors;
  std::vector<std::string> warnings;
};

struct PreparedAssets {
  bool ok = false;
  std::filesystem::path host_game_root;  // Host folder for ReXGlue TitlePaths::game_root (always has default.xex)
  std::filesystem::path disc_image_iso;  // Non-empty when mount_mode == kDiscImage and source is an .iso
  config::UserConfig config;
  ValidationReport validation;
  std::string user_message;              // Clear guidance when ok == false
};

/**
 * Validates either an Xbox 360 .iso, a directory containing a single .iso,
 * or an already-extracted Stranglehold directory.
 */
ValidationReport ValidateGameSource(const std::filesystem::path& path);

/**
 * Resolves and prepares local assets from config.toml, optional CLI override,
 * and (if interactive == true) a native setup wizard if assets are missing/invalid.
 * Never crashes on missing/corrupt input; returns clear user_message on failure.
 */
PreparedAssets PrepareUserAssets(const std::filesystem::path& config_path,
                                 const std::filesystem::path& cli_source_override,
                                 bool allow_interactive_wizard);

/** Formats a clear German/English user guide explaining how to provide Stranglehold assets. */
std::string FormatMissingAssetsGuidance(const std::filesystem::path& config_path,
                                        const std::vector<std::string>& errors);

}  // namespace stranglehold::assets
