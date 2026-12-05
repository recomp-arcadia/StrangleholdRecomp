// StrangleholdRecomp-Setup — Clean-Room Windows GUI Installer & Local Builder.
//
// Contains ZERO copyrighted game assets, binaries, or recompiled code.
// The user selects their own legally owned Xbox 360 Stranglehold ISO (or
// extracted folder). If the ReXGlue SDK is not already installed locally, this
// installer automatically downloads ReXGlue SDK v0.12.0 (win-amd64) from the
// official GitHub Releases page, validates the ISO (XDVDFS + SHA-256), extracts
// default.xex locally, runs ReXGlue codegen + Clang/Ninja Release build,
// installs stranglehold.exe + runtime DLLs, writes config.toml, and optionally
// creates a Desktop shortcut.

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <memory>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "assets/asset_manager.h"
#include "assets/xdvdfs.h"
#include "config/user_config.h"
#include "embedded_sources.h"

namespace fs = std::filesystem;

namespace {

// Control IDs
constexpr int kIdEditIso = 101;
constexpr int kIdBtnBrowseIso = 102;
constexpr int kIdBtnBrowseDir = 103;
constexpr int kIdEditSdk = 104;
constexpr int kIdBtnBrowseSdk = 105;
constexpr int kIdEditInstall = 106;
constexpr int kIdBtnBrowseInstall = 107;
constexpr int kIdComboMount = 108;
constexpr int kIdComboLang = 109;
constexpr int kIdComboRes = 110;
constexpr int kIdCheckDesktop = 111;
constexpr int kIdBtnBuild = 112;
constexpr int kIdBtnLaunch = 113;
constexpr int kIdProgress = 114;
constexpr int kIdLabelStatus = 115;
constexpr int kIdEditLog = 116;

constexpr UINT kMsgAppendLog = WM_APP + 1;
constexpr UINT kMsgSetProgress = WM_APP + 2;
constexpr UINT kMsgSetStatus = WM_APP + 3;
constexpr UINT kMsgBuildFinished = WM_APP + 4;

struct ToolchainPaths {
  fs::path vcvars64;
  fs::path cmake_dir;
  fs::path ninja_dir;
  fs::path llvm_bin;
  std::string missing_report;

  bool IsComplete() const {
    return !vcvars64.empty() && !cmake_dir.empty() && !ninja_dir.empty() && !llvm_bin.empty();
  }
};

struct BuildJobConfig {
  fs::path project_root;
  fs::path source_path;
  fs::path sdk_path;
  fs::path install_dir;
  stranglehold::config::MountMode mount_mode = stranglehold::config::MountMode::kDiscImage;
  stranglehold::config::GameLanguage language = stranglehold::config::GameLanguage::kEnglish;
  int resolution_scale = 1;
  bool create_desktop_shortcut = true;
};

struct AppState {
  HWND hwnd = nullptr;
  HFONT font = nullptr;
  HFONT font_bold = nullptr;
  HFONT font_mono = nullptr;
  fs::path project_root;
  fs::path built_exe_path;
  std::atomic<bool> building{false};
  std::thread worker;
};

AppState g_app;

std::wstring Utf8ToWide(const std::string& s) {
  if (s.empty()) return {};
  int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring out(len, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
  return out;
}

std::string WideToUtf8(std::wstring_view w) {
  if (w.empty()) return {};
  int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0,
                                nullptr, nullptr);
  std::string out(len, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), len, nullptr,
                      nullptr);
  return out;
}

void WriteHandleLine(DWORD std_handle_id, const std::string& line) {
  HANDLE h = GetStdHandle(std_handle_id);
  if (h == nullptr || h == INVALID_HANDLE_VALUE) return;
  std::string buf = line + "\n";
  DWORD written = 0;
  WriteFile(h, buf.data(), static_cast<DWORD>(buf.size()), &written, nullptr);
}

void WriteStdoutLine(const std::string& line) {
  WriteHandleLine(STD_OUTPUT_HANDLE, line);
}

void WriteStderrLine(const std::string& line) {
  WriteHandleLine(STD_ERROR_HANDLE, line);
}

void EmitProgress(double fraction, const std::string& label) {
  std::ostringstream os;
  os << "progress " << std::fixed << std::setprecision(2) << std::clamp(fraction, 0.0, 1.0) << " "
     << label;
  WriteStdoutLine(os.str());
}

std::wstring QuoteWindowsArg(std::wstring_view arg) {
  if (arg.empty()) return L"\"\"";
  if (arg.find_first_of(L" \t\n\v\"") == std::wstring_view::npos) {
    return std::wstring(arg);
  }
  std::wstring out = L"\"";
  for (std::size_t i = 0; i < arg.size(); ++i) {
    std::size_t backslashes = 0;
    while (i < arg.size() && arg[i] == L'\\') {
      ++backslashes;
      ++i;
    }
    if (i == arg.size()) {
      out.append(backslashes * 2, L'\\');
      break;
    }
    if (arg[i] == L'"') {
      out.append(backslashes * 2 + 1, L'\\');
      out.push_back(L'"');
    } else {
      out.append(backslashes, L'\\');
      out.push_back(arg[i]);
    }
  }
  out.push_back(L'"');
  return out;
}

std::wstring GetControlText(HWND hwnd, int id) {
  HWND ctrl = GetDlgItem(hwnd, id);
  int len = GetWindowTextLengthW(ctrl);
  std::wstring text(static_cast<std::size_t>(len), L'\0');
  if (len > 0) {
    GetWindowTextW(ctrl, text.data(), len + 1);
  }
  return text;
}

std::optional<std::wstring> GetEnvVarW(const wchar_t* name) {
  DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
  if (needed == 0) return std::nullopt;
  std::wstring buf(needed, L'\0');
  DWORD got = GetEnvironmentVariableW(name, buf.data(), needed);
  if (got == 0) return std::nullopt;
  buf.resize(got);
  return buf;
}

fs::path GetExecutableDir() {
  wchar_t buf[MAX_PATH]{};
  DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
  if (len > 0 && len < MAX_PATH) {
    return fs::path(buf).parent_path();
  }
  return fs::current_path();
}

fs::path FindProjectRoot() {
  std::error_code ec;
  for (const fs::path& start : {GetExecutableDir(), fs::current_path(ec)}) {
    fs::path cur = start;
    for (int depth = 0; depth < 6 && !cur.empty(); ++depth) {
      if (fs::is_regular_file(cur / "stranglehold_manifest.toml", ec) &&
          fs::is_regular_file(cur / "CMakeLists.txt", ec)) {
        return cur;
      }
      if (cur == cur.parent_path()) break;
      cur = cur.parent_path();
    }
  }
  return {};  // Empty => standalone mode (will extract embedded Clean-Room sources)
}

fs::path DefaultInstallDir() {
  if (auto local = GetEnvVarW(L"LOCALAPPDATA")) {
    return fs::path(*local) / L"StrangleholdRecomp";
  }
  return GetExecutableDir() / L"StrangleholdRecomp";
}

fs::path DefaultCachedSdkDir() {
  return DefaultInstallDir() / L"rexglue-sdk";
}

fs::path DefaultToolsCacheDir() {
  return DefaultInstallDir() / L"tools";
}

std::string EscapePsSingleQuoted(const std::string& s) {
  std::string out;
  out.reserve(s.size() + 8);
  for (char c : s) {
    if (c == '\'') {
      out += "''";
    } else {
      out.push_back(c);
    }
  }
  return out;
}

std::wstring EscapePsSingleQuotedW(const std::wstring& s) {
  std::wstring out;
  out.reserve(s.size() + 8);
  for (wchar_t c : s) {
    if (c == L'\'') {
      out += L"''";
    } else {
      out.push_back(c);
    }
  }
  return out;
}

bool ValidateRexglueSdk(const fs::path& sdk) {
  std::error_code ec;
  return !sdk.empty() && fs::is_regular_file(sdk / "bin" / "rexglue.exe", ec) &&
         fs::is_regular_file(sdk / "lib" / "cmake" / "rexglue" / "rexglueConfig.cmake", ec);
}

std::optional<fs::path> FindExtractedSdkRoot(const fs::path& base_dir) {
  if (ValidateRexglueSdk(base_dir)) return base_dir;
  std::error_code ec;
  if (!fs::is_directory(base_dir, ec)) return std::nullopt;
  for (const auto& entry : fs::directory_iterator(base_dir, ec)) {
    if (entry.is_directory(ec) && ValidateRexglueSdk(entry.path())) {
      return entry.path();
    }
  }
  return std::nullopt;
}

std::optional<fs::path> SearchPathForExe(const wchar_t* exe_name) {
  wchar_t found[MAX_PATH]{};
  if (SearchPathW(nullptr, exe_name, nullptr, MAX_PATH, found, nullptr) > 0) {
    return fs::path(found).parent_path();
  }
  return std::nullopt;
}

std::string RunProcessCapture(const std::wstring& cmdline) {
  SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
  HANDLE read_pipe = nullptr;
  HANDLE write_pipe = nullptr;
  if (!CreatePipe(&read_pipe, &write_pipe, &sa, 0)) return {};
  SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);

  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  si.hStdOutput = write_pipe;
  si.hStdError = write_pipe;

  PROCESS_INFORMATION pi{};
  std::wstring mutable_cmd = cmdline;
  BOOL ok = CreateProcessW(nullptr, mutable_cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                           nullptr, nullptr, &si, &pi);
  CloseHandle(write_pipe);
  std::string output;
  if (ok) {
    char buf[1024];
    DWORD bytes = 0;
    while (ReadFile(read_pipe, buf, sizeof(buf), &bytes, nullptr) && bytes > 0) {
      output.append(buf, bytes);
    }
    WaitForSingleObject(pi.hProcess, 10000);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
  }
  CloseHandle(read_pipe);
  return output;
}

bool IsMsvcClangDir(const fs::path& bin_dir) {
  std::error_code ec;
  if (bin_dir.empty()) return false;
  const fs::path clang_cxx = bin_dir / L"clang++.exe";
  const fs::path clang_c = bin_dir / L"clang.exe";
  if (!fs::is_regular_file(clang_cxx, ec) || !fs::is_regular_file(clang_c, ec)) {
    return false;
  }
  std::string out = RunProcessCapture(L"\"" + clang_cxx.wstring() + L"\" -dumpmachine");
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return out.find("msvc") != std::string::npos;
}

