// Clean-Room BYOG ("Bring Your Own Game") Asset Manager for StrangleholdRecomp.
#include "assets/asset_manager.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <fstream>
#include <sstream>

#include "assets/sha256.h"
#include "platform/platform_paths.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commdlg.h>
#include <shobjidl.h>
#endif

namespace stranglehold::assets {

namespace {

struct KnownXexHash {
  const char* sha256;
  const char* edition;
};

// Known retail SHA-256 digests of default.xex (cryptographic hashes only, no game content).
constexpr std::array<KnownXexHash, 1> kKnownXexHashes = {{
    {"26f2add1322fd982ef69df5375b44e2bacd5026489180b157a8265c52dd33d99",
     "USA Retail (Title ID 4D5707D2, Media ID 00A5CD57)"},
}};

constexpr std::size_t kMinCookedPackages = 100;

bool EndsWithIgnoreCase(std::string_view str, std::string_view suffix) noexcept {
  if (str.size() < suffix.size()) {
    return false;
  }
  const std::size_t off = str.size() - suffix.size();
  for (std::size_t i = 0; i < suffix.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(str[off + i])) !=
        std::tolower(static_cast<unsigned char>(suffix[i]))) {
      return false;
    }
  }
  return true;
}

bool StartsWithIgnoreCase(std::string_view str, std::string_view prefix) noexcept {
  if (str.size() < prefix.size()) {
    return false;
  }
  for (std::size_t i = 0; i < prefix.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(str[i])) !=
        std::tolower(static_cast<unsigned char>(prefix[i]))) {
      return false;
    }
  }
  return true;
}

bool HasValidXex2Magic(const std::vector<std::uint8_t>& head) noexcept {
  return head.size() >= 4 && head[0] == 'X' && head[1] == 'E' && head[2] == 'X' && head[3] == '2';
}

bool FileHasValidXex2Magic(const std::filesystem::path& path) {
  std::ifstream fp(path, std::ios::binary);
  if (!fp) {
    return false;
  }
  std::vector<std::uint8_t> head(4);
  fp.read(reinterpret_cast<char*>(head.data()), 4);
  return fp.gcount() == 4 && HasValidXex2Magic(head);
}

void EvaluateXexChecksum(ValidationReport& report) {
  if (report.xex_sha256.empty()) {
    report.checksum_status = ChecksumStatus::kInvalid;
    report.errors.push_back("Could not compute SHA-256 checksum for default.xex.");
    return;
  }
  for (const auto& known : kKnownXexHashes) {
    if (report.xex_sha256 == known.sha256) {
      report.checksum_status = ChecksumStatus::kVerified;
      report.matched_edition = known.edition;
      return;
    }
  }
  report.checksum_status = ChecksumStatus::kUnrecognizedBuild;
  report.warnings.push_back(
      "default.xex SHA-256 (" + report.xex_sha256 +
      ") does not match a known retail checksum (e.g. PAL/JP/different revision). "
      "Structure looks valid, continuing with warning.");
}

ValidationReport ValidateIsoFile(const std::filesystem::path& iso_path) {
  ValidationReport report;
  report.source_kind = SourceKind::kIsoFile;
  report.resolved_source = iso_path;

  XdvdfsResult opened = OpenXdvdfsIso(iso_path);
  if (!opened.ok) {
    report.errors.push_back(opened.error);
    return report;
  }

  const XdvdfsEntry* xex = opened.image.FindFile("default.xex");
  if (!xex || xex->size < 0x1000) {
    report.errors.push_back("ISO does not contain a valid default.xex.");
  } else {
    auto head = ReadXdvdfsEntryHead(opened.image, *xex, 4);
    if (!head || !HasValidXex2Magic(*head)) {
      report.errors.push_back("default.xex inside ISO does not have a valid XEX2 header.");
    } else {
      if (auto sha = ComputeXdvdfsEntrySha256(opened.image, *xex)) {
        report.xex_sha256 = *sha;
      }
      EvaluateXexChecksum(report);
    }
  }

  if (!opened.image.FindFile("StrangleholdGame/Config/Xenon/Cooked/Coalesced.ini")) {
    report.errors.push_back(
        "Missing StrangleholdGame/Config/Xenon/Cooked/Coalesced.ini inside ISO.");
  }

  bool has_localization = false;
  for (const auto& entry : opened.image.entries) {
    if (entry.is_dir) {
      continue;
    }
    if (StartsWithIgnoreCase(entry.path, "StrangleholdGame/CookedXenon/") &&
        EndsWithIgnoreCase(entry.path, ".xxx")) {
      ++report.cooked_package_count;
    } else if (StartsWithIgnoreCase(entry.path, "StrangleholdGame/Movies/") &&
               EndsWithIgnoreCase(entry.path, ".bik")) {
      ++report.movie_count;
    } else if (StartsWithIgnoreCase(entry.path, "StrangleholdGame/Localization/")) {
      has_localization = true;
    }
  }

  if (report.cooked_package_count < kMinCookedPackages) {
    report.errors.push_back("Expected at least " + std::to_string(kMinCookedPackages) +
                            " CookedXenon/*.xxx packages in ISO, found " +
                            std::to_string(report.cooked_package_count) + ".");
  }
  if (report.movie_count == 0) {
    report.warnings.push_back("No Bink movies (.bik) found under StrangleholdGame/Movies/.");
  }
  if (!has_localization) {
    report.errors.push_back("Missing StrangleholdGame/Localization/ files inside ISO.");
  }

  report.valid = report.errors.empty();
  return report;
}

