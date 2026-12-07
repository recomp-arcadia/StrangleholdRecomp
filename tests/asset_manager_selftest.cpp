// Clean-Room BYOG Asset Manager Self-Test for StrangleholdRecomp.
//
// Verifies:
//   1. Missing config / missing path fails cleanly with clear user guidance (no crash).
//   2. Empty / incomplete directory fails cleanly with specific missing-file diagnostics.
//   3. Corrupt / fake ISO fails cleanly ("No valid Xbox 360 XDVDFS partition").
//   4. Corrupt / fake default.xex (invalid XEX2 magic) fails cleanly.
//   5. Valid local Stranglehold ISO (via STRANGLEHOLD_GAME_PATH env var, when set)
//      passes XDVDFS + SHA-256 checks and prepares a local working directory without crashing.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "assets/asset_manager.h"
#include "config/user_config.h"
#include "platform/memory_map.h"
#include "platform/platform_paths.h"

namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void Check(bool cond, const char* label, const std::string& detail = {}) {
  if (cond) {
    std::printf("[PASS] %s\n", label);
  } else {
    ++g_failures;
    std::printf("[FAIL] %s%s%s\n", label, detail.empty() ? "" : " — ", detail.c_str());
  }
}

}  // namespace

int main() {
  const fs::path temp_root = fs::temp_directory_path() / "stranglehold_byog_selftest";
  std::error_code ec;
  fs::remove_all(temp_root, ec);
  fs::create_directories(temp_root, ec);

  // Test 1: Missing config & missing path -> clean abort with instructions
  {
    const fs::path missing_cfg = temp_root / "does_not_exist.toml";
    auto res = stranglehold::assets::PrepareUserAssets(missing_cfg, {}, false);
    Check(!res.ok, "Missing config fails cleanly without crash");
    Check(res.user_message.find("Clean-Room") != std::string::npos &&
              res.user_message.find("does_not_exist.toml") != std::string::npos &&
              res.user_message.find("[assets]") != std::string::npos,
          "Missing config returns clear user guidance");
  }

  // Test 2: Empty directory -> fails cleanly with missing file errors
  {
    const fs::path empty_dir = temp_root / "empty_game_dir";
    fs::create_directories(empty_dir, ec);
    auto rep = stranglehold::assets::ValidateGameSource(empty_dir);
    Check(!rep.valid, "Empty directory rejected");
    Check(rep.errors.size() >= 3, "Empty directory lists missing default.xex / CookedXenon / Coalesced.ini");
  }

  // Test 3: Corrupt/fake ISO -> fails cleanly
  {
    const fs::path fake_iso = temp_root / "fake.iso";
    {
      std::ofstream f(fake_iso, std::ios::binary);
      std::string garbage(128 * 1024, '\0');
      f.write(garbage.data(), static_cast<std::streamsize>(garbage.size()));
    }
    auto rep = stranglehold::assets::ValidateGameSource(fake_iso);
    Check(!rep.valid, "Corrupt/fake ISO rejected cleanly");
    Check(!rep.errors.empty() && rep.errors[0].find("XDVDFS") != std::string::npos,
          "Corrupt/fake ISO reports missing XDVDFS partition",
          rep.errors.empty() ? "no error" : rep.errors[0]);
  }

  // Test 4: Directory with fake default.xex (wrong magic) -> rejected cleanly
  {
    const fs::path bad_xex_dir = temp_root / "bad_xex_dir";
    fs::create_directories(bad_xex_dir, ec);
    {
      std::ofstream f(bad_xex_dir / "default.xex", std::ios::binary);
      f << "NOT_AN_XEX_BINARY_0123456789";
    }
    auto rep = stranglehold::assets::ValidateGameSource(bad_xex_dir);
    Check(!rep.valid, "Fake default.xex rejected cleanly");
    Check(!rep.errors.empty() && rep.errors[0].find("XEX2") != std::string::npos,
          "Fake default.xex reports invalid XEX2 header",
          rep.errors.empty() ? "no error" : rep.errors[0]);
  }

  // Test 5: Config round-trip (SaveUserConfig / LoadUserConfig)
  {
    const fs::path cfg_path = temp_root / "roundtrip.toml";
    stranglehold::config::UserConfig in;
    in.source_path = "/path/to/Stranglehold.iso";
    in.data_dir = temp_root / "data";
    in.mount_mode = stranglehold::config::MountMode::kDiscImage;
    in.fps_mode = stranglehold::config::FpsMode::k60Fps;
    in.aspect_ratio = stranglehold::config::AspectRatioMode::k21x9;
    in.language = stranglehold::config::GameLanguage::kGerman;
    in.resolution_scale = 3;
    Check(stranglehold::config::SaveUserConfig(cfg_path, in), "SaveUserConfig succeeds");
    auto out = stranglehold::config::LoadUserConfig(cfg_path);
    Check(out.has_value() && out->source_path == in.source_path && out->data_dir == in.data_dir &&
              out->mount_mode == in.mount_mode && out->fps_mode == in.fps_mode &&
              out->aspect_ratio == in.aspect_ratio &&
              out->language == in.language && out->resolution_scale == in.resolution_scale,
          "LoadUserConfig round-trip matches");

    in.fps_mode = stranglehold::config::FpsMode::kUnlimited;
    in.aspect_ratio = stranglehold::config::AspectRatioMode::kAuto;
    Check(stranglehold::config::SaveUserConfig(cfg_path, in),
          "SaveUserConfig (Unlimited) succeeds");
    auto out_unlimited = stranglehold::config::LoadUserConfig(cfg_path);
    Check(out_unlimited.has_value() &&
              out_unlimited->fps_mode == stranglehold::config::FpsMode::kUnlimited &&
              out_unlimited->aspect_ratio == stranglehold::config::AspectRatioMode::kAuto,
          "LoadUserConfig round-trip matches Unlimited and Auto aspect ratio");

    Check(stranglehold::config::ParseFpsMode("original") ==
                  stranglehold::config::FpsMode::kOriginal30 &&
              stranglehold::config::ParseFpsMode("60") == stranglehold::config::FpsMode::k60Fps &&
              stranglehold::config::ParseFpsMode("unlimited") ==
                  stranglehold::config::FpsMode::kUnlimited,
          "ParseFpsMode handles original, 60, and unlimited");

    Check(stranglehold::config::ParseAspectRatioMode("auto") ==
                  stranglehold::config::AspectRatioMode::kAuto &&
              stranglehold::config::ParseAspectRatioMode("16:9") ==
                  stranglehold::config::AspectRatioMode::k16x9 &&
              stranglehold::config::ParseAspectRatioMode("16:10") ==
                  stranglehold::config::AspectRatioMode::k16x10 &&
              stranglehold::config::ParseAspectRatioMode("21:9") ==
                  stranglehold::config::AspectRatioMode::k21x9 &&
              stranglehold::config::ParseAspectRatioMode("32:9") ==
                  stranglehold::config::AspectRatioMode::k32x9 &&
              stranglehold::config::ParseAspectRatioMode("unknown") ==
                  stranglehold::config::AspectRatioMode::k16x9,
          "ParseAspectRatioMode handles all modes and backward-compatible fallback");
  }

  // Test 5b: Cross-platform path helpers & case-insensitive resolution
  {
    const fs::path exe_dir = stranglehold::platform::GetExecutableDir();
    const fs::path base_dir = stranglehold::platform::GetPortableOrXdgBaseDir();
    Check(!exe_dir.empty(), "GetExecutableDir returns non-empty path");
    Check(!base_dir.empty(), "GetPortableOrXdgBaseDir returns non-empty path");

    const fs::path ci_root = temp_root / "CaseTest";
    fs::create_directories(ci_root / "StrangleholdGame" / "Config" / "Xenon" / "Cooked", ec);
    {
      std::ofstream f(ci_root / "StrangleholdGame" / "Config" / "Xenon" / "Cooked" /
                          "Coalesced.ini",
                      std::ios::binary);
      f << "[Test]\nKey=Value\n";
    }
    const fs::path resolved_rel = stranglehold::platform::ResolveRelativeCaseInsensitive(
        ci_root, {"strangleholdgame", "config", "xenon", "cooked", "coalesced.ini"});
    Check(fs::is_regular_file(resolved_rel, ec),
          "ResolveRelativeCaseInsensitive finds mixed-case Coalesced.ini");

    const fs::path resolved_full = stranglehold::platform::ResolvePathCaseInsensitive(
        ci_root / "strangleholdgame" / "config" / "xenon" / "cooked" / "coalesced.ini");
    Check(fs::is_regular_file(resolved_full, ec),
          "ResolvePathCaseInsensitive resolves mixed-case full path");
  }

  // Test 5c: Cross-platform virtual memory reservation & commit (VirtualAlloc / mmap)
  {
    constexpr std::size_t kTestMapSize = 64 * 1024;
    void* mem = stranglehold::platform::ReserveVirtualMemory(nullptr, kTestMapSize);
    Check(mem != nullptr, "ReserveVirtualMemory succeeds");
    if (mem != nullptr) {
      const bool committed = stranglehold::platform::CommitVirtualMemory(mem, kTestMapSize, false);
      Check(committed, "CommitVirtualMemory succeeds");
      if (committed) {
        auto* bytes = static_cast<unsigned char*>(mem);
        bytes[0] = 0x5Au;
        bytes[kTestMapSize - 1] = 0xA5u;
        Check(bytes[0] == 0x5Au && bytes[kTestMapSize - 1] == 0xA5u,
              "Committed virtual memory is readable and writable");
      }
      stranglehold::platform::ReleaseVirtualMemory(mem, kTestMapSize);
    }
  }

  // Test 6: Optional local Stranglehold ISO validation (via STRANGLEHOLD_GAME_PATH env var)
  const char* env_game_path = std::getenv("STRANGLEHOLD_GAME_PATH");
  const fs::path local_stranglehold = env_game_path ? fs::path(env_game_path) : fs::path{};
  if (!local_stranglehold.empty() && fs::exists(local_stranglehold, ec)) {
    const fs::path cfg_path = temp_root / "local_test.toml";
    stranglehold::config::UserConfig cfg;
    cfg.source_path = local_stranglehold;
    cfg.data_dir = temp_root / "prepared_local";
    cfg.mount_mode = stranglehold::config::MountMode::kDiscImage;
    stranglehold::config::SaveUserConfig(cfg_path, cfg);

    auto prepared = stranglehold::assets::PrepareUserAssets(cfg_path, {}, false);
    Check(prepared.ok, "STRANGLEHOLD_GAME_PATH ISO validates and prepares cleanly",
          prepared.user_message);
    Check(prepared.validation.checksum_status == stranglehold::assets::ChecksumStatus::kVerified,
          "default.xex SHA-256 matches USA Retail checksum", prepared.validation.xex_sha256);
    Check(prepared.validation.cooked_package_count == 878,
          "ISO CookedXenon package count == 878");
    Check(prepared.validation.movie_count == 49, "ISO Movies .bik count == 49");
    Check(fs::is_regular_file(prepared.host_game_root / "default.xex", ec),
          "Prepared host_game_root contains default.xex for TitleRuntime::Load");
    Check(!prepared.disc_image_iso.empty(),
          "Prepared disc_image_iso set for direct kDiscImage VFS mount");
  } else {
    std::printf("[SKIP] STRANGLEHOLD_GAME_PATH not set or does not exist\n");
  }

  fs::remove_all(temp_root, ec);

  std::printf("\nSelf-test finished: %d failure(s).\n", g_failures);
  return g_failures == 0 ? 0 : 1;
}