ToolchainPaths DetectToolchain(const fs::path& tools_cache_dir = {}) {
  ToolchainPaths tc;
  std::error_code ec;
  fs::path vs_llvm;

  const fs::path vswhere =
      LR"(C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe)";
  if (fs::is_regular_file(vswhere, ec)) {
    auto trim_ws = [](std::string& s) {
      while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ')) {
        s.pop_back();
      }
    };
    std::string out = RunProcessCapture(
        L"\"" + vswhere.wstring() +
        L"\" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 "
        L"-property installationPath");
    trim_ws(out);
    if (out.empty()) {
      out = RunProcessCapture(
          L"\"" + vswhere.wstring() + L"\" -latest -products * -property installationPath");
      trim_ws(out);
    }
    if (!out.empty()) {
      fs::path vs_root(Utf8ToWide(out));
      fs::path cand_vc = vs_root / L"VC" / L"Auxiliary" / L"Build" / L"vcvars64.bat";
      if (fs::is_regular_file(cand_vc, ec)) tc.vcvars64 = cand_vc;
      fs::path cand_cmake =
          vs_root / L"Common7" / L"IDE" / L"CommonExtensions" / L"Microsoft" / L"CMake" / L"CMake" /
          L"bin";
      if (fs::is_regular_file(cand_cmake / L"cmake.exe", ec)) tc.cmake_dir = cand_cmake;
      fs::path cand_ninja =
          vs_root / L"Common7" / L"IDE" / L"CommonExtensions" / L"Microsoft" / L"CMake" / L"Ninja";
      if (fs::is_regular_file(cand_ninja / L"ninja.exe", ec)) tc.ninja_dir = cand_ninja;
      fs::path cand_llvm = vs_root / L"VC" / L"Tools" / L"Llvm" / L"x64" / L"bin";
      if (fs::is_regular_file(cand_llvm / L"clang++.exe", ec)) vs_llvm = cand_llvm;
    }
  }

  auto find_in_cache = [&](const fs::path& subdir, const wchar_t* rel_exe) -> std::optional<fs::path> {
    if (tools_cache_dir.empty()) return std::nullopt;
    const fs::path base = tools_cache_dir / subdir;
    if (!fs::is_directory(base, ec)) return std::nullopt;
    const fs::path direct = base / rel_exe;
    if (fs::is_regular_file(direct, ec)) return direct.parent_path();
    for (const auto& entry : fs::directory_iterator(base, ec)) {
      if (!entry.is_directory(ec)) continue;
      const fs::path nested = entry.path() / rel_exe;
      if (fs::is_regular_file(nested, ec)) return nested.parent_path();
    }
    return std::nullopt;
  };

  if (tc.cmake_dir.empty()) {
    if (auto p = find_in_cache(L"cmake", L"bin\\cmake.exe")) {
      tc.cmake_dir = *p;
    } else if (auto p = SearchPathForExe(L"cmake.exe")) {
      tc.cmake_dir = *p;
    } else if (fs::is_regular_file(LR"(C:\Program Files\CMake\bin\cmake.exe)", ec)) {
      tc.cmake_dir = LR"(C:\Program Files\CMake\bin)";
    }
  }
  if (tc.ninja_dir.empty()) {
    if (auto p = find_in_cache(L"ninja", L"ninja.exe")) {
      tc.ninja_dir = *p;
    } else if (auto p = SearchPathForExe(L"ninja.exe")) {
      tc.ninja_dir = *p;
    }
  }
  if (IsMsvcClangDir(LR"(C:\Program Files\LLVM\bin)")) {
    tc.llvm_bin = LR"(C:\Program Files\LLVM\bin)";
  } else if (!vs_llvm.empty() && IsMsvcClangDir(vs_llvm)) {
    tc.llvm_bin = vs_llvm;
  } else if (auto p = find_in_cache(L"llvm", L"bin\\clang++.exe"); p && IsMsvcClangDir(*p)) {
    tc.llvm_bin = *p;
  } else if (auto p = SearchPathForExe(L"clang++.exe"); p && IsMsvcClangDir(*p)) {
    tc.llvm_bin = *p;
  }

  std::ostringstream missing;
  if (tc.vcvars64.empty()) {
    missing << "  - Visual Studio Build Tools (Desktop development with C++ / MSVC + Windows SDK)\n"
            << "    Install: winget install Microsoft.VisualStudio.2022.BuildTools --override \"--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended\"\n";
  }
  if (tc.llvm_bin.empty()) {
    missing << "  - LLVM / Clang (clang++.exe)\n"
            << "    Install: winget install LLVM.LLVM\n";
  }
  if (tc.cmake_dir.empty()) {
    missing << "  - CMake (>= 3.25)\n"
            << "    Install: winget install Kitware.CMake\n";
  }
  if (tc.ninja_dir.empty()) {
    missing << "  - Ninja Build\n"
            << "    Install: winget install Ninja-build.Ninja\n";
  }
  tc.missing_report = missing.str();
  return tc;
}

void PostLog(HWND hwnd, const std::string& line) {
  auto* copy = new std::string(line);
  PostMessageW(hwnd, kMsgAppendLog, 0, reinterpret_cast<LPARAM>(copy));
}

void PostStatus(HWND hwnd, const std::string& text) {
  auto* copy = new std::string(text);
  PostMessageW(hwnd, kMsgSetStatus, 0, reinterpret_cast<LPARAM>(copy));
}

void PostProgress(HWND hwnd, int percent) {
  PostMessageW(hwnd, kMsgSetProgress, static_cast<WPARAM>(std::clamp(percent, 0, 100)), 0);
}

int RunCommandStreaming(const std::wstring& cmdline, const fs::path& cwd,
                        const std::function<void(const std::string&)>& on_line) {
  SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
  HANDLE read_pipe = nullptr;
  HANDLE write_pipe = nullptr;
  if (!CreatePipe(&read_pipe, &write_pipe, &sa, 0)) return -1;
  SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);

  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  si.hStdOutput = write_pipe;
  si.hStdError = write_pipe;

  PROCESS_INFORMATION pi{};
  std::wstring mutable_cmd = cmdline;
  BOOL ok = CreateProcessW(nullptr, mutable_cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                           nullptr, cwd.wstring().c_str(), &si, &pi);
  CloseHandle(write_pipe);
  if (!ok) {
    CloseHandle(read_pipe);
    return -1;
  }

  std::string pending;
  char buf[2048];
  DWORD bytes = 0;
  while (ReadFile(read_pipe, buf, sizeof(buf), &bytes, nullptr) && bytes > 0) {
    pending.append(buf, bytes);
    std::size_t nl = 0;
    while ((nl = pending.find('\n')) != std::string::npos) {
      std::string line = pending.substr(0, nl);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      on_line(line);
      pending.erase(0, nl + 1);
    }
  }
  if (!pending.empty()) {
    if (pending.back() == '\r') pending.pop_back();
    on_line(pending);
  }

  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD exit_code = 1;
  GetExitCodeProcess(pi.hProcess, &exit_code);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  CloseHandle(read_pipe);
  return static_cast<int>(exit_code);
}

using LogCallback = std::function<void(const std::string&)>;
using StatusCallback = std::function<void(const std::string&)>;

/**
 * Automatically downloads ReXGlue SDK v0.12.0 (win-amd64) from official GitHub
 * Releases into `dest_dir` using built-in Windows PowerShell + tar.exe.
 */
std::optional<fs::path> DownloadRexglueSdk(const fs::path& dest_dir, const LogCallback& on_log,
                                           const StatusCallback& on_status,
                                           std::string& error_out) {
  std::error_code ec;
  fs::create_directories(dest_dir, ec);
  if (ec) {
    error_out = "Failed to create ReXGlue SDK directory: " + ec.message();
    return std::nullopt;
  }

  const fs::path temp_ps1 = fs::temp_directory_path(ec) / L"stranglehold_fetch_rexglue.ps1";
  const fs::path temp_zip = fs::temp_directory_path(ec) / L"rexglue-sdk-win-amd64.zip";

  {
    std::ofstream ps(temp_ps1, std::ios::trunc);
    ps << "$ErrorActionPreference = 'Stop'\n"
       << "$ProgressPreference = 'SilentlyContinue'\n"
       << "$headers = @{ 'User-Agent' = 'StrangleholdRecomp-Setup' }\n"
       << "$urls = @(\n"
       << "  'https://api.github.com/repos/rexglue/rexglue-sdk/releases/tags/v0.12.0',\n"
       << "  'https://api.github.com/repos/rexglue/rexglue-sdk/releases/tags/0.12.0',\n"
       << "  'https://api.github.com/repos/rexglue/rexglue-sdk/releases/latest'\n"
       << ")\n"
       << "$release = $null\n"
       << "foreach ($u in $urls) {\n"
       << "  try {\n"
       << "    Write-Output \"[SDK] Querying $u ...\"\n"
       << "    $release = Invoke-RestMethod -Uri $u -Headers $headers -TimeoutSec 30\n"
       << "    if ($release -and $release.assets) { break }\n"
       << "  } catch {}\n"
       << "}\n"
       << "if (-not $release) { throw 'Could not fetch ReXGlue release metadata from GitHub.' }\n"
       << "$asset = $release.assets | Where-Object { $_.name -match 'win' -and ($_.name -match 'amd64|x64') -and $_.name -match '\\.zip$' } | Select-Object -First 1\n"
       << "if (-not $asset) { $asset = $release.assets | Where-Object { $_.name -match 'win' -and $_.name -match '\\.zip$' } | Select-Object -First 1 }\n"
       << "if (-not $asset) { throw 'No Windows x64 ZIP asset found in ReXGlue GitHub release.' }\n"
       << "Write-Output \"[SDK] Downloading $($asset.name) ($([math]::Round($asset.size / 1MB, 1)) MB)...\"\n"
       << "$zipPath = '" << EscapePsSingleQuoted(temp_zip.string()) << "'\n"
       << "$destDir = '" << EscapePsSingleQuoted(dest_dir.string()) << "'\n"
       << "if (Get-Command curl.exe -ErrorAction SilentlyContinue) {\n"
       << "  & curl.exe -fL --retry 3 -o $zipPath $asset.browser_download_url\n"
       << "  if ($LASTEXITCODE -ne 0) { throw \"curl.exe failed with exit code $LASTEXITCODE\" }\n"
       << "} else {\n"
       << "  Invoke-WebRequest -Uri $asset.browser_download_url -OutFile $zipPath -Headers $headers\n"
       << "}\n"
       << "Write-Output '[SDK] Extracting ReXGlue SDK archive...'\n"
       << "if (Get-Command tar.exe -ErrorAction SilentlyContinue) {\n"
       << "  & tar.exe -xmf $zipPath -C $destDir\n"
       << "  if ($LASTEXITCODE -ne 0) {\n"
       << "    Expand-Archive -Path $zipPath -DestinationPath $destDir -Force\n"
       << "    $global:LASTEXITCODE = 0\n"
       << "  }\n"
       << "} else {\n"
       << "  Expand-Archive -Path $zipPath -DestinationPath $destDir -Force\n"
       << "}\n"
       << "Remove-Item -Path $zipPath -Force -ErrorAction SilentlyContinue\n"
       << "Write-Output '[SDK] ReXGlue SDK download and extraction complete.'\n"
       << "exit 0\n";
  }

  if (on_status) on_status("Downloading ReXGlue SDK from GitHub Releases...");
  const std::wstring cmd =
      L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File \"" + temp_ps1.wstring() + L"\"";
  int rc = RunCommandStreaming(cmd, dest_dir, [&](const std::string& line) {
    if (!line.empty() && on_log) on_log(line);
  });
  fs::remove(temp_ps1, ec);
  fs::remove(temp_zip, ec);

  if (rc != 0) {
    error_out = "Automatic ReXGlue SDK download failed (exit code " + std::to_string(rc) +
                "). Check your internet connection or select an existing ReXGlue SDK folder.";
    return std::nullopt;
  }

  auto found = FindExtractedSdkRoot(dest_dir);
  if (!found) {
    error_out =
        "ReXGlue SDK archive extracted, but bin/rexglue.exe was not found inside: " +
        dest_dir.string();
    return std::nullopt;
  }
  return found;
}