ValidationReport ValidateExtractedDir(const std::filesystem::path& dir) {
  ValidationReport report;
  report.source_kind = SourceKind::kExtractedDirectory;
  report.resolved_source = dir;

  std::error_code ec;
  const auto xex_path =
      platform::ResolveRelativeCaseInsensitive(dir, {"default.xex"});
  if (!std::filesystem::is_regular_file(xex_path, ec)) {
    report.errors.push_back("Missing default.xex in " + dir.string());
  } else if (!FileHasValidXex2Magic(xex_path)) {
    report.errors.push_back("default.xex is not a valid Xbox 360 XEX2 binary: " +
                            xex_path.string());
  } else {
    if (auto sha = ComputeFileSha256(xex_path)) {
      report.xex_sha256 = *sha;
    }
    EvaluateXexChecksum(report);
  }

  const auto coalesced = platform::ResolveRelativeCaseInsensitive(
      dir, {"StrangleholdGame", "Config", "Xenon", "Cooked", "Coalesced.ini"});
  if (!std::filesystem::is_regular_file(coalesced, ec)) {
    report.errors.push_back("Missing StrangleholdGame/Config/Xenon/Cooked/Coalesced.ini in " +
                            dir.string());
  }

  const auto cooked_dir =
      platform::ResolveRelativeCaseInsensitive(dir, {"StrangleholdGame", "CookedXenon"});
  if (!std::filesystem::is_directory(cooked_dir, ec)) {
    report.errors.push_back("Missing directory StrangleholdGame/CookedXenon in " + dir.string());
  } else {
    for (const auto& it : std::filesystem::directory_iterator(cooked_dir, ec)) {
      if (it.is_regular_file(ec) && EndsWithIgnoreCase(it.path().filename().string(), ".xxx")) {
        ++report.cooked_package_count;
      }
    }
    if (report.cooked_package_count < kMinCookedPackages) {
      report.errors.push_back("Expected at least " + std::to_string(kMinCookedPackages) +
                              " .xxx packages in StrangleholdGame/CookedXenon, found " +
                              std::to_string(report.cooked_package_count) + ".");
    }
  }

  const auto movies_dir =
      platform::ResolveRelativeCaseInsensitive(dir, {"StrangleholdGame", "Movies"});
  if (std::filesystem::is_directory(movies_dir, ec)) {
    for (const auto& it : std::filesystem::directory_iterator(movies_dir, ec)) {
      if (it.is_regular_file(ec) && EndsWithIgnoreCase(it.path().filename().string(), ".bik")) {
        ++report.movie_count;
      }
    }
  }
  if (report.movie_count == 0) {
    report.warnings.push_back("No Bink movies (.bik) found under StrangleholdGame/Movies/.");
  }

  const auto loc_dir =
      platform::ResolveRelativeCaseInsensitive(dir, {"StrangleholdGame", "Localization"});
  if (!std::filesystem::is_directory(loc_dir, ec)) {
    report.errors.push_back("Missing directory StrangleholdGame/Localization in " + dir.string());
  }

  report.valid = report.errors.empty();
  return report;
}

#ifdef _WIN32
std::optional<std::filesystem::path> PickIsoFileDialog() {
  wchar_t file_buf[4096]{};
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.lpstrFilter = L"Xbox 360 ISO Image (*.iso)\0*.iso\0All Files (*.*)\0*.*\0";
  ofn.lpstrFile = file_buf;
  ofn.nMaxFile = static_cast<DWORD>(std::size(file_buf));
  ofn.lpstrTitle = L"Stranglehold Xbox 360 ISO auswaehlen";
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  if (GetOpenFileNameW(&ofn)) {
    return std::filesystem::path(file_buf);
  }
  return std::nullopt;
}

