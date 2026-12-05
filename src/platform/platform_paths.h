// Clean-Room cross-platform path, XDG, and Steam Deck environment helpers.
#pragma once

#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string_view>

namespace stranglehold::platform {

/** Returns the directory containing the running executable (or current_path on failure). */
std::filesystem::path GetExecutableDir();

/** Returns true if `dir` exists (or can be created) and allows creating a file. */
bool IsDirectoryWritable(const std::filesystem::path& dir);

/**
 * Returns the OS-appropriate user data directory:
 * - Windows: %LOCALAPPDATA%/StrangleholdRecomp (fallback: GetExecutableDir())
 * - Linux/POSIX: $XDG_DATA_HOME/StrangleholdRecomp or $HOME/.local/share/StrangleholdRecomp
 */
std::filesystem::path GetXdgDataDir();

/**
 * Returns GetExecutableDir() on Windows, or on Linux/POSIX:
 * GetExecutableDir() if writable (portable mode), otherwise GetXdgDataDir().
 */
std::filesystem::path GetPortableOrXdgBaseDir();

/** On non-Windows hosts, converts Windows-style '\\' separators to '/'. */
std::filesystem::path NormalizeSeparators(std::string_view raw_path);

/**
 * Looks up `child_name` inside `parent`. Checks exact match first, and on
 * non-Windows hosts falls back to an ASCII case-insensitive directory scan.
 */
std::optional<std::filesystem::path> FindChildCaseInsensitive(const std::filesystem::path& parent,
                                                            std::string_view child_name);

/**
 * Resolves `path` case-insensitively on case-sensitive POSIX filesystems.
 * On Windows, returns `path` unchanged.
 */
std::filesystem::path ResolvePathCaseInsensitive(const std::filesystem::path& path);

/** Resolves a multi-segment relative path case-insensitively under `base_dir`. */
std::filesystem::path ResolveRelativeCaseInsensitive(
    const std::filesystem::path& base_dir, std::initializer_list<std::string_view> segments);

/** Returns true when running inside Steam Deck / Gamescope on Linux. */
bool IsSteamDeckEnvironment();

}  // namespace stranglehold::platform