bool RunTempPowerShellScript(const std::wstring& filename, const std::string& script_body,
                             const fs::path& cwd, const LogCallback& on_log,
                             int& exit_code_out) {
  std::error_code ec;
  const fs::path temp_ps1 = fs::temp_directory_path(ec) / filename;
  {
    std::ofstream ps(temp_ps1, std::ios::trunc);
    if (!ps) {
      exit_code_out = -1;
      return false;
    }
    ps << script_body;
  }
  const std::wstring cmd =
      L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File \"" + temp_ps1.wstring() + L"\"";
  exit_code_out = RunCommandStreaming(cmd, cwd.empty() ? fs::temp_directory_path(ec) : cwd,
                                      [&](const std::string& line) {
                                        if (!line.empty() && on_log) on_log(line);
                                      });
  fs::remove(temp_ps1, ec);
  return exit_code_out == 0;
}

bool InstallVsBuildTools(const LogCallback& on_log, const StatusCallback& on_status,
                         std::string& error_out) {
  std::error_code ec;
  const fs::path temp_exe = fs::temp_directory_path(ec) / L"vs_buildtools.exe";
  if (on_status) on_status("Installing Visual Studio Build Tools (MSVC + Windows SDK)...");
  if (on_log) {
    on_log("[TOOLS] Downloading Visual Studio Build Tools bootstrapper...");
  }

  std::ostringstream ps;
  ps << "$ErrorActionPreference = 'Stop'\n"
     << "$ProgressPreference = 'SilentlyContinue'\n"
     << "$exePath = '" << EscapePsSingleQuoted(temp_exe.string()) << "'\n"
     << "$url = 'https://aka.ms/vs/17/release/vs_buildtools.exe'\n"
     << "if (Get-Command curl.exe -ErrorAction SilentlyContinue) {\n"
     << "  & curl.exe -fL --retry 3 -o $exePath $url\n"
     << "  if ($LASTEXITCODE -ne 0) { throw \"curl.exe failed with exit code $LASTEXITCODE\" }\n"
     << "} else {\n"
     << "  Invoke-WebRequest -Uri $url -OutFile $exePath\n"
     << "}\n"
     << "Write-Output '[TOOLS] Launching Visual Studio Build Tools installer (UAC prompt may appear)...'\n"
     << "$args = @('--passive','--wait','--norestart','--nocache',"
        "'--add','Microsoft.VisualStudio.Workload.VCTools',"
        "'--add','Microsoft.VisualStudio.Component.VC.CMake.Project','--includeRecommended')\n"
     << "$p = Start-Process -FilePath $exePath -ArgumentList $args -Wait -PassThru\n"
     << "Remove-Item -Path $exePath -Force -ErrorAction SilentlyContinue\n"
     << "Write-Output \"[TOOLS] Visual Studio Build Tools exited with code $($p.ExitCode).\"\n"
     << "if ($p.ExitCode -ne 0 -and $p.ExitCode -ne 3010) { exit $p.ExitCode }\n"
     << "exit 0\n";

  int rc = 0;
  bool ok = RunTempPowerShellScript(L"stranglehold_install_vsbt.ps1", ps.str(),
                                    fs::temp_directory_path(ec), on_log, rc);
  fs::remove(temp_exe, ec);
  if (!ok) {
    error_out = "Automatic installation of Visual Studio Build Tools failed (exit code " +
                std::to_string(rc) +
                "). Install Desktop development with C++ manually or re-run Setup.";
    return false;
  }
  return true;
}

bool InstallLlvmClang(const LogCallback& on_log, const StatusCallback& on_status,
                      std::string& error_out) {
  std::error_code ec;
  if (on_status) on_status("Installing LLVM / Clang++...");

  if (SearchPathForExe(L"winget.exe")) {
    if (on_log) on_log("[TOOLS] Installing LLVM/Clang via winget (LLVM.LLVM)...");
    const std::wstring wcmd =
        L"winget.exe install --id LLVM.LLVM --exact --silent "
        L"--accept-package-agreements --accept-source-agreements";
    int wrc = RunCommandStreaming(wcmd, fs::temp_directory_path(ec), [&](const std::string& line) {
      if (!line.empty() && on_log) on_log(line);
    });
    auto path_clang = SearchPathForExe(L"clang++.exe");
    if (wrc == 0 && (IsMsvcClangDir(LR"(C:\Program Files\LLVM\bin)") ||
                     (path_clang && IsMsvcClangDir(*path_clang)))) {
      return true;
    }
    if (on_log) {
      on_log("[TOOLS] winget LLVM install did not complete (exit code " + std::to_string(wrc) +
             "); falling back to GitHub Releases...");
    }
  }

  const fs::path temp_exe = fs::temp_directory_path(ec) / L"LLVM-win64.exe";
  if (on_log) on_log("[TOOLS] Downloading LLVM/Clang installer from GitHub Releases...");

  std::ostringstream ps;
  ps << "$ErrorActionPreference = 'Stop'\n"
     << "$ProgressPreference = 'SilentlyContinue'\n"
     << "$headers = @{ 'User-Agent' = 'StrangleholdRecomp-Setup' }\n"
     << "$release = Invoke-RestMethod -Uri 'https://api.github.com/repos/llvm/llvm-project/releases/latest' -Headers $headers -TimeoutSec 30\n"
     << "$asset = $release.assets | Where-Object { $_.name -match '^LLVM-.*-win64\\.exe$' } | Select-Object -First 1\n"
     << "if (-not $asset) { throw 'No LLVM win64 installer found in latest GitHub release.' }\n"
     << "Write-Output \"[TOOLS] Downloading $($asset.name)...\"\n"
     << "$exePath = '" << EscapePsSingleQuoted(temp_exe.string()) << "'\n"
     << "if (Get-Command curl.exe -ErrorAction SilentlyContinue) {\n"
     << "  & curl.exe -fL --retry 3 -o $exePath $asset.browser_download_url\n"
     << "  if ($LASTEXITCODE -ne 0) { throw \"curl.exe failed with exit code $LASTEXITCODE\" }\n"
     << "} else {\n"
     << "  Invoke-WebRequest -Uri $asset.browser_download_url -OutFile $exePath -Headers $headers\n"
     << "}\n"
     << "Write-Output '[TOOLS] Running LLVM silent installer (UAC prompt may appear)...'\n"
     << "$p = Start-Process -FilePath $exePath -ArgumentList @('/S') -Wait -PassThru\n"
     << "Remove-Item -Path $exePath -Force -ErrorAction SilentlyContinue\n"
     << "if ($p.ExitCode -ne 0) { exit $p.ExitCode }\n"
     << "exit 0\n";

  int rc = 0;
  bool ok = RunTempPowerShellScript(L"stranglehold_install_llvm.ps1", ps.str(),
                                    fs::temp_directory_path(ec), on_log, rc);
  fs::remove(temp_exe, ec);
  if (!ok) {
    error_out = "Automatic installation of LLVM/Clang failed (exit code " + std::to_string(rc) +
                "). Install LLVM manually (`winget install LLVM.LLVM`).";
    return false;
  }
  return true;
}

bool InstallPortableToolZip(const std::string& tool_name, const std::string& api_url,
                            const std::string& asset_regex, const fs::path& dest_dir,
                            const LogCallback& on_log, std::string& error_out) {
  std::error_code ec;
  fs::create_directories(dest_dir, ec);
  if (ec) {
    error_out = "Failed to create " + tool_name + " directory: " + ec.message();
    return false;
  }
  const fs::path temp_zip =
      fs::temp_directory_path(ec) / Utf8ToWide("stranglehold_" + tool_name + ".zip");

  std::ostringstream ps;
  ps << "$ErrorActionPreference = 'Stop'\n"
     << "$ProgressPreference = 'SilentlyContinue'\n"
     << "$headers = @{ 'User-Agent' = 'StrangleholdRecomp-Setup' }\n"
     << "$release = Invoke-RestMethod -Uri '" << api_url << "' -Headers $headers -TimeoutSec 30\n"
     << "$asset = $release.assets | Where-Object { $_.name -match '" << asset_regex
     << "' } | Select-Object -First 1\n"
     << "if (-not $asset) { throw 'No matching Windows x64 archive found in " << tool_name
     << " release.' }\n"
     << "Write-Output \"[TOOLS] Downloading $($asset.name)...\"\n"
     << "$zipPath = '" << EscapePsSingleQuoted(temp_zip.string()) << "'\n"
     << "$destDir = '" << EscapePsSingleQuoted(dest_dir.string()) << "'\n"
     << "if (Get-Command curl.exe -ErrorAction SilentlyContinue) {\n"
     << "  & curl.exe -fL --retry 3 -o $zipPath $asset.browser_download_url\n"
     << "  if ($LASTEXITCODE -ne 0) { throw \"curl.exe failed with exit code $LASTEXITCODE\" }\n"
     << "} else {\n"
     << "  Invoke-WebRequest -Uri $asset.browser_download_url -OutFile $zipPath -Headers $headers\n"
     << "}\n"
     << "Write-Output '[TOOLS] Extracting " << tool_name << "...'\n"
     << "if (Get-Command tar.exe -ErrorAction SilentlyContinue) {\n"
     << "  & tar.exe -xmf $zipPath -C $destDir\n"
     << "  if ($LASTEXITCODE -ne 0) {\n"
     << "    Expand-Archive -Path $zipPath -DestinationPath $destDir -Force\n"
     << "    $global:LASTEXITCODE = 0\n"
     << "  }\n"
     << "} else {\n"
     << "  Expand-Archive -Path $zipPath -DestinationPath $destDir -Force\n"
     << "}\n"
     << "Remove-Item -Path $zipPath -Force -ErrorAction SilentlyContinue\n"
     << "exit 0\n";

  int rc = 0;
  bool ok = RunTempPowerShellScript(Utf8ToWide("stranglehold_install_" + tool_name + ".ps1"),
                                    ps.str(), dest_dir, on_log, rc);
  fs::remove(temp_zip, ec);
  if (!ok) {
    error_out = "Automatic download of portable " + tool_name + " failed (exit code " +
                std::to_string(rc) + ").";
    return false;
  }
  return true;
}

