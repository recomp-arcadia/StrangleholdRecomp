// StrangleholdRecomp — Clean-Room Linux / Steam Deck (x86_64) Builder & RecompLauncher Wrapper.
//
// Contains ZERO copyrighted game assets, binaries, or recompiled code.
// Supports RecompLauncher (--prepare / --play), standalone CLI usage, and
// rootless portable toolchain caching under {data}/cache/ for SteamOS.

#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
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
#include "platform/platform_paths.h"

namespace fs = std::filesystem;

namespace {

void WriteStdoutLine(const std::string& line) {
  std::fprintf(stdout, "%s\n", line.c_str());
  std::fflush(stdout);
}

void WriteStderrLine(const std::string& line) {
  std::fprintf(stderr, "%s\n", line.c_str());
  std::fflush(stderr);
}

void EmitProgress(double fraction, const std::string& label) {
  std::ostringstream os;
  os << "progress " << std::fixed << std::setprecision(2) << std::clamp(fraction, 0.0, 1.0) << " "
     << label;
  WriteStdoutLine(os.str());
}

std::optional<std::string> GetEnvVar(const char* name) {
  if (const char* v = std::getenv(name); v != nullptr && *v != '\0') {
    return std::string(v);
  }
  return std::nullopt;
}

bool MatchFlagValue(const std::vector<std::string>& argv, std::size_t& idx, std::string_view flag,
                    std::string& out_value) {
  const std::string& arg = argv[idx];
  if (arg == flag && idx + 1 < argv.size()) {
    out_value = argv[++idx];
    return true;
  }
  if (arg.size() > flag.size() + 1 && arg.compare(0, flag.size(), flag) == 0 &&
      arg[flag.size()] == '=') {
    out_value = arg.substr(flag.size() + 1);
    return true;
  }
  return false;
}

std::string ShellQuote(std::string_view s) {
  std::string out = "'";
  for (char c : s) {
    if (c == '\'') {
      out += "'\"'\"'";
    } else {
      out.push_back(c);
    }
  }
  out.push_back('\'');
  return out;
}

std::optional<fs::path> SearchPathForExe(std::string_view exe_name) {
  auto path_env = GetEnvVar("PATH");
  if (!path_env) return std::nullopt;
  std::istringstream ss(*path_env);
  std::string dir;
  std::error_code ec;
  while (std::getline(ss, dir, ':')) {
    if (dir.empty()) continue;
    fs::path cand = fs::path(dir) / exe_name;
    if (fs::is_regular_file(cand, ec) && ::access(cand.c_str(), X_OK) == 0) {
      return cand;
    }
  }
  return std::nullopt;
}

struct ToolchainPaths {
  fs::path clang_c;
  fs::path clang_cxx;
  fs::path cmake_bin;
  fs::path ninja_bin;
  fs::path lld_bin;
  fs::path sysroot_dir;
  fs::path gcc_toolchain_dir;
  bool has_system_headers = false;
  std::string missing_report;

