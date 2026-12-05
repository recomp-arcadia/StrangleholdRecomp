// Clean-Room cross-platform path, XDG, and Steam Deck environment helpers.
#include "platform/platform_paths.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace stranglehold::platform {

namespace {

bool EqualsIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept {
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

std::optional<std::string> GetEnvVar(const char* name) {
#ifdef _WIN32
  char* buf = nullptr;
  std::size_t len = 0;
  if (_dupenv_s(&buf, &len, name) == 0 && buf != nullptr) {
    std::string val(buf);
    std::free(buf);
    if (!val.empty()) {
      return val;
    }
  }
  return std::nullopt;
#else
  if (const char* v = std::getenv(name); v != nullptr && *v != '\0') {
    return std::string(v);
  }
  return std::nullopt;
#endif
}

}  // namespace

std::filesystem::path GetExecutableDir() {
  std::error_code ec;
#ifdef _WIN32
  wchar_t exe_buf[MAX_PATH]{};
  const DWORD len = GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
  if (len > 0 && len < MAX_PATH) {
    return std::filesystem::path(exe_buf).parent_path();
  }
#elif defined(__linux__)
  const auto exe_path = std::filesystem::read_symlink("/proc/self/exe", ec);
  if (!ec && !exe_path.empty()) {
    return exe_path.parent_path();
  }
#endif
  const auto cwd = std::filesystem::current_path(ec);
  return ec ? std::filesystem::path(".") : cwd;
}

bool IsDirectoryWritable(const std::filesystem::path& dir) {
  if (dir.empty()) {
    return false;
  }
  std::error_code ec;
  if (!std::filesystem::exists(dir, ec)) {
    if (!std::filesystem::create_directories(dir, ec) || ec) {
      return false;
    }
  }
  if (!std::filesystem::is_directory(dir, ec) || ec) {
    return false;
  }
  const auto probe = dir / ".stranglehold_write_probe";
  {
    std::ofstream fp(probe, std::ios::binary | std::ios::trunc);
    if (!fp) {
      return false;
    }
  }
  std::filesystem::remove(probe, ec);
  return true;
}

std::filesystem::path GetXdgDataDir() {
#ifdef _WIN32
  if (auto local = GetEnvVar("LOCALAPPDATA")) {
    return std::filesystem::path(*local) / "StrangleholdRecomp";
  }
  return GetExecutableDir();
#else
  if (auto xdg = GetEnvVar("XDG_DATA_HOME")) {
    return std::filesystem::path(*xdg) / "StrangleholdRecomp";
  }
  if (auto home = GetEnvVar("HOME")) {
    return std::filesystem::path(*home) / ".local" / "share" / "StrangleholdRecomp";
  }
  return GetExecutableDir();
#endif
}

std::filesystem::path GetPortableOrXdgBaseDir() {
#ifdef _WIN32
  return GetExecutableDir();
#else
  const auto exe_dir = GetExecutableDir();
  if (IsDirectoryWritable(exe_dir)) {
    return exe_dir;
  }
  return GetXdgDataDir();
#endif
}

std::filesystem::path NormalizeSeparators(std::string_view raw_path) {
#ifdef _WIN32
  return std::filesystem::path(raw_path);
#else
  std::string norm(raw_path);
  std::replace(norm.begin(), norm.end(), '\\', '/');
  return std::filesystem::path(norm);
#endif
}

std::optional<std::filesystem::path> FindChildCaseInsensitive(const std::filesystem::path& parent,
                                                            std::string_view child_name) {
  if (child_name.empty()) {
    return std::nullopt;
  }
  std::error_code ec;
  const auto exact = parent / std::filesystem::path(child_name);
  if (std::filesystem::exists(exact, ec)) {
    return exact;
  }
#ifdef _WIN32
  return std::nullopt;
#else
  if (!std::filesystem::is_directory(parent, ec)) {
    return std::nullopt;
  }
  for (const auto& entry : std::filesystem::directory_iterator(parent, ec)) {
    if (ec) {
      break;
    }
    if (EqualsIgnoreCaseAscii(entry.path().filename().string(), child_name)) {
      return entry.path();
    }
  }
  return std::nullopt;
#endif
}

std::filesystem::path ResolvePathCaseInsensitive(const std::filesystem::path& path) {
#ifdef _WIN32
  return path;
#else
  if (path.empty()) {
    return path;
  }
  const std::filesystem::path norm = NormalizeSeparators(path.string());
  std::error_code ec;
  if (std::filesystem::exists(norm, ec)) {
    return norm;
  }

  std::filesystem::path current;
  std::vector<std::string> pending_parts;
  for (const auto& part : norm) {
    const std::string s = part.string();
    if (s.empty() || s == ".") {
      continue;
    }
    if (current.empty() && part == norm.root_path()) {
      current = part;
    } else if (current.empty() && norm.is_absolute() && s == "/") {
      current = "/";
    } else {
      pending_parts.push_back(s);
    }
  }

  if (current.empty() && !norm.is_absolute()) {
    current = std::filesystem::current_path(ec);
    if (ec) {
      current = ".";
    }
  }

  bool missing_branch = false;
  for (const auto& seg : pending_parts) {
    if (missing_branch) {
      current /= seg;
      continue;
    }
    if (seg == "..") {
      current = current.parent_path();
      continue;
    }
    if (auto matched = FindChildCaseInsensitive(current, seg)) {
      current = *matched;
    } else {
      current /= seg;
      missing_branch = true;
    }
  }

  if (!norm.is_absolute() && !current.empty()) {
    const auto rel = current.lexically_relative(std::filesystem::current_path(ec));
    if (!ec && !rel.empty() && rel.native().find("..") != 0) {
      return rel;
    }
  }
  return current;
#endif
}

std::filesystem::path ResolveRelativeCaseInsensitive(
    const std::filesystem::path& base_dir, std::initializer_list<std::string_view> segments) {
  std::filesystem::path cur = base_dir;
#ifdef _WIN32
  for (const auto seg : segments) {
    cur /= std::filesystem::path(seg);
  }
  return cur;
#else
  bool missing_branch = false;
  for (const auto seg : segments) {
    if (missing_branch) {
      cur /= std::filesystem::path(seg);
      continue;
    }
    if (auto matched = FindChildCaseInsensitive(cur, seg)) {
      cur = *matched;
    } else {
      cur /= std::filesystem::path(seg);
      missing_branch = true;
    }
  }
  return cur;
#endif
}

bool IsSteamDeckEnvironment() {
#ifdef __linux__
  if (auto v = GetEnvVar("SteamDeck"); v && *v == "1") {
    return true;
  }
  if (auto v = GetEnvVar("STEAM_DECK"); v && *v == "1") {
    return true;
  }
  if (GetEnvVar("GAMESCOPE_WAYLAND_DISPLAY").has_value()) {
    return true;
  }
#endif
  return false;
}

}  // namespace stranglehold::platform