std::optional<std::filesystem::path> PickFolderDialog() {
  const HRESULT hr_init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  const bool need_uninit = SUCCEEDED(hr_init);

  std::optional<std::filesystem::path> result;
  IFileOpenDialog* dialog = nullptr;
  if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_IFileOpenDialog,
                                 reinterpret_cast<void**>(&dialog)))) {
    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
      dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
    }
    dialog->SetTitle(L"Extrahierten Stranglehold-Spieleordner auswaehlen");
    if (SUCCEEDED(dialog->Show(nullptr))) {
      IShellItem* item = nullptr;
      if (SUCCEEDED(dialog->GetResult(&item))) {
        PWSTR path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
          result = std::filesystem::path(path);
          CoTaskMemFree(path);
        }
        item->Release();
      }
    }
    dialog->Release();
  }
  if (need_uninit) {
    CoUninitialize();
  }
  return result;
}

std::optional<config::UserConfig> RunWindowsSetupWizard(const std::filesystem::path& config_path) {
  const int choice = MessageBoxW(
      nullptr,
      L"StrangleholdRecomp enthaelt keine urheberrechtlich geschuetzten Spieldateien.\n"
      L"Bitte waehle deine eigene Xbox-360-Kopie von Stranglehold aus:\n\n"
      L"  [Ja]       Xbox-360-ISO-Datei (.iso) auswaehlen\n"
      L"  [Nein]     Bereits extrahierten Stranglehold-Ordner auswaehlen\n"
      L"  [Abbrechen] Setup beenden",
      L"StrangleholdRecomp — Ersteinrichtung (Bring Your Own Game)",
      MB_YESNOCANCEL | MB_ICONINFORMATION);

  if (choice == IDCANCEL) {
    return std::nullopt;
  }

  std::optional<std::filesystem::path> chosen =
      (choice == IDYES) ? PickIsoFileDialog() : PickFolderDialog();
  if (!chosen) {
    return std::nullopt;
  }

  config::UserConfig cfg;
  cfg.source_path = *chosen;
  cfg.data_dir = config::DefaultDataDir(config_path);

  if (choice == IDYES) {
    const int mode_choice = MessageBoxW(
        nullptr,
        L"Wie soll die ausgewaehlte ISO eingebunden werden?\n\n"
        L"  [Ja]   Direkt als virtuelles Disc-Image mounten (schnell, minimaler Speicherplatz)\n"
        L"  [Nein] Vollstaendig in den lokalen Datenordner extrahieren (~6,7 GiB, schnellere Ladezeiten)",
        L"StrangleholdRecomp — ISO-Einbindung",
        MB_YESNO | MB_ICONQUESTION);
    cfg.mount_mode = (mode_choice == IDYES) ? config::MountMode::kDiscImage
                                            : config::MountMode::kExtract;
  } else {
    cfg.mount_mode = config::MountMode::kExtract;
    cfg.data_dir = *chosen;
  }
  return cfg;
}
#endif

}  // namespace

ValidationReport ValidateGameSource(const std::filesystem::path& path) {
  ValidationReport report;
  if (path.empty()) {
    report.errors.push_back("No game source path configured.");
    return report;
  }

  const std::filesystem::path resolved = platform::ResolvePathCaseInsensitive(path);
  std::error_code ec;
  if (!std::filesystem::exists(resolved, ec)) {
    report.errors.push_back("Configured game path does not exist: " + path.string());
    return report;
  }

  if (std::filesystem::is_regular_file(resolved, ec)) {
    return ValidateIsoFile(resolved);
  }

  if (std::filesystem::is_directory(resolved, ec)) {
    // If the directory directly contains default.xex, treat it as an extracted folder.
    if (auto xex = platform::FindChildCaseInsensitive(resolved, "default.xex");
        xex && std::filesystem::is_regular_file(*xex, ec)) {
      return ValidateExtractedDir(resolved);
    }
    // Otherwise check if it holds a single .iso file (e.g. a user-supplied ISO folder).
    std::vector<std::filesystem::path> isos;
    for (const auto& it : std::filesystem::directory_iterator(resolved, ec)) {
      if (it.is_regular_file(ec) && EndsWithIgnoreCase(it.path().filename().string(), ".iso")) {
        isos.push_back(it.path());
      }
    }
    if (isos.size() == 1) {
      return ValidateIsoFile(isos.front());
    }
    if (isos.size() > 1) {
      report.errors.push_back("Multiple .iso files found in " + resolved.string() +
                              ". Please specify the exact .iso file path in config.toml.");
      return report;
    }
    // Fall back to extracted directory validation to emit detailed missing-file diagnostics.
    return ValidateExtractedDir(resolved);
  }

  report.errors.push_back("Unsupported path type: " + resolved.string());
  return report;
}