bool InstallPortableCmake(const fs::path& tools_cache_dir, const LogCallback& on_log,
                          const StatusCallback& on_status, std::string& error_out) {
  if (on_status) on_status("Downloading portable CMake...");
  return InstallPortableToolZip("cmake", "https://api.github.com/repos/Kitware/CMake/releases/latest",
                                "^cmake-.*-windows-x86_64\\.zip$", tools_cache_dir / L"cmake",
                                on_log, error_out);
}

bool InstallPortableNinja(const fs::path& tools_cache_dir, const LogCallback& on_log,
                          const StatusCallback& on_status, std::string& error_out) {
  if (on_status) on_status("Downloading portable Ninja...");
  return InstallPortableToolZip("ninja",
                                "https://api.github.com/repos/ninja-build/ninja/releases/latest",
                                "^ninja-win\\.zip$", tools_cache_dir / L"ninja", on_log, error_out);
}

bool EnsureToolchainInstalled(const fs::path& tools_cache_dir, ToolchainPaths& tc,
                              const LogCallback& on_log, const StatusCallback& on_status,
                              const std::function<void(double, const std::string&)>& on_progress,
                              std::string& error_out) {
  tc = DetectToolchain(tools_cache_dir);
  if (tc.IsComplete()) return true;

  if (tc.vcvars64.empty()) {
    if (on_progress) on_progress(0.04, "Installing Visual Studio Build Tools (C++ workload)...");
    if (!InstallVsBuildTools(on_log, on_status, error_out)) return false;
    tc = DetectToolchain(tools_cache_dir);
  }
  if (tc.llvm_bin.empty()) {
    if (on_progress) on_progress(0.06, "Installing LLVM / Clang++...");
    if (!InstallLlvmClang(on_log, on_status, error_out)) return false;
    tc = DetectToolchain(tools_cache_dir);
  }
  if (tc.cmake_dir.empty()) {
    if (on_progress) on_progress(0.08, "Downloading portable CMake...");
    if (!InstallPortableCmake(tools_cache_dir, on_log, on_status, error_out)) return false;
    tc = DetectToolchain(tools_cache_dir);
  }
  if (tc.ninja_dir.empty()) {
    if (on_progress) on_progress(0.09, "Downloading portable Ninja...");
    if (!InstallPortableNinja(tools_cache_dir, on_log, on_status, error_out)) return false;
    tc = DetectToolchain(tools_cache_dir);
  }

  if (!tc.IsComplete()) {
    error_out = "Required build tools are still missing after installation:\n\n" +
                tc.missing_report;
    return false;
  }
  return true;
}

bool CreateDesktopShortcut(const fs::path& target_exe, const fs::path& work_dir) {
  wchar_t desktop[MAX_PATH]{};
  if (FAILED(SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, 0, desktop))) {
    return false;
  }
  const fs::path lnk_path = fs::path(desktop) / L"StrangleholdRecomp.lnk";

  HRESULT hr_init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  bool uninit = SUCCEEDED(hr_init);
  bool ok = false;
  IShellLinkW* link = nullptr;
  if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                 reinterpret_cast<void**>(&link)))) {
    link->SetPath(target_exe.wstring().c_str());
    link->SetWorkingDirectory(work_dir.wstring().c_str());
    link->SetDescription(L"StrangleholdRecomp (Native PC Recompilation)");
    IPersistFile* pf = nullptr;
    if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&pf)))) {
      ok = SUCCEEDED(pf->Save(lnk_path.wstring().c_str(), TRUE));
      pf->Release();
    }
    link->Release();
  }
  if (uninit) CoUninitialize();
  return ok;
}

bool ExtractEmbeddedCleanRoomSources(const fs::path& dest_dir, const LogCallback& on_log,
                                     std::string& error_out) {
  std::error_code ec;
  fs::create_directories(dest_dir, ec);
  if (ec) {
    error_out = "Failed to create build workspace directory: " + ec.message();
    return false;
  }

  const fs::path temp_zip = fs::temp_directory_path(ec) / L"stranglehold_cleanroom_src.zip";
  {
    std::ofstream zf(temp_zip, std::ios::binary | std::ios::trunc);
    if (!zf) {
      error_out = "Failed to write temporary source archive: " + temp_zip.string();
      return false;
    }
    zf.write(reinterpret_cast<const char*>(stranglehold::installer::kEmbeddedSourcesZip),
             static_cast<std::streamsize>(stranglehold::installer::kEmbeddedSourcesZipSize));
    if (!zf) {
      error_out = "Failed to flush temporary source archive.";
      return false;
    }
  }

  int rc = -1;
  bool tried_tar = false;
  if (SearchPathForExe(L"tar.exe")) {
    tried_tar = true;
    const std::wstring tar_cmd =
        L"tar.exe -xmf \"" + temp_zip.wstring() + L"\" -C \"" + dest_dir.wstring() + L"\"";
    rc = RunCommandStreaming(tar_cmd, dest_dir, [&](const std::string& line) {
      if (!line.empty() && on_log) on_log(line);
    });
  }

  bool extracted = (rc == 0 && fs::is_regular_file(dest_dir / "stranglehold_manifest.toml", ec));
  if (!extracted) {
    if (tried_tar && on_log) {
      on_log("[SETUP] tar.exe extraction failed (exit code " + std::to_string(rc) +
             "); falling back to PowerShell Expand-Archive...");
    }
    const std::wstring ps_cmd =
        L"powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "
        L"\"Expand-Archive -Path '" +
        EscapePsSingleQuotedW(temp_zip.wstring()) + L"' -DestinationPath '" +
        EscapePsSingleQuotedW(dest_dir.wstring()) + L"' -Force\"";
    rc = RunCommandStreaming(ps_cmd, dest_dir, [&](const std::string& line) {
      if (!line.empty() && on_log) on_log(line);
    });
    extracted = (rc == 0 && fs::is_regular_file(dest_dir / "stranglehold_manifest.toml", ec));
  }

  fs::remove(temp_zip, ec);

  if (!extracted) {
    error_out = "Failed to extract embedded Clean-Room build sources (exit code " +
                std::to_string(rc) + ").";
    return false;
  }
  return true;
}

using CompileProgressCallback = std::function<void(int cur, int total)>;

bool HasBatchUnsafeChars(std::wstring_view s) {
  return s.find_first_of(L"()&^!%") != std::wstring_view::npos;
}

fs::path ResolveSafeVcvarsTempDir(const fs::path& temp_dir) {
  std::error_code ec;
  if (!temp_dir.empty() && !HasBatchUnsafeChars(temp_dir.wstring())) {
    return temp_dir;
  }

  if (!temp_dir.empty()) {
    wchar_t short_buf[MAX_PATH]{};
    DWORD n = GetShortPathNameW(temp_dir.wstring().c_str(), short_buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH && !HasBatchUnsafeChars(short_buf)) {
      return fs::path(short_buf);
    }
  }

  if (auto local = GetEnvVarW(L"LOCALAPPDATA")) {
    fs::path cand = fs::path(*local) / L"Temp";
    fs::create_directories(cand, ec);
    if (fs::is_directory(cand, ec) && !HasBatchUnsafeChars(cand.wstring())) {
      return cand;
    }
  }

  if (auto sys_root = GetEnvVarW(L"SystemRoot")) {
    fs::path cand = fs::path(*sys_root) / L"Temp";
    if (fs::is_directory(cand, ec) && !HasBatchUnsafeChars(cand.wstring())) {
      return cand;
    }
  }
  return temp_dir;
}

