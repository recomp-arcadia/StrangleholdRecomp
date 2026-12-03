// Clean-Room Xbox 360 XDVDFS (GDFX / ISO) reader & extractor.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace stranglehold::assets {

struct XdvdfsEntry {
  std::string path;  // POSIX-style relative path (e.g. "StrangleholdGame/CookedXenon/...")
  bool is_dir = false;
  std::uint32_t sector = 0;
  std::uint32_t size = 0;
};

struct XdvdfsImage {
  std::filesystem::path iso_path;
  std::string partition_kind;  // XGD2, XGD3, XGD1, RAW_XDVDFS
  std::uint64_t base_offset = 0;
  std::uint32_t root_sector = 0;
  std::uint32_t root_size = 0;
  std::vector<XdvdfsEntry> entries;

  const XdvdfsEntry* FindFile(std::string_view rel_path_ci) const;
  std::uint64_t FileOffset(const XdvdfsEntry& entry) const noexcept {
    return base_offset + static_cast<std::uint64_t>(entry.sector) * 2048u;
  }
};

struct XdvdfsResult {
  bool ok = false;
  std::string error;
  XdvdfsImage image;
};

/** Opens and indexes an Xbox 360 ISO's XDVDFS partition without extracting anything. */
XdvdfsResult OpenXdvdfsIso(const std::filesystem::path& iso_path);

/** Reads the first `max_bytes` of an entry directly from the ISO. */
std::optional<std::vector<std::uint8_t>> ReadXdvdfsEntryHead(const XdvdfsImage& image,
                                                             const XdvdfsEntry& entry,
                                                             std::size_t max_bytes);

/** Computes SHA-256 of an entry directly from the ISO without extracting to disk. */
std::optional<std::string> ComputeXdvdfsEntrySha256(const XdvdfsImage& image,
                                                    const XdvdfsEntry& entry);

using ExtractProgressCallback =
    std::function<void(std::size_t done_files, std::size_t total_files, std::string_view current)>;

/**
 * Extracts either only default.xex (`xex_only == true`) or the full XDVDFS tree
 * (excluding $SystemUpdate/) into `dest_dir`. Skips files already present with matching size.
 */
bool ExtractXdvdfsIso(const XdvdfsImage& image, const std::filesystem::path& dest_dir,
                      bool xex_only, std::string& error_out,
                      const ExtractProgressCallback& progress = {});

}  // namespace stranglehold::assets