std::string FormatMissingAssetsGuidance(const std::filesystem::path& config_path,
                                        const std::vector<std::string>& errors) {
  std::ostringstream os;
  os << "StrangleholdRecomp konnte keine gueltigen Spieldateien finden.\n"
     << "Dieses Projekt ist strikt Clean-Room-konform und enthaelt keine Original-Assets.\n\n";
  if (!errors.empty()) {
    os << "Festgestellte Probleme:\n";
    for (const auto& err : errors) {
      os << "  - " << err << "\n";
    }
    os << "\n";
  }
#ifdef _WIN32
  const char* exe_name = "stranglehold.exe";
#else
  const char* exe_name = "./stranglehold";
#endif
  os << "So richtest du deine eigene Stranglehold-Kopie (Xbox 360) ein:\n"
     << "  1. Starte " << exe_name << " ohne --no-wizard, um den Setup-Dialog zu nutzen, ODER\n"
     << "  2. Erstelle/bearbeite '" << config_path.string() << "' mit:\n\n"
     << "       [assets]\n"
     << "       source_path = \"/path/to/your/Stranglehold.iso\"\n"
     << "       data_dir = \"./local_game_data\"\n"
     << "       mount_mode = \"disc_image\"   # oder \"extract\"\n\n"
     << "  3. Alternativ starte mit: " << exe_name << " --game-path \"<Pfad-zur-ISO-oder-Ordner>\"\n";
  return os.str();
}

PreparedAssets PrepareUserAssets(const std::filesystem::path& config_path,
                                 const std::filesystem::path& cli_source_override,
                                 bool allow_interactive_wizard) {
  PreparedAssets result;

  config::UserConfig cfg;
  bool have_config = false;
  if (auto loaded = config::LoadUserConfig(config_path)) {
    cfg = *loaded;
    have_config = true;
  }

  if (!cli_source_override.empty()) {
    cfg.source_path = cli_source_override;
    if (cfg.data_dir.empty()) {
      cfg.data_dir = config::DefaultDataDir(config_path);
    }
    have_config = true;
  }

  ValidationReport report =
      have_config ? ValidateGameSource(cfg.source_path) : ValidationReport{};

  if (!report.valid && allow_interactive_wizard) {
#ifdef _WIN32
    if (auto wizard_cfg = RunWindowsSetupWizard(config_path)) {
      cfg = *wizard_cfg;
      report = ValidateGameSource(cfg.source_path);
      if (report.valid) {
        cfg.source_path = report.resolved_source;
        config::SaveUserConfig(config_path, cfg);
      }
    }
#endif
  }

  result.validation = report;
  if (!report.valid) {
    result.user_message = FormatMissingAssetsGuidance(config_path, report.errors);
    return result;
  }

  cfg.source_path = report.resolved_source;
  if (cfg.data_dir.empty()) {
    cfg.data_dir = (report.source_kind == SourceKind::kExtractedDirectory)
                       ? report.resolved_source
                       : config::DefaultDataDir(config_path);
  }

  if (report.source_kind == SourceKind::kExtractedDirectory) {
    result.host_game_root = report.resolved_source;
    result.config = cfg;
    result.ok = true;
    return result;
  }

  // ISO source: either extract only default.xex (for kDiscImage runtime mount)
  // or extract the entire XDVDFS tree (for kExtract host directory mount).
  XdvdfsResult opened = OpenXdvdfsIso(report.resolved_source);
  if (!opened.ok) {
    result.validation.errors.push_back(opened.error);
    result.user_message = FormatMissingAssetsGuidance(config_path, result.validation.errors);
    return result;
  }

  const bool xex_only = (cfg.mount_mode == config::MountMode::kDiscImage);
  std::string extract_err;
  if (!ExtractXdvdfsIso(opened.image, cfg.data_dir, xex_only, extract_err)) {
    result.validation.errors.push_back(extract_err);
    result.user_message = FormatMissingAssetsGuidance(config_path, result.validation.errors);
    return result;
  }

  result.host_game_root = cfg.data_dir;
  if (cfg.mount_mode == config::MountMode::kDiscImage) {
    result.disc_image_iso = report.resolved_source;
  }
  result.config = cfg;
  result.ok = true;
  return result;
}

}  // namespace stranglehold::assets