int RunCmakeBuild(const ToolchainPaths& tc, const fs::path& project_root, const fs::path& sdk_root,
                  const LogCallback& on_log, const CompileProgressCallback& on_compile_progress) {
  std::error_code ec;
  const fs::path clang_c = tc.llvm_bin / L"clang.exe";
  const fs::path clang_cxx = tc.llvm_bin / L"clang++.exe";
  const fs::path build_dir = project_root / L"out" / L"build" / L"win-amd64";
  const fs::path cache_file = build_dir / L"CMakeCache.txt";
  if (fs::is_regular_file(cache_file, ec)) {
    auto normalize_path = [](std::string s) {
      std::replace(s.begin(), s.end(), '\\', '/');
      std::transform(s.begin(), s.end(), s.begin(),
                     [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
      return s;
    };
    const std::string expected_cxx = normalize_path(clang_cxx.generic_string());
    std::string cached_cxx;
    std::ifstream cf(cache_file);
    std::string line;
    while (std::getline(cf, line)) {
      constexpr std::string_view kPrefix1 = "CMAKE_CXX_COMPILER:FILEPATH=";
      constexpr std::string_view kPrefix2 = "CMAKE_CXX_COMPILER:STRING=";
      if (line.rfind(kPrefix1, 0) == 0) {
        cached_cxx = normalize_path(line.substr(kPrefix1.size()));
        break;
      }
      if (line.rfind(kPrefix2, 0) == 0) {
        cached_cxx = normalize_path(line.substr(kPrefix2.size()));
        break;
      }
    }
    if (cached_cxx.empty() || cached_cxx != expected_cxx) {
      if (on_log) on_log("[SETUP] Clearing stale CMake build cache (compiler changed)...");
      fs::remove_all(build_dir, ec);
    }
  }

  const unsigned int jobs = std::max(1u, std::min(std::thread::hardware_concurrency(), 6u));
  const fs::path raw_temp = fs::temp_directory_path(ec);
  const fs::path safe_vcvars_temp = ResolveSafeVcvarsTempDir(raw_temp);
  const fs::path temp_cmd = raw_temp / L"stranglehold_setup_build.cmd";
  {
    std::ofstream bf(temp_cmd, std::ios::trunc);
    bf << "@echo off\r\n"
       << "set \"_SH_ORIG_TEMP=%TEMP%\"\r\n"
       << "set \"_SH_ORIG_TMP=%TMP%\"\r\n"
       << "set \"TEMP=" << safe_vcvars_temp.string() << "\"\r\n"
       << "set \"TMP=" << safe_vcvars_temp.string() << "\"\r\n"
       << "call \"" << tc.vcvars64.string() << "\" >nul\r\n"
       << "if errorlevel 1 exit /b 1\r\n"
       << "set \"TEMP=%_SH_ORIG_TEMP%\"\r\n"
       << "set \"TMP=%_SH_ORIG_TMP%\"\r\n"
       << "set \"PATH=" << tc.llvm_bin.string() << ";" << tc.cmake_dir.string() << ";"
       << tc.ninja_dir.string() << ";%PATH%\"\r\n"
       << "set \"REXGLUE_SDK=" << sdk_root.string() << "\"\r\n"
       << "echo [SETUP] Configuring CMake preset win-amd64...\r\n"
       << "cmake --preset win-amd64 \"-DREXGLUE_SDK_DIR=" << sdk_root.generic_string()
       << "\" \"-DCMAKE_C_COMPILER=" << clang_c.generic_string()
       << "\" \"-DCMAKE_CXX_COMPILER=" << clang_cxx.generic_string() << "\"\r\n"
       << "if errorlevel 1 exit /b 1\r\n"
       << "echo [SETUP] Building Release stranglehold.exe (jobs=" << jobs << ")...\r\n"
       << "cmake --build --preset win-amd64-release --target stranglehold -j " << jobs << "\r\n"
       << "if errorlevel 1 exit /b 1\r\n";
  }

  std::regex ninja_re(R"(^\[(\d+)/(\d+)\]\s+(.+)$)");
  int rc = RunCommandStreaming(
      L"cmd.exe /d /c call \"" + temp_cmd.wstring() + L"\"", project_root,
      [&](const std::string& line) {
        if (line.find("warning: loop not vectorized") != std::string::npos ||
            line.find("for (size_t i = 0") != std::string::npos ||
            line.find("In file included from") != std::string::npos ||
            line.find("warnings generated.") != std::string::npos) {
          return;
        }
        std::smatch m;
        if (std::regex_match(line, m, ninja_re)) {
          int cur = std::stoi(m[1].str());
          int tot = std::max(1, std::stoi(m[2].str()));
          if (on_compile_progress) on_compile_progress(cur, tot);
        }
        if (!line.empty() && on_log) on_log(line);
      });
  fs::remove(temp_cmd, ec);
  return rc;
}

bool CopyReleaseOutputs(const fs::path& release_dir, const fs::path& dest_dir,
                        std::string& error_out) {
  std::error_code ec;
  const fs::path built_exe = release_dir / "stranglehold.exe";
  if (!fs::is_regular_file(built_exe, ec)) {
    error_out = "Build succeeded, but stranglehold.exe was not found in: " + release_dir.string();
    return false;
  }
  fs::create_directories(dest_dir, ec);
  if (ec) {
    error_out = "Failed to create output directory: " + ec.message();
    return false;
  }
  for (const auto& entry : fs::directory_iterator(release_dir, ec)) {
    if (!entry.is_regular_file(ec)) continue;
    const auto ext = entry.path().extension().string();
    const auto name = entry.path().filename().string();
    if (name == "stranglehold.exe" || ext == ".dll" || ext == ".DLL") {
      fs::copy_file(entry.path(), dest_dir / entry.path().filename(),
                    fs::copy_options::overwrite_existing, ec);
      if (ec) {
        error_out = "Failed to copy " + name + ": " + ec.message();
        return false;
      }
    }
  }
  return true;
}

void RunInstallerWorker(HWND hwnd, BuildJobConfig job) {
  auto finish = [&](bool success, const std::string& summary) {
    auto* msg = new std::string(summary);
    PostMessageW(hwnd, kMsgBuildFinished, success ? 1 : 0, reinterpret_cast<LPARAM>(msg));
  };

  PostProgress(hwnd, 2);
  PostStatus(hwnd, "Checking local build toolchain...");
  PostLog(hwnd, "=== StrangleholdRecomp Clean-Room Setup & Builder ===");

  // 1. Verify or unpack embedded Clean-Room project sources
  std::error_code ec;
  if (job.project_root.empty() ||
      !fs::is_regular_file(job.project_root / "stranglehold_manifest.toml", ec)) {
    job.project_root = job.install_dir / "build_src";
    PostStatus(hwnd, "Unpacking embedded Clean-Room build sources...");
    PostLog(hwnd, "Standalone mode: unpacking Clean-Room sources to " + job.project_root.string());
    std::string unpack_err;
    if (!ExtractEmbeddedCleanRoomSources(
            job.project_root, [&](const std::string& line) { PostLog(hwnd, line); }, unpack_err)) {
      finish(false, unpack_err);
      return;
    }
  }

  ToolchainPaths tc;
  std::string tc_err;
  if (!EnsureToolchainInstalled(
          DefaultToolsCacheDir(), tc, [&](const std::string& line) { PostLog(hwnd, line); },
          [&](const std::string& st) { PostStatus(hwnd, st); },
          [&](double frac, const std::string& label) {
            PostProgress(hwnd, std::clamp(static_cast<int>(frac * 80.0), 3, 7));
            PostStatus(hwnd, label);
          },
          tc_err)) {
    PostLog(hwnd, "ERROR: " + tc_err);
    finish(false, tc_err);
    return;
  }
  PostLog(hwnd, "Toolchain OK: VS Build Tools, Clang++, CMake, and Ninja detected.");
  PostProgress(hwnd, 8);

  // 2. Resolve or automatically download ReXGlue SDK
  fs::path sdk_root;
  if (auto existing = FindExtractedSdkRoot(job.sdk_path)) {
    sdk_root = *existing;
    PostLog(hwnd, "Using local ReXGlue SDK: " + sdk_root.string());
  } else if (auto cached = FindExtractedSdkRoot(DefaultCachedSdkDir())) {
    sdk_root = *cached;
    PostLog(hwnd, "Using cached ReXGlue SDK: " + sdk_root.string());
  } else {
    const fs::path download_dest =
        job.sdk_path.empty() ? DefaultCachedSdkDir() : job.sdk_path;
    PostLog(hwnd, "ReXGlue SDK not found locally — downloading v0.12.0 to: " +
                      download_dest.string());
    std::string dl_err;
    auto downloaded = DownloadRexglueSdk(
        download_dest, [&](const std::string& line) { PostLog(hwnd, line); },
        [&](const std::string& st) { PostStatus(hwnd, st); }, dl_err);
    if (!downloaded) {
      PostLog(hwnd, "ERROR: " + dl_err);
      finish(false, dl_err);
      return;
    }
    sdk_root = *downloaded;
    PostLog(hwnd, "ReXGlue SDK ready at: " + sdk_root.string());
  }
  PostProgress(hwnd, 14);

  // 3. Validate user's Stranglehold ISO / folder (Clean-Room SHA-256 + structure check)
  PostStatus(hwnd, "Validating Stranglehold game files (XDVDFS / SHA-256)...");
  auto report = stranglehold::assets::ValidateGameSource(job.source_path);
  if (!report.valid) {
    std::ostringstream err;
    err << "The selected game files are invalid:\n";
    for (const auto& e : report.errors) err << "  - " << e << "\n";
    PostLog(hwnd, err.str());
    finish(false, err.str());
    return;
  }
  PostLog(hwnd, "Game files validated: " + report.resolved_source.string());
  PostLog(hwnd, "  default.xex SHA-256: " + report.xex_sha256 +
                    (report.matched_edition.empty() ? " (unrecognized region)"
                                                    : (" (" + report.matched_edition + ")")));
  PostLog(hwnd, "  CookedXenon: " + std::to_string(report.cooked_package_count) +
                    " packages, Movies: " + std::to_string(report.movie_count) + " Bink videos");
  PostProgress(hwnd, 18);

  // 4. Extract default.xex locally into <project_root>/local_game_data/ for rexglue codegen
  const fs::path codegen_data_dir = job.project_root / "local_game_data";
  fs::create_directories(codegen_data_dir, ec);
  if (report.source_kind == stranglehold::assets::SourceKind::kIsoFile) {
    PostStatus(hwnd, "Extracting default.xex locally for ReXGlue codegen...");
    auto opened = stranglehold::assets::OpenXdvdfsIso(report.resolved_source);
    std::string ext_err;
    if (!opened.ok ||
        !stranglehold::assets::ExtractXdvdfsIso(opened.image, codegen_data_dir, true, ext_err)) {
      finish(false, "Failed to extract default.xex: " + (opened.ok ? ext_err : opened.error));
      return;
    }
    PostLog(hwnd, "Extracted default.xex locally to: " + codegen_data_dir.string());
  } else {
    fs::copy_file(report.resolved_source / "default.xex", codegen_data_dir / "default.xex",
                  fs::copy_options::overwrite_existing, ec);
    if (ec) {
      finish(false, "Failed to copy default.xex for codegen: " + ec.message());
      return;
    }
  }
  PostProgress(hwnd, 22);

  // 5. Run CMake configure + Release build
  PostStatus(hwnd, "Configuring CMake & recompiling Stranglehold (approx. 3-5 min)...");
  int rc = RunCmakeBuild(
      tc, job.project_root, sdk_root, [&](const std::string& line) { PostLog(hwnd, line); },
      [&](int cur, int tot) {
        int pct = 24 + (cur * 66) / tot;
        PostProgress(hwnd, pct);
        PostStatus(hwnd, "Compiling [" + std::to_string(cur) + "/" + std::to_string(tot) + "]...");
      });

  if (rc != 0) {
    finish(false, "Build failed with exit code " + std::to_string(rc) +
                      ". See the build log above for details.");
    return;
  }
  PostProgress(hwnd, 90);

  // 6. Install built Release stranglehold.exe + runtime DLLs
  PostStatus(hwnd, "Installing stranglehold.exe and runtime DLLs...");
  const fs::path release_dir = job.project_root / "out" / "build" / "win-amd64" / "Release";
  std::string copy_err;
  if (!CopyReleaseOutputs(release_dir, job.install_dir, copy_err)) {
    finish(false, copy_err);
    return;
  }
  PostLog(hwnd, "Installed executable & runtime DLLs to: " + job.install_dir.string());
  PostProgress(hwnd, 94);

  // 7. Prepare runtime game data in install_dir
  fs::path runtime_data_dir = job.install_dir / "game_data";
  if (report.source_kind == stranglehold::assets::SourceKind::kIsoFile) {
    const bool xex_only = (job.mount_mode == stranglehold::config::MountMode::kDiscImage);
    PostStatus(hwnd, xex_only ? "Preparing direct ISO mount folder..."
                              : "Extracting full game files (~6.7 GiB)...");
    auto opened = stranglehold::assets::OpenXdvdfsIso(report.resolved_source);
    std::string ext_err;
    if (!opened.ok ||
        !stranglehold::assets::ExtractXdvdfsIso(opened.image, runtime_data_dir, xex_only,
                                                ext_err)) {
      finish(false,
             "Failed to prepare runtime game files: " + (opened.ok ? ext_err : opened.error));
      return;
    }
  } else {
    runtime_data_dir = report.resolved_source;
  }

  // 8. Write config.toml into install_dir
  stranglehold::config::UserConfig ucfg;
  ucfg.source_path = report.resolved_source;
  ucfg.data_dir = runtime_data_dir;
  ucfg.mount_mode = (report.source_kind == stranglehold::assets::SourceKind::kIsoFile)
                        ? job.mount_mode
                        : stranglehold::config::MountMode::kExtract;
  ucfg.fps_mode = stranglehold::config::FpsMode::kOriginal30;
  ucfg.language = job.language;
  ucfg.resolution_scale = job.resolution_scale;

  std::string save_err;
  const fs::path cfg_out = job.install_dir / "config.toml";
  if (!stranglehold::config::SaveUserConfig(cfg_out, ucfg, &save_err)) {
    finish(false, "Failed to write config.toml: " + save_err);
    return;
  }
  PostLog(hwnd, "Configuration saved: " + cfg_out.string());

  const fs::path installed_exe = job.install_dir / "stranglehold.exe";
  g_app.built_exe_path = installed_exe;

  if (job.create_desktop_shortcut) {
    if (CreateDesktopShortcut(installed_exe, job.install_dir)) {
      PostLog(hwnd, "Created Desktop shortcut: StrangleholdRecomp.lnk");
    }
  }

  PostProgress(hwnd, 100);
  PostStatus(hwnd, "Done! StrangleholdRecomp has been built and installed.");
  finish(true,
         "Installation complete!\n\n"
         "Installed to: " +
             job.install_dir.string() +
             "\n\nTip: Press [F2] in-game at any time to open the Settings menu "
             "(60 FPS, 720p-5K resolution multiplier, and language).");
}

bool MatchWideFlagValue(const std::vector<std::wstring>& argv, int& idx, std::wstring_view flag,
                        std::wstring& out_value) {
  const std::wstring& arg = argv[static_cast<std::size_t>(idx)];
  if (arg == flag && idx + 1 < static_cast<int>(argv.size())) {
    out_value = argv[static_cast<std::size_t>(++idx)];
    return true;
  }
  if (arg.size() > flag.size() + 1 && arg.compare(0, flag.size(), flag) == 0 &&
      arg[flag.size()] == L'=') {
    out_value = arg.substr(flag.size() + 1);
    return true;
  }
  return false;
}

fs::path ResolveLauncherDataDir(const fs::path& cli_data_dir) {
  if (!cli_data_dir.empty()) return cli_data_dir;
  if (auto env_data = GetEnvVarW(L"RECOMPLAUNCHER_DATA"); env_data && !env_data->empty()) {
    return fs::path(*env_data);
  }
  return GetExecutableDir() / L"recompdata";
}

bool IsRunningUnderRecompLauncher() {
  if (auto v = GetEnvVarW(L"RECOMPLAUNCHER")) {
    return *v == L"1";
  }
  return false;
}

bool EnsureRuntimeGameDataAndConfig(const stranglehold::assets::ValidationReport& report,
                                    const fs::path& data_dir, std::string& error_out) {
  std::error_code ec;
  fs::path runtime_data_dir = data_dir / "game_data";
  if (report.source_kind == stranglehold::assets::SourceKind::kIsoFile) {
    if (!fs::is_regular_file(runtime_data_dir / "default.xex", ec)) {
      auto opened = stranglehold::assets::OpenXdvdfsIso(report.resolved_source);
      if (!opened.ok ||
          !stranglehold::assets::ExtractXdvdfsIso(opened.image, runtime_data_dir, true,
                                                  error_out)) {
        if (!opened.ok) error_out = opened.error;
        return false;
      }
    }
  } else {
    runtime_data_dir = report.resolved_source;
  }

  const fs::path cfg_path = data_dir / "config.toml";
  stranglehold::config::UserConfig ucfg;
  if (auto loaded = stranglehold::config::LoadUserConfig(cfg_path)) {
    ucfg = *loaded;
  } else {
    ucfg.mount_mode = stranglehold::config::MountMode::kDiscImage;
    ucfg.fps_mode = stranglehold::config::FpsMode::kOriginal30;
    ucfg.language = stranglehold::config::GameLanguage::kEnglish;
    ucfg.resolution_scale = 1;
  }
  ucfg.source_path = report.resolved_source;
  ucfg.data_dir = runtime_data_dir;
  if (report.source_kind != stranglehold::assets::SourceKind::kIsoFile) {
    ucfg.mount_mode = stranglehold::config::MountMode::kExtract;
  }
  return stranglehold::config::SaveUserConfig(cfg_path, ucfg, &error_out);
}

int RunPrepareMode(const fs::path& game_path, const fs::path& cli_data_dir,
                   const fs::path& cli_sdk_dir) {
  std::error_code ec;
  const fs::path data_dir = ResolveLauncherDataDir(cli_data_dir);
  fs::create_directories(data_dir, ec);

  EmitProgress(0.02, "Validating Stranglehold game files...");
  const auto report = stranglehold::assets::ValidateGameSource(game_path);
  if (!report.valid) {
    std::ostringstream reason;
    for (std::size_t i = 0; i < report.errors.size(); ++i) {
      if (i > 0) reason << " ";
      reason << report.errors[i];
    }
    WriteStdoutLine("wrong-input game " + reason.str());
    return 1;
  }

  const fs::path build_dir = data_dir / "build";
  const fs::path built_exe = build_dir / "stranglehold.exe";
  const fs::path version_file = build_dir / "build_version.txt";
  const std::string expected_stamp =
      std::string("sources=") + stranglehold::installer::kEmbeddedSourcesSha256 +
      "\nxex=" + report.xex_sha256 + "\n";

  if (fs::is_regular_file(built_exe, ec) && fs::is_regular_file(version_file, ec)) {
    std::ifstream vf(version_file, std::ios::binary);
    std::string current_stamp((std::istreambuf_iterator<char>(vf)),
                              std::istreambuf_iterator<char>());
    if (current_stamp == expected_stamp) {
      std::string prep_err;
      if (!EnsureRuntimeGameDataAndConfig(report, data_dir, prep_err)) {
        WriteStderrLine(prep_err);
        return 1;
      }
      EmitProgress(1.0, "Already built");
      return 0;
    }
  }

  // Invalidate any previous stamp before starting so an interrupted build never looks complete.
  fs::remove(version_file, ec);

  const fs::path temp_build_src = fs::temp_directory_path(ec) / L"stranglehold_build_src";
  fs::remove_all(temp_build_src, ec);

  const fs::path tools_cache_dir = data_dir / "cache" / "tools";
  ToolchainPaths tc;
  std::string tc_err;
  if (!EnsureToolchainInstalled(
          tools_cache_dir, tc, [](const std::string& line) { WriteStdoutLine(line); },
          [](const std::string&) {},
          [](double frac, const std::string& label) { EmitProgress(frac, label); }, tc_err)) {
    WriteStderrLine(tc_err);
    return 1;
  }

  // Resolve or download ReXGlue SDK inside {data}/cache/rexglue-sdk (never %LOCALAPPDATA%).
  fs::path sdk_root;
  if (!cli_sdk_dir.empty()) {
    if (auto found = FindExtractedSdkRoot(cli_sdk_dir)) sdk_root = *found;
  }
  if (sdk_root.empty()) {
    if (auto env_sdk = GetEnvVarW(L"REXGLUE_SDK")) {
      if (auto found = FindExtractedSdkRoot(fs::path(*env_sdk))) sdk_root = *found;
    }
  }
  const fs::path cache_sdk_dir = data_dir / "cache" / "rexglue-sdk";
  if (sdk_root.empty()) {
    if (auto cached = FindExtractedSdkRoot(cache_sdk_dir)) sdk_root = *cached;
  }
  if (sdk_root.empty()) {
    EmitProgress(0.10, "Downloading ReXGlue SDK v0.12.0...");
    std::string dl_err;
    auto downloaded = DownloadRexglueSdk(
        cache_sdk_dir, [](const std::string& line) { WriteStdoutLine(line); },
        [](const std::string&) {}, dl_err);
    if (!downloaded) {
      WriteStderrLine(dl_err);
      return 1;
    }
    sdk_root = *downloaded;
  }

  EmitProgress(0.16, "Unpacking Clean-Room build sources...");
  std::string unpack_err;
  if (!ExtractEmbeddedCleanRoomSources(
          temp_build_src, [](const std::string& line) { WriteStdoutLine(line); }, unpack_err)) {
    fs::remove_all(temp_build_src, ec);
    WriteStderrLine(unpack_err);
    return 1;
  }

  EmitProgress(0.20, "Extracting default.xex for ReXGlue codegen...");
  const fs::path codegen_data_dir = temp_build_src / "local_game_data";
  fs::create_directories(codegen_data_dir, ec);
  if (report.source_kind == stranglehold::assets::SourceKind::kIsoFile) {
    auto opened = stranglehold::assets::OpenXdvdfsIso(report.resolved_source);
    std::string ext_err;
    if (!opened.ok ||
        !stranglehold::assets::ExtractXdvdfsIso(opened.image, codegen_data_dir, true, ext_err)) {
      fs::remove_all(temp_build_src, ec);
      WriteStderrLine("Failed to extract default.xex: " + (opened.ok ? ext_err : opened.error));
      return 1;
    }
  } else {
    fs::copy_file(report.resolved_source / "default.xex", codegen_data_dir / "default.xex",
                  fs::copy_options::overwrite_existing, ec);
    if (ec) {
      fs::remove_all(temp_build_src, ec);
      WriteStderrLine("Failed to copy default.xex for codegen: " + ec.message());
      return 1;
    }
  }

  EmitProgress(0.24, "Configuring CMake & recompiling Stranglehold...");
  int last_pct = 24;
  int rc = RunCmakeBuild(
      tc, temp_build_src, sdk_root, [](const std::string& line) { WriteStdoutLine(line); },
      [&](int cur, int tot) {
        int pct = 24 + (cur * 66) / tot;
        if (pct > last_pct || cur == tot) {
          last_pct = pct;
          EmitProgress(static_cast<double>(pct) / 100.0,
                       "Compiling [" + std::to_string(cur) + "/" + std::to_string(tot) + "]...");
        }
      });

  if (rc != 0) {
    fs::remove_all(temp_build_src, ec);
    WriteStderrLine("Build failed with exit code " + std::to_string(rc) + ".");
    return 1;
  }

  EmitProgress(0.92, "Installing recompiled binary...");
  const fs::path release_dir = temp_build_src / "out" / "build" / "win-amd64" / "Release";
  std::string copy_err;
  if (!CopyReleaseOutputs(release_dir, build_dir, copy_err)) {
    fs::remove_all(temp_build_src, ec);
    WriteStderrLine(copy_err);
    return 1;
  }

  std::string prep_err;
  if (!EnsureRuntimeGameDataAndConfig(report, data_dir, prep_err)) {
    fs::remove_all(temp_build_src, ec);
    WriteStderrLine(prep_err);
    return 1;
  }

  {
    std::ofstream vf(version_file, std::ios::binary | std::ios::trunc);
    vf.write(expected_stamp.data(), static_cast<std::streamsize>(expected_stamp.size()));
    if (!vf) {
      fs::remove_all(temp_build_src, ec);
      WriteStderrLine("Failed to write build version stamp: " + version_file.string());
      return 1;
    }
  }

  fs::remove_all(temp_build_src, ec);
  EmitProgress(1.0, "Done");
  return 0;
}

int RunPlayMode(const fs::path& game_path, const fs::path& cli_data_dir,
                const std::vector<std::wstring>& forwarded_args) {
  std::error_code ec;
  const fs::path data_dir = ResolveLauncherDataDir(cli_data_dir);
  const fs::path build_dir = data_dir / "build";
  const fs::path exe = build_dir / "stranglehold.exe";
  if (!fs::is_regular_file(exe, ec)) {
    WriteStderrLine("stranglehold.exe has not been built yet: " + exe.string());
    return 3;
  }

  std::vector<std::wstring> args;
  args.push_back(exe.wstring());
  args.push_back(L"--data");
  args.push_back(data_dir.wstring());
  args.push_back(L"--config");
  args.push_back((data_dir / "config.toml").wstring());
  if (!game_path.empty()) {
    args.push_back(L"--game-path");
    args.push_back(game_path.wstring());
  }
  if (IsRunningUnderRecompLauncher() || !game_path.empty()) {
    args.push_back(L"--no-wizard");
  }
  for (const auto& extra : forwarded_args) {
    args.push_back(extra);
  }

  std::wstring cmdline;
  for (std::size_t i = 0; i < args.size(); ++i) {
    if (i > 0) cmdline.push_back(L' ');
    cmdline += QuoteWindowsArg(args[i]);
  }

  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  BOOL ok = CreateProcessW(exe.wstring().c_str(), cmdline.data(), nullptr, nullptr, TRUE, 0,
                           nullptr, build_dir.wstring().c_str(), &si, &pi);
  if (!ok) {
    WriteStderrLine("Failed to launch stranglehold.exe (Win32 error " +
                    std::to_string(GetLastError()) + ").");
    return 1;
  }

  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD exit_code = 1;
  GetExitCodeProcess(pi.hProcess, &exit_code);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  return static_cast<int>(exit_code);
}

std::optional<fs::path> BrowseIsoDialog(HWND owner) {
  wchar_t buf[4096]{};
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = owner;
  ofn.lpstrFilter = L"Xbox 360 ISO Image (*.iso)\0*.iso\0All Files (*.*)\0*.*\0";
  ofn.lpstrFile = buf;
  ofn.nMaxFile = static_cast<DWORD>(std::size(buf));
  ofn.lpstrTitle = L"Select your Xbox 360 Stranglehold ISO";
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  if (GetOpenFileNameW(&ofn)) return fs::path(buf);
  return std::nullopt;
}

std::optional<fs::path> BrowseFolderDialog(HWND owner, const wchar_t* title) {
  std::optional<fs::path> out;
  IFileOpenDialog* dlg = nullptr;
  if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_IFileOpenDialog,
                                 reinterpret_cast<void**>(&dlg)))) {
    DWORD opts = 0;
    if (SUCCEEDED(dlg->GetOptions(&opts))) {
      dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
    }
    dlg->SetTitle(title);
    if (SUCCEEDED(dlg->Show(owner))) {
      IShellItem* item = nullptr;
      if (SUCCEEDED(dlg->GetResult(&item))) {
        PWSTR p = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) {
          out = fs::path(p);
          CoTaskMemFree(p);
        }
        item->Release();
      }
    }
    dlg->Release();
  }
  return out;
}