  bool IsComplete() const {
    return !clang_cxx.empty() && !cmake_bin.empty() && !ninja_bin.empty() &&
           (has_system_headers || !sysroot_dir.empty());
  }
};

bool FindCachedSysroot(const fs::path& tools_cache_dir, fs::path& out_sysroot,
                       fs::path& out_gcc_toolchain) {
  if (tools_cache_dir.empty()) return false;
  std::error_code ec;
  const fs::path base = tools_cache_dir / "sysroot";
  if (!fs::is_directory(base, ec)) return false;

  if (fs::is_regular_file(base / "usr" / "include" / "stdio.h", ec)) {
    out_sysroot = base;
    out_gcc_toolchain.clear();
    return true;
  }
  for (const auto& entry : fs::directory_iterator(base, ec)) {
    if (!entry.is_directory(ec)) continue;
    const fs::path buildroot_sysroot = entry.path() / "x86_64-buildroot-linux-gnu" / "sysroot";
    if (fs::is_regular_file(buildroot_sysroot / "usr" / "include" / "stdio.h", ec)) {
      const fs::path gcc_lib_dir = entry.path() / "lib" / "gcc" / "x86_64-buildroot-linux-gnu";
      bool has_gcc13 = false;
      for (const auto& ver : fs::directory_iterator(gcc_lib_dir, ec)) {
        if (ver.is_directory(ec) && ver.path().filename().string().rfind("13", 0) == 0) {
          has_gcc13 = true;
          break;
        }
      }
      if (!has_gcc13) continue;
      out_sysroot = buildroot_sysroot;
      out_gcc_toolchain = entry.path();
      return true;
    }
    if (fs::is_regular_file(entry.path() / "usr" / "include" / "stdio.h", ec)) {
      out_sysroot = entry.path();
      out_gcc_toolchain.clear();
      return true;
    }
  }
  return false;
}

std::optional<fs::path> FindInToolsCache(const fs::path& tools_cache_dir, const std::string& subdir,
                                         const std::string& rel_exe) {
  if (tools_cache_dir.empty()) return std::nullopt;
  std::error_code ec;
  const fs::path base = tools_cache_dir / subdir;
  if (!fs::is_directory(base, ec)) return std::nullopt;
  const fs::path direct = base / rel_exe;
  if (fs::is_regular_file(direct, ec) && ::access(direct.c_str(), X_OK) == 0) {
    return direct;
  }
  for (const auto& entry : fs::directory_iterator(base, ec)) {
    if (!entry.is_directory(ec)) continue;
    const fs::path nested = entry.path() / rel_exe;
    if (fs::is_regular_file(nested, ec) && ::access(nested.c_str(), X_OK) == 0) {
      return nested;
    }
  }
  return std::nullopt;
}

ToolchainPaths DetectToolchain(const fs::path& tools_cache_dir = {}) {
  ToolchainPaths tc;
  std::error_code ec;

  for (const char* cxx_name : {"clang++-23", "clang++-22", "clang++-21", "clang++-20", "clang++"}) {
    if (auto p = SearchPathForExe(cxx_name)) {
      tc.clang_cxx = *p;
      std::string c_name = cxx_name;
      c_name.replace(0, 7, "clang");
      if (auto cp = SearchPathForExe(c_name)) {
        tc.clang_c = *cp;
      } else {
        tc.clang_c = p->parent_path() / "clang";
      }
      break;
    }
  }
  if (tc.clang_cxx.empty()) {
    if (auto p = FindInToolsCache(tools_cache_dir, "llvm", "bin/clang++")) {
      tc.clang_cxx = *p;
      tc.clang_c = p->parent_path() / "clang";
    }
  }

  if (auto p = SearchPathForExe("cmake")) {
    tc.cmake_bin = *p;
  } else if (auto p = FindInToolsCache(tools_cache_dir, "cmake", "bin/cmake")) {
    tc.cmake_bin = *p;
  }

  if (auto p = SearchPathForExe("ninja")) {
    tc.ninja_bin = *p;
  } else if (auto p = FindInToolsCache(tools_cache_dir, "ninja", "ninja")) {
    tc.ninja_bin = *p;
  }

  if (auto p = SearchPathForExe("ld.lld")) {
    tc.lld_bin = *p;
  } else if (auto p = FindInToolsCache(tools_cache_dir, "llvm", "bin/ld.lld")) {
    tc.lld_bin = *p;
  }

  if (auto sr = GetEnvVar("STRANGLEHOLD_LINUX_SYSROOT"); sr && fs::is_directory(*sr, ec)) {
    tc.sysroot_dir = fs::path(*sr);
  }
  tc.has_system_headers = fs::is_regular_file("/usr/include/stdio.h", ec);
  if (!tc.has_system_headers && tc.sysroot_dir.empty()) {
    FindCachedSysroot(tools_cache_dir, tc.sysroot_dir, tc.gcc_toolchain_dir);
  }

  std::ostringstream missing;
  if (tc.clang_cxx.empty()) {
    missing << "  - LLVM / Clang++ (>= 20)\n";
  }
  if (tc.cmake_bin.empty()) {
    missing << "  - CMake (>= 3.25)\n";
  }
  if (tc.ninja_bin.empty()) {
    missing << "  - Ninja Build\n";
  }
  if (!tc.has_system_headers && tc.sysroot_dir.empty()) {
    missing << "  - C/C++ system headers (/usr/include/stdio.h or STRANGLEHOLD_LINUX_SYSROOT)\n"
            << "    On SteamOS (read-only root), set STRANGLEHOLD_LINUX_SYSROOT to a portable\n"
            << "    x86_64 glibc/libstdc++ sysroot.\n";
  }
  tc.missing_report = missing.str();
  return tc;
}

int RunShellCommandStreaming(const std::string& shell_cmd, const fs::path& cwd,
                             const std::function<void(const std::string&)>& on_line) {
  std::string body =
      cwd.empty() ? shell_cmd : ("cd " + ShellQuote(cwd.string()) + " && {\n" + shell_cmd + "\n}");
  std::string full_cmd = "{\n" + body + "\n} 2>&1";

  FILE* pipe = ::popen(full_cmd.c_str(), "r");
  if (!pipe) return -1;

  char buf[2048];
  std::string pending;
  while (std::fgets(buf, sizeof(buf), pipe) != nullptr) {
    pending += buf;
    std::size_t nl = 0;
    while ((nl = pending.find('\n')) != std::string::npos) {
      std::string line = pending.substr(0, nl);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (on_line) on_line(line);
      pending.erase(0, nl + 1);
    }
  }
  if (!pending.empty()) {
    if (pending.back() == '\r') pending.pop_back();
    if (on_line) on_line(pending);
  }

  int status = ::pclose(pipe);
  if (WIFEXITED(status)) return WEXITSTATUS(status);
  return 1;
}

bool ValidateRexglueSdk(const fs::path& sdk) {
  std::error_code ec;
  return !sdk.empty() && fs::is_regular_file(sdk / "bin" / "rexglue", ec) &&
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

using LogCallback = std::function<void(const std::string&)>;

bool DownloadPortableTool(const std::string& tool_name, const std::string& api_url,
                          const std::string& asset_regex, const fs::path& dest_dir,
                          const LogCallback& on_log, std::string& error_out) {
  std::error_code ec;
  fs::create_directories(dest_dir, ec);
  if (ec) {
    error_out = "Failed to create " + tool_name + " directory: " + ec.message();
    return false;
  }

  const std::string script =
      "set -e\n"
      "URL=$(curl -fsSL -H 'User-Agent: StrangleholdRecomp-Setup' " +
      ShellQuote(api_url) +
      " | grep -oE '\"browser_download_url\"[[:space:]]*:[[:space:]]*\"[^\"]+\"'"
      " | sed -E 's/.*\"([^\"]+)\"$/\\1/'"
      " | grep -E " +
      ShellQuote(asset_regex) +
      " | head -n 1)\n"
      "if [ -z \"$URL\" ]; then echo 'No matching Linux x86_64 archive found for " +
      tool_name +
      "' >&2; exit 1; fi\n"
      "echo \"[TOOLS] Downloading $URL\"\n"
      "TMP=$(mktemp /tmp/stranglehold_" +
      tool_name +
      "_XXXXXX)\n"
      "curl -fL --no-progress-meter --retry 3 -o \"$TMP\" \"$URL\"\n"
      "case \"$URL\" in\n"
      "  *.zip) unzip -o -q \"$TMP\" -d " +
      ShellQuote(dest_dir.string()) +
      " ;;\n"
      "  *) tar -xf \"$TMP\" -C " +
      ShellQuote(dest_dir.string()) +
      " ;;\n"
      "esac\n"
      "rm -f \"$TMP\"\n";

  int rc = RunShellCommandStreaming(script, dest_dir, [&](const std::string& line) {
    if (!line.empty() && on_log) on_log(line);
  });
  if (rc != 0) {
    error_out = "Automatic download of portable " + tool_name + " failed (exit code " +
                std::to_string(rc) + ").";
    return false;
  }
  return true;
}

std::optional<fs::path> DownloadRexglueSdk(const fs::path& dest_dir, const LogCallback& on_log,
                                           std::string& error_out) {
  std::error_code ec;
  fs::create_directories(dest_dir, ec);
  if (ec) {
    error_out = "Failed to create ReXGlue SDK directory: " + ec.message();
    return std::nullopt;
  }

  const std::string script =
      "set -e\n"
      "URL=''\n"
      "for API in "
      "'https://api.github.com/repos/rexglue/rexglue-sdk/releases/tags/v0.12.0' "
      "'https://api.github.com/repos/rexglue/rexglue-sdk/releases/latest'; do\n"
      "  URL=$(curl -fsSL -H 'User-Agent: StrangleholdRecomp-Setup' \"$API\" 2>/dev/null"
      " | grep -oE '\"browser_download_url\"[[:space:]]*:[[:space:]]*\"[^\"]+\"'"
      " | sed -E 's/.*\"([^\"]+)\"$/\\1/'"
      " | grep -E 'linux.*(amd64|x86_64)' | head -n 1 || true)\n"
      "  if [ -n \"$URL\" ]; then break; fi\n"
      "done\n"
      "if [ -z \"$URL\" ]; then echo 'No Linux x86_64 ReXGlue SDK asset found' >&2; exit 1; fi\n"
      "echo \"[SDK] Downloading $URL\"\n"
      "TMP=$(mktemp /tmp/stranglehold_rexglue_XXXXXX)\n"
      "curl -fL --no-progress-meter --retry 3 -o \"$TMP\" \"$URL\"\n"
      "case \"$URL\" in\n"
      "  *.zip) unzip -o -q \"$TMP\" -d " +
      ShellQuote(dest_dir.string()) +
      " ;;\n"
      "  *) tar -xf \"$TMP\" -C " +
      ShellQuote(dest_dir.string()) +
      " ;;\n"
      "esac\n"
      "rm -f \"$TMP\"\n";

  int rc = RunShellCommandStreaming(script, dest_dir, [&](const std::string& line) {
    if (!line.empty() && on_log) on_log(line);
  });
  if (rc != 0) {
    error_out = "Automatic ReXGlue SDK download failed (exit code " + std::to_string(rc) + ").";
    return std::nullopt;
  }

  auto found = FindExtractedSdkRoot(dest_dir);
  if (!found) {
    error_out = "ReXGlue SDK archive extracted, but bin/rexglue was not found in: " +
                dest_dir.string();
    return std::nullopt;
  }
  return found;
}

bool DownloadPortableSysroot(const fs::path& tools_cache_dir, const LogCallback& on_log,
                             std::string& error_out) {
  std::error_code ec;
  const fs::path dest_dir = tools_cache_dir / "sysroot";
  fs::create_directories(dest_dir, ec);
  if (ec) {
    error_out = "Failed to create sysroot cache directory: " + ec.message();
    return false;
  }

  static constexpr const char* kSysrootUrl =
      "https://toolchains.bootlin.com/downloads/releases/toolchains/x86-64/tarballs/"
      "x86-64--glibc--stable-2024.05-1.tar.xz";

  const std::string script =
      "set -e\n"
      "echo \"[TOOLS] Downloading " +
      std::string(kSysrootUrl) +
      "\"\n"
      "TMP=$(mktemp /tmp/stranglehold_sysroot_XXXXXX.tar.xz)\n"
      "curl -fL --no-progress-meter --retry 3 -o \"$TMP\" " +
      ShellQuote(kSysrootUrl) +
      "\n"
      "if ! tar -xf \"$TMP\" -C " +
      ShellQuote(dest_dir.string()) +
      " 2>/dev/null; then\n"
      "  python3 -c \"import tarfile, sys; tarfile.open(sys.argv[1], 'r:*').extractall(sys.argv[2])\" "
      "\"$TMP\" " +
      ShellQuote(dest_dir.string()) +
      "\n"
      "fi\n"
      "rm -f \"$TMP\"\n";

  int rc = RunShellCommandStreaming(script, dest_dir, [&](const std::string& line) {
    if (!line.empty() && on_log) on_log(line);
  });
  if (rc != 0) {
    error_out = "Automatic download of portable Linux sysroot failed (exit code " +
                std::to_string(rc) + ").";
    return false;
  }

  fs::path sr, gcc_tc;
  if (!FindCachedSysroot(tools_cache_dir, sr, gcc_tc)) {
    error_out = "Portable sysroot extracted, but usr/include/stdio.h was not found in: " +
                dest_dir.string();
    return false;
  }
  return true;
}

bool EnsureToolchainInstalled(const fs::path& tools_cache_dir, ToolchainPaths& tc,
                              const LogCallback& on_log,
                              const std::function<void(double, const std::string&)>& on_progress,
                              std::string& error_out) {
  tc = DetectToolchain(tools_cache_dir);
  if (tc.IsComplete()) return true;

  if (tc.cmake_bin.empty()) {
    if (on_progress) on_progress(0.05, "Downloading portable CMake...");
    if (!DownloadPortableTool("cmake", "https://api.github.com/repos/Kitware/CMake/releases/latest",
                              "cmake-.*-linux-x86_64\\.tar\\.gz$", tools_cache_dir / "cmake",
                              on_log, error_out)) {
      return false;
    }
    tc = DetectToolchain(tools_cache_dir);
  }
  if (tc.ninja_bin.empty()) {
    if (on_progress) on_progress(0.07, "Downloading portable Ninja...");
    if (!DownloadPortableTool("ninja",
                              "https://api.github.com/repos/ninja-build/ninja/releases/latest",
                              "ninja-linux\\.zip$", tools_cache_dir / "ninja", on_log, error_out)) {
      return false;
    }
    tc = DetectToolchain(tools_cache_dir);
  }
  if (tc.clang_cxx.empty()) {
    if (on_progress) on_progress(0.08, "Downloading portable LLVM / Clang++...");
    if (!DownloadPortableTool(
            "llvm", "https://api.github.com/repos/llvm/llvm-project/releases/latest",
            "(LLVM|clang\\+llvm)-.*-(x86_64-linux-gnu|Linux-X64).*\\.tar\\.(xz|gz)$",
            tools_cache_dir / "llvm", on_log, error_out)) {
      return false;
    }
    tc = DetectToolchain(tools_cache_dir);
  }
  if (!tc.has_system_headers && tc.sysroot_dir.empty()) {
    if (on_progress) {
      on_progress(0.09, "Downloading portable Linux x86_64 sysroot (glibc + libstdc++)...");
    }
    if (!DownloadPortableSysroot(tools_cache_dir, on_log, error_out)) {
      return false;
    }
    tc = DetectToolchain(tools_cache_dir);
  }

  if (!tc.IsComplete()) {
    error_out = "Required Linux build tools are missing:\n" + tc.missing_report;
    return false;
  }
  return true;
}

bool ExtractEmbeddedCleanRoomSources(const fs::path& dest_dir, const LogCallback& on_log,
                                     std::string& error_out) {
  std::error_code ec;
  fs::create_directories(dest_dir, ec);
  if (ec) {
    error_out = "Failed to create build workspace directory: " + ec.message();
    return false;
  }

  const fs::path temp_zip = fs::temp_directory_path(ec) / "stranglehold_cleanroom_src.zip";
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

  std::string cmd;
  if (SearchPathForExe("unzip")) {
    cmd = "unzip -o -q " + ShellQuote(temp_zip.string()) + " -d " + ShellQuote(dest_dir.string());
  } else if (SearchPathForExe("bsdtar")) {
    cmd = "bsdtar -xf " + ShellQuote(temp_zip.string()) + " -C " + ShellQuote(dest_dir.string());
  } else {
    cmd = "python3 -m zipfile -e " + ShellQuote(temp_zip.string()) + " " +
          ShellQuote(dest_dir.string());
  }

  int rc = RunShellCommandStreaming(cmd, dest_dir, [&](const std::string& line) {
    if (!line.empty() && on_log) on_log(line);
  });
  fs::remove(temp_zip, ec);

  if (rc != 0 || !fs::is_regular_file(dest_dir / "stranglehold_manifest.toml", ec)) {
    error_out = "Failed to extract embedded Clean-Room build sources (exit code " +
                std::to_string(rc) + ").";
    return false;
  }
  return true;
}

unsigned int ComputeSafeParallelJobs() {
  const unsigned int hw = std::max(1u, std::thread::hardware_concurrency());
  const unsigned int max_cap = stranglehold::platform::IsSteamDeckEnvironment() ? 4u : 6u;
  unsigned int mem_cap = max_cap;

  std::ifstream meminfo("/proc/meminfo");
  std::string line;
  while (std::getline(meminfo, line)) {
    if (line.rfind("MemAvailable:", 0) == 0) {
      unsigned long kb = 0;
      if (std::sscanf(line.c_str(), "MemAvailable: %lu kB", &kb) == 1 && kb > 0) {
        const unsigned int by_ram = static_cast<unsigned int>(kb / (2500UL * 1024UL));
        mem_cap = std::max(1u, by_ram);
      }
      break;
    }
  }
  return std::max(1u, std::min({hw, max_cap, mem_cap}));
}

int RunCmakeBuild(const ToolchainPaths& tc, const fs::path& project_root, const fs::path& sdk_root,
                  const LogCallback& on_log,
                  const std::function<void(int, int)>& on_compile_progress) {
  const unsigned int jobs = ComputeSafeParallelJobs();
  std::string path_prefix = tc.cmake_bin.parent_path().string() + ":" +
                            tc.ninja_bin.parent_path().string() + ":" +
                            tc.clang_cxx.parent_path().string();

  std::ostringstream cmd;
  cmd << "set -e\n"
      << "export PATH=" << ShellQuote(path_prefix) << ":\"$PATH\"\n"
      << "export REXGLUE_SDK=" << ShellQuote(sdk_root.string()) << "\n"
      << ShellQuote(tc.cmake_bin.string()) << " --preset linux-amd64"
      << " -DREXGLUE_SDK_DIR=" << ShellQuote(sdk_root.string())
      << " -DCMAKE_C_COMPILER=" << ShellQuote(tc.clang_c.string())
      << " -DCMAKE_CXX_COMPILER=" << ShellQuote(tc.clang_cxx.string());
  std::string c_flags;
  std::string link_flags;
  if (!tc.lld_bin.empty()) {
    link_flags = "-fuse-ld=lld";
  }
  if (!tc.sysroot_dir.empty()) {
    if (!tc.gcc_toolchain_dir.empty()) {
      c_flags = "--target=x86_64-buildroot-linux-gnu --gcc-toolchain=" +
                tc.gcc_toolchain_dir.string() + " --sysroot=" + tc.sysroot_dir.string();
      link_flags = c_flags + " -Wl,--dynamic-linker=/lib64/ld-linux-x86-64.so.2" +
                   (link_flags.empty() ? "" : (" " + link_flags));
    } else {
      c_flags = "--sysroot=" + tc.sysroot_dir.string();
      link_flags = c_flags + (link_flags.empty() ? "" : (" " + link_flags));
    }
  }
  if (!c_flags.empty()) {
    cmd << " -DCMAKE_C_FLAGS=" << ShellQuote(c_flags)
        << " -DCMAKE_CXX_FLAGS=" << ShellQuote(c_flags);
  }
  if (!link_flags.empty()) {
    cmd << " -DCMAKE_EXE_LINKER_FLAGS=" << ShellQuote(link_flags)
        << " -DCMAKE_SHARED_LINKER_FLAGS=" << ShellQuote(link_flags);
  }
  cmd << "\n"
      << ShellQuote(tc.cmake_bin.string())
      << " --build --preset linux-amd64-release --target stranglehold -j " << jobs << "\n";

  std::regex ninja_re(R"(^\[(\d+)/(\d+)\]\s+(.+)$)");
  return RunShellCommandStreaming(cmd.str(), project_root, [&](const std::string& line) {
    if (line.find("warning: loop not vectorized") != std::string::npos ||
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
}

bool CopyReleaseOutputs(const fs::path& release_dir, const fs::path& dest_dir,
                        std::string& error_out) {
  std::error_code ec;
  const fs::path built_bin = release_dir / "stranglehold";
  if (!fs::is_regular_file(built_bin, ec)) {
    error_out = "Build succeeded, but stranglehold binary was not found in: " +
                release_dir.string();
    return false;
  }
  const fs::path lib_dir = dest_dir / "lib";
  fs::create_directories(dest_dir, ec);
  if (!ec) fs::create_directories(lib_dir, ec);
  if (ec) {
    error_out = "Failed to create output directory: " + ec.message();
    return false;
  }
  for (const auto& entry : fs::directory_iterator(release_dir, ec)) {
    if (!entry.is_regular_file(ec) && !entry.is_symlink(ec)) continue;
    const auto name = entry.path().filename().string();
    if (name == "stranglehold") {
      const fs::path dst = dest_dir / name;
      fs::copy_file(entry.path(), dst, fs::copy_options::overwrite_existing, ec);
      if (ec) {
        error_out = "Failed to copy " + name + ": " + ec.message();
        return false;
      }
      ::chmod(dst.c_str(), 0755);
    } else if (name.find(".so") != std::string::npos) {
      const fs::path dst = lib_dir / name;
      fs::copy_file(entry.path(), dst, fs::copy_options::overwrite_existing, ec);
      if (ec) {
        error_out = "Failed to copy " + name + ": " + ec.message();
        return false;
      }
      ::chmod(dst.c_str(), 0755);
    }
  }
  return true;
}

fs::path ResolveLauncherDataDir(const fs::path& cli_data_dir) {
  if (!cli_data_dir.empty()) return cli_data_dir;
  if (auto env_data = GetEnvVar("RECOMPLAUNCHER_DATA")) {
    return fs::path(*env_data);
  }
  return stranglehold::platform::GetPortableOrXdgBaseDir() / "recompdata";
}

bool IsRunningUnderRecompLauncher() {
  if (auto v = GetEnvVar("RECOMPLAUNCHER")) {
    return *v == "1";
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
  const fs::path built_bin = build_dir / "stranglehold";
  const fs::path version_file = build_dir / "build_version.txt";
  const std::string expected_stamp =
      std::string("sources=") + stranglehold::installer::kEmbeddedSourcesSha256 +
      "\nxex=" + report.xex_sha256 + "\n";

  if (fs::is_regular_file(built_bin, ec) && fs::is_regular_file(version_file, ec)) {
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

  fs::remove(version_file, ec);

  const fs::path temp_build_src = fs::temp_directory_path(ec) / "stranglehold_build_src";
  fs::remove_all(temp_build_src, ec);

  const fs::path tools_cache_dir = data_dir / "cache" / "tools";
  ToolchainPaths tc;
  std::string tc_err;
  if (!EnsureToolchainInstalled(
          tools_cache_dir, tc, [](const std::string& line) { WriteStdoutLine(line); },
          [](double frac, const std::string& label) { EmitProgress(frac, label); }, tc_err)) {
    WriteStderrLine(tc_err);
    return 1;
  }

  fs::path sdk_root;
  if (!cli_sdk_dir.empty()) {
    if (auto found = FindExtractedSdkRoot(cli_sdk_dir)) sdk_root = *found;
  }
  if (sdk_root.empty()) {
    if (auto env_sdk = GetEnvVar("REXGLUE_SDK")) {
      if (auto found = FindExtractedSdkRoot(fs::path(*env_sdk))) sdk_root = *found;
    }
  }
  const fs::path cache_sdk_dir = data_dir / "cache" / "rexglue-sdk";
  if (sdk_root.empty()) {
    if (auto cached = FindExtractedSdkRoot(cache_sdk_dir)) sdk_root = *cached;
  }
  if (sdk_root.empty()) {
    EmitProgress(0.10, "Downloading ReXGlue SDK v0.12.0 (linux-amd64)...");
    std::string dl_err;
    auto downloaded = DownloadRexglueSdk(
        cache_sdk_dir, [](const std::string& line) { WriteStdoutLine(line); }, dl_err);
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
    const auto xex_src =
        stranglehold::platform::FindChildCaseInsensitive(report.resolved_source, "default.xex");
    if (!xex_src) {
      fs::remove_all(temp_build_src, ec);
      WriteStderrLine("Could not find default.xex in: " + report.resolved_source.string());
      return 1;
    }
    fs::copy_file(*xex_src, codegen_data_dir / "default.xex",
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
  const fs::path release_dir = temp_build_src / "out" / "build" / "linux-amd64" / "Release";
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
                const std::vector<std::string>& forwarded_args) {
  std::error_code ec;
  const fs::path data_dir = ResolveLauncherDataDir(cli_data_dir);
  const fs::path build_dir = data_dir / "build";
  const fs::path exe = build_dir / "stranglehold";
  if (!fs::is_regular_file(exe, ec)) {
    WriteStderrLine("stranglehold has not been built yet: " + exe.string());
    return 3;
  }

  std::vector<std::string> args;
  args.push_back(exe.string());
  args.push_back("--data");
  args.push_back(data_dir.string());
  args.push_back("--config");
  args.push_back((data_dir / "config.toml").string());
  if (!game_path.empty()) {
    args.push_back("--game-path");
    args.push_back(game_path.string());
  }
  if (IsRunningUnderRecompLauncher() || !game_path.empty()) {
    args.push_back("--no-wizard");
  }
  bool has_force_stereo = false;
  for (const auto& extra : forwarded_args) {
    if (extra.rfind("--apu.force_stereo", 0) == 0) has_force_stereo = true;
  }
  if (!has_force_stereo) {
    args.push_back("--apu.force_stereo=true");
  }
  for (const auto& extra : forwarded_args) {
    args.push_back(extra);
  }

  pid_t pid = ::fork();
  if (pid < 0) {
    WriteStderrLine("Failed to fork child process: " + std::string(std::strerror(errno)));
    return 1;
  }
  if (pid == 0) {
    std::string ld_val = (build_dir / "lib").string() + ":" + build_dir.string();
    if (auto existing_ld = GetEnvVar("LD_LIBRARY_PATH")) {
      ld_val += ":" + *existing_ld;
    }
    ::setenv("LD_LIBRARY_PATH", ld_val.c_str(), 1);
    // Match PipeWire/SDL3 callback size to one 256-sample (5.3 ms) Xbox 360 XAudio frame
    // (ReXGlue PR #636) so XMA decoding does not starve on 1024-sample PipeWire bursts.
    ::setenv("SDL_AUDIO_DEVICE_SAMPLE_FRAMES", "256", 0);
    if (::chdir(build_dir.c_str()) != 0) {
      std::fprintf(stderr, "Failed to chdir to %s: %s\n", build_dir.c_str(), std::strerror(errno));
      ::_exit(1);
    }
    std::vector<char*> c_args;
    c_args.reserve(args.size() + 1);
    for (auto& s : args) {
      c_args.push_back(s.data());
    }
    c_args.push_back(nullptr);
    ::execv(exe.c_str(), c_args.data());
    std::fprintf(stderr, "Failed to exec %s: %s\n", exe.c_str(), std::strerror(errno));
    ::_exit(1);
  }

  int status = 0;
  if (::waitpid(pid, &status, 0) < 0) {
    return 1;
  }
  if (WIFEXITED(status)) return WEXITSTATUS(status);
  return 1;
}

void PrintUsage() {
  WriteStdoutLine(
      "StrangleholdRecomp — Clean-Room Linux / Steam Deck Builder & Launcher\n"
      "Usage:\n"
      "  StrangleholdRecomp --prepare --game <iso-or-dir> --data <data-dir> [--sdk <sdk-dir>]\n"
      "  StrangleholdRecomp --play    --game <iso-or-dir> --data <data-dir> [extra-args...]\n"
      "  StrangleholdRecomp --check-env");
}

}  // namespace

int main(int argc, char** argv_raw) {
  std::vector<std::string> argv;
  argv.reserve(static_cast<std::size_t>(argc));
  for (int i = 1; i < argc; ++i) {
    argv.emplace_back(argv_raw[i]);
  }

  bool check_env = false;
  bool prepare_mode = false;
  bool play_mode = false;
  bool show_help = false;
  fs::path game_path;
  fs::path data_dir;
  fs::path sdk_dir;
  std::vector<std::string> forwarded_args;

  for (std::size_t i = 0; i < argv.size(); ++i) {
    const std::string& arg = argv[i];
    std::string val;
    if (arg == "--check-env") {
      check_env = true;
    } else if (arg == "--prepare") {
      prepare_mode = true;
    } else if (arg == "--play") {
      play_mode = true;
    } else if (arg == "--help" || arg == "-h") {
      show_help = true;
    } else if (MatchFlagValue(argv, i, "--game", val) ||
               MatchFlagValue(argv, i, "--game-path", val)) {
      game_path = fs::path(val);
    } else if (MatchFlagValue(argv, i, "--data", val)) {
      data_dir = fs::path(val);
    } else if (MatchFlagValue(argv, i, "--sdk", val)) {
      sdk_dir = fs::path(val);
    } else {
      forwarded_args.push_back(arg);
    }
  }

  if (show_help) {
    PrintUsage();
    return 0;
  }
  if (check_env) {
    const fs::path cache_dir = ResolveLauncherDataDir(data_dir) / "cache" / "tools";
    ToolchainPaths tc = DetectToolchain(cache_dir);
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
    if (fs::is_regular_file(resolved_data / "build" / "stranglehold", ec)) {
      return RunPlayMode(game_path, data_dir, forwarded_args);
    }
  }

  PrintUsage();
  return 0;
}