void AppendLogText(HWND hwnd, const std::string& line) {
  HWND edit = GetDlgItem(hwnd, kIdEditLog);
  std::wstring w = Utf8ToWide(line + "\r\n");
  int len = GetWindowTextLengthW(edit);
  SendMessageW(edit, EM_SETSEL, len, len);
  SendMessageW(edit, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(w.c_str()));
}

void SetControlsEnabled(HWND hwnd, bool enabled) {
  for (int id : {kIdEditIso, kIdBtnBrowseIso, kIdBtnBrowseDir, kIdEditSdk, kIdBtnBrowseSdk,
                 kIdEditInstall, kIdBtnBrowseInstall, kIdComboMount, kIdComboLang, kIdComboRes,
                 kIdCheckDesktop, kIdBtnBuild}) {
    EnableWindow(GetDlgItem(hwnd, id), enabled ? TRUE : FALSE);
  }
}

void CreateUiControls(HWND hwnd) {
  g_app.font = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH, L"Segoe UI");
  g_app.font_bold = CreateFontW(-16, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                DEFAULT_PITCH, L"Segoe UI");
  g_app.font_mono = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                FIXED_PITCH, L"Consolas");

  auto add_ctrl = [&](const wchar_t* cls, const wchar_t* text, DWORD style, DWORD ex, int x, int y,
                      int w, int h, int id, HFONT f) -> HWND {
    HWND c = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, hwnd,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             GetModuleHandleW(nullptr), nullptr);
    SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
    return c;
  };

  int y = 14;
  add_ctrl(L"STATIC", L"StrangleholdRecomp — Clean-Room Windows Installer & Builder", 0, 0, 16, y,
           650, 24, 0, g_app.font_bold);
  y += 26;
  add_ctrl(L"STATIC",
           L"Select your own Xbox 360 Stranglehold ISO (or extracted folder). ReXGlue SDK will be "
           L"downloaded automatically if needed, and stranglehold.exe will be built locally.",
           0, 0, 16, y, 650, 34, 0, g_app.font);
  y += 42;

  // Row 1: ISO / Game Source
  add_ctrl(L"STATIC", L"1. Stranglehold ISO / Folder:", 0, 0, 16, y + 3, 180, 20, 0, g_app.font);
  add_ctrl(L"EDIT", L"", ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, 198, y, 310, 24, kIdEditIso, g_app.font);
  add_ctrl(L"BUTTON", L"ISO...", BS_PUSHBUTTON, 0, 514, y, 68, 24, kIdBtnBrowseIso, g_app.font);
  add_ctrl(L"BUTTON", L"Folder...", BS_PUSHBUTTON, 0, 588, y, 78, 24, kIdBtnBrowseDir, g_app.font);
  y += 34;

  // Row 2: ReXGlue SDK (optional — auto-downloads if empty)
  std::wstring default_sdk = GetEnvVarW(L"REXGLUE_SDK").value_or(L"");
  if (default_sdk.empty()) {
    if (auto cached = FindExtractedSdkRoot(DefaultCachedSdkDir())) {
      default_sdk = cached->wstring();
    }
  }
  add_ctrl(L"STATIC", L"2. ReXGlue SDK (auto if empty):", 0, 0, 16, y + 3, 180, 20, 0, g_app.font);
  add_ctrl(L"EDIT", default_sdk.c_str(), ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, 198, y, 384, 24,
           kIdEditSdk, g_app.font);
  add_ctrl(L"BUTTON", L"Browse...", BS_PUSHBUTTON, 0, 588, y, 78, 24, kIdBtnBrowseSdk, g_app.font);
  y += 34;

  // Row 3: Install Directory
  add_ctrl(L"STATIC", L"3. Install Directory:", 0, 0, 16, y + 3, 180, 20, 0, g_app.font);
  add_ctrl(L"EDIT", DefaultInstallDir().wstring().c_str(), ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, 198, y,
           384, 24, kIdEditInstall, g_app.font);
  add_ctrl(L"BUTTON", L"Browse...", BS_PUSHBUTTON, 0, 588, y, 78, 24, kIdBtnBrowseInstall,
           g_app.font);
  y += 38;

  // Row 4: Options
  add_ctrl(L"STATIC", L"ISO Mode:", 0, 0, 16, y + 3, 72, 20, 0, g_app.font);
  HWND cb_mount = add_ctrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 0, 90, y, 172, 100,
                           kIdComboMount, g_app.font);
  SendMessageW(cb_mount, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Direct ISO (recommended)"));
  SendMessageW(cb_mount, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Extract all files"));
  SendMessageW(cb_mount, CB_SETCURSEL, 0, 0);

  add_ctrl(L"STATIC", L"Language:", 0, 0, 272, y + 3, 66, 20, 0, g_app.font);
  HWND cb_lang = add_ctrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 0, 340, y, 114, 140,
                          kIdComboLang, g_app.font);
  for (const wchar_t* l :
       {L"English (En)", L"French (Fr)", L"German (De)", L"Spanish (Es)", L"Italian (It)"}) {
    SendMessageW(cb_lang, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(l));
  }
  SendMessageW(cb_lang, CB_SETCURSEL, 0, 0);  // Default: English (En)

  add_ctrl(L"STATIC", L"Resolution:", 0, 0, 464, y + 3, 70, 20, 0, g_app.font);
  HWND cb_res = add_ctrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 0, 538, y, 128, 120,
                         kIdComboRes, g_app.font);
  for (const wchar_t* r : {L"1x (720p)", L"2x (1440p)", L"3x (4K)", L"4x (5K)"}) {
    SendMessageW(cb_res, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(r));
  }
  SendMessageW(cb_res, CB_SETCURSEL, 0, 0);
  y += 34;

  // Row 5: Desktop shortcut + Action buttons
  HWND chk = add_ctrl(L"BUTTON", L"Create Desktop shortcut", BS_AUTOCHECKBOX, 0, 16, y + 4, 210, 22,
                      kIdCheckDesktop, g_app.font);
  SendMessageW(chk, BM_SETCHECK, BST_CHECKED, 0);

  add_ctrl(L"BUTTON", L"Install && Build", BS_DEFPUSHBUTTON, 0, 390, y, 150, 30, kIdBtnBuild,
           g_app.font);
  add_ctrl(L"BUTTON", L"Launch Game", BS_PUSHBUTTON | WS_DISABLED, 0, 548, y, 118, 30, kIdBtnLaunch,
           g_app.font);
  y += 40;

  // Status + Progress bar
  add_ctrl(L"STATIC", L"Ready. Select your Stranglehold ISO and click 'Install & Build'.", 0, 0, 16,
           y, 650, 20, kIdLabelStatus, g_app.font);
  y += 22;
  HWND prog = add_ctrl(PROGRESS_CLASSW, L"", PBS_SMOOTH, 0, 16, y, 650, 20, kIdProgress, g_app.font);
  SendMessageW(prog, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
  y += 28;

  // Log box
  add_ctrl(L"EDIT", L"", ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL, WS_EX_CLIENTEDGE,
           16, y, 650, 200, kIdEditLog, g_app.font_mono);

  ToolchainPaths tc = DetectToolchain(DefaultToolsCacheDir());
  if (g_app.project_root.empty()) {
    AppendLogText(hwnd, "Mode: Standalone installer (Clean-Room build sources embedded).");
  } else {
    AppendLogText(hwnd, "Project sources: " + g_app.project_root.string());
  }
  if (default_sdk.empty()) {
    AppendLogText(hwnd,
                  "ReXGlue SDK: will be downloaded automatically from GitHub Releases (v0.12.0).");
  }
  if (tc.IsComplete()) {
    AppendLogText(hwnd, "Build toolchain detected (VS Build Tools, Clang++, CMake, Ninja).");
  } else {
    AppendLogText(hwnd,
                  "Missing build tools will be installed automatically during setup:\r\n" +
                      tc.missing_report);
  }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_CREATE:
      CreateUiControls(hwnd);
      return 0;

    case WM_COMMAND: {
      const int id = LOWORD(wp);
      if (id == kIdBtnBrowseIso) {
        if (auto p = BrowseIsoDialog(hwnd)) {
          SetWindowTextW(GetDlgItem(hwnd, kIdEditIso), p->wstring().c_str());
        }
      } else if (id == kIdBtnBrowseDir) {
        if (auto p = BrowseFolderDialog(hwnd, L"Select extracted Stranglehold game folder")) {
          SetWindowTextW(GetDlgItem(hwnd, kIdEditIso), p->wstring().c_str());
        }
      } else if (id == kIdBtnBrowseSdk) {
        if (auto p = BrowseFolderDialog(hwnd, L"Select ReXGlue SDK folder")) {
          SetWindowTextW(GetDlgItem(hwnd, kIdEditSdk), p->wstring().c_str());
        }
      } else if (id == kIdBtnBrowseInstall) {
        if (auto p = BrowseFolderDialog(hwnd, L"Select install directory")) {
          SetWindowTextW(GetDlgItem(hwnd, kIdEditInstall), p->wstring().c_str());
        }
      } else if (id == kIdBtnBuild && !g_app.building.load()) {
        BuildJobConfig job;
        job.project_root = g_app.project_root;
        job.source_path = fs::path(GetControlText(hwnd, kIdEditIso));
        job.sdk_path = fs::path(GetControlText(hwnd, kIdEditSdk));
        job.install_dir = fs::path(GetControlText(hwnd, kIdEditInstall));
        job.mount_mode = (SendMessageW(GetDlgItem(hwnd, kIdComboMount), CB_GETCURSEL, 0, 0) == 1)
                             ? stranglehold::config::MountMode::kExtract
                             : stranglehold::config::MountMode::kDiscImage;
        constexpr stranglehold::config::GameLanguage kLangs[5] = {
            stranglehold::config::GameLanguage::kEnglish,
            stranglehold::config::GameLanguage::kFrench,
            stranglehold::config::GameLanguage::kGerman,
            stranglehold::config::GameLanguage::kSpanish,
            stranglehold::config::GameLanguage::kItalian,
        };
        LRESULT li = SendMessageW(GetDlgItem(hwnd, kIdComboLang), CB_GETCURSEL, 0, 0);
        job.language = kLangs[(li >= 0 && li < 5) ? li : 0];
        LRESULT ri = SendMessageW(GetDlgItem(hwnd, kIdComboRes), CB_GETCURSEL, 0, 0);
        job.resolution_scale = static_cast<int>((ri >= 0 && ri < 4) ? (ri + 1) : 1);
        job.create_desktop_shortcut =
            (SendMessageW(GetDlgItem(hwnd, kIdCheckDesktop), BM_GETCHECK, 0, 0) == BST_CHECKED);

        if (job.source_path.empty()) {
          MessageBoxW(hwnd, L"Please select your Stranglehold Xbox 360 ISO or game folder first.",
                      L"StrangleholdRecomp Setup", MB_OK | MB_ICONWARNING);
          return 0;
        }
        if (job.install_dir.empty()) {
          job.install_dir = DefaultInstallDir();
        }

        if (g_app.worker.joinable()) g_app.worker.join();
        g_app.building.store(true);
        SetControlsEnabled(hwnd, false);
        EnableWindow(GetDlgItem(hwnd, kIdBtnLaunch), FALSE);
        SetWindowTextW(GetDlgItem(hwnd, kIdEditLog), L"");
        g_app.worker = std::thread(RunInstallerWorker, hwnd, std::move(job));
      } else if (id == kIdBtnLaunch && !g_app.built_exe_path.empty()) {
        ShellExecuteW(hwnd, L"open", g_app.built_exe_path.wstring().c_str(), nullptr,
                      g_app.built_exe_path.parent_path().wstring().c_str(), SW_SHOWNORMAL);
      }
      return 0;
    }

    case kMsgAppendLog: {
      std::unique_ptr<std::string> line(reinterpret_cast<std::string*>(lp));
      AppendLogText(hwnd, *line);
      return 0;
    }
    case kMsgSetProgress:
      SendMessageW(GetDlgItem(hwnd, kIdProgress), PBM_SETPOS, wp, 0);
      return 0;
    case kMsgSetStatus: {
      std::unique_ptr<std::string> st(reinterpret_cast<std::string*>(lp));
      SetWindowTextW(GetDlgItem(hwnd, kIdLabelStatus), Utf8ToWide(*st).c_str());
      return 0;
    }
    case kMsgBuildFinished: {
      std::unique_ptr<std::string> summary(reinterpret_cast<std::string*>(lp));
      if (g_app.worker.joinable()) g_app.worker.join();
      g_app.building.store(false);
      SetControlsEnabled(hwnd, true);
      if (wp == 1) {
        EnableWindow(GetDlgItem(hwnd, kIdBtnLaunch), TRUE);
        MessageBoxW(hwnd, Utf8ToWide(*summary).c_str(), L"StrangleholdRecomp Setup — Complete",
                    MB_OK | MB_ICONINFORMATION);
      } else {
        SetWindowTextW(GetDlgItem(hwnd, kIdLabelStatus), L"Build failed (see log below).");
        MessageBoxW(hwnd, Utf8ToWide(*summary).c_str(), L"StrangleholdRecomp Setup — Error",
                    MB_OK | MB_ICONERROR);
      }
      return 0;
    }

    case WM_CLOSE:
      if (g_app.building.load()) {
        MessageBoxW(hwnd, L"Please wait until the current build finishes.",
                    L"StrangleholdRecomp Setup", MB_OK | MB_ICONINFORMATION);
        return 0;
      }
      DestroyWindow(hwnd);
      return 0;

    case WM_DESTROY:
      if (g_app.worker.joinable()) g_app.worker.join();
      if (g_app.font) DeleteObject(g_app.font);
      if (g_app.font_bold) DeleteObject(g_app.font_bold);
      if (g_app.font_mono) DeleteObject(g_app.font_mono);
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE, PWSTR, int show) {
  g_app.project_root = FindProjectRoot();

  int raw_argc = 0;
  std::vector<std::wstring> argv;
  if (LPWSTR* raw_argv = CommandLineToArgvW(GetCommandLineW(), &raw_argc)) {
    for (int i = 1; i < raw_argc; ++i) {
      argv.emplace_back(raw_argv[i]);
    }
    LocalFree(raw_argv);
  }

  bool check_env = false;
  bool prepare_mode = false;
  bool play_mode = false;
  fs::path game_path;
  fs::path data_dir;
  fs::path sdk_dir;
  std::vector<std::wstring> forwarded_args;

  for (int i = 0; i < static_cast<int>(argv.size()); ++i) {
    const std::wstring& arg = argv[static_cast<std::size_t>(i)];
    std::wstring val;
    if (arg == L"--check-env") {
      check_env = true;
    } else if (arg == L"--prepare") {
      prepare_mode = true;
    } else if (arg == L"--play") {
      play_mode = true;
    } else if (MatchWideFlagValue(argv, i, L"--game", val) ||
               MatchWideFlagValue(argv, i, L"--game-path", val)) {
      game_path = fs::path(val);
    } else if (MatchWideFlagValue(argv, i, L"--data", val)) {
      data_dir = fs::path(val);
    } else if (MatchWideFlagValue(argv, i, L"--sdk", val)) {
      sdk_dir = fs::path(val);
    } else {
      forwarded_args.push_back(arg);
    }
  }

  if (check_env) {
    ToolchainPaths tc = DetectToolchain(DefaultToolsCacheDir());
    return tc.IsComplete() ? 0 : 1;
  }
  if (prepare_mode) {
    return RunPrepareMode(game_path, data_dir, sdk_dir);
  }
  if (play_mode) {
    return RunPlayMode(game_path, data_dir, forwarded_args);
  }
  if (IsRunningUnderRecompLauncher()) {
    std::error_code ec;
    const fs::path resolved_data = ResolveLauncherDataDir(data_dir);
    if (fs::is_regular_file(resolved_data / "build" / "stranglehold.exe", ec)) {
      return RunPlayMode(game_path, data_dir, forwarded_args);
    }
  }

  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
  InitCommonControlsEx(&icc);

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = WndProc;
  wc.hInstance = hinst;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
  wc.lpszClassName = L"StrangleholdRecompSetupWnd";
  RegisterClassExW(&wc);

  const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
  RECT rc{0, 0, 684, 520};
  AdjustWindowRect(&rc, style, FALSE);

  HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"StrangleholdRecomp — Setup & Builder", style,
                              CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left, rc.bottom - rc.top,
                              nullptr, nullptr, hinst, nullptr);
  g_app.hwnd = hwnd;
  ShowWindow(hwnd, show);
  UpdateWindow(hwnd);

  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  CoUninitialize();
  return static_cast<int>(msg.wParam);
}
