// Clean-Room Xbox 360 XDVDFS (GDFX / ISO) reader & extractor.
#include "assets/xdvdfs.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <fstream>
#include <unordered_set>

#include "assets/sha256.h"

namespace stranglehold::assets {

namespace {

constexpr std::uint32_t kSectorSize = 2048u;
constexpr char kXdvdfsMagic[20] = {'M', 'I', 'C', 'R', 'O', 'S', 'O', 'F', 'T', '*',
                                   'X', 'B', 'O', 'X', '*', 'M', 'E', 'D', 'I', 'A'};

struct PartitionCandidate {
  const char* label;
  std::uint64_t base_offset;
};

constexpr std::array<PartitionCandidate, 4> kPartitionCandidates = {{
    {"XGD2", 0x0FD90000ULL},
    {"XGD3", 0x02080000ULL},
    {"XGD1", 0x18300000ULL},
    {"RAW_XDVDFS", 0x00000000ULL},
}};

std::uint16_t ReadU16LE(const std::uint8_t* p) noexcept {
  return static_cast<std::uint16_t>(p[0]) | (static_cast<std::uint16_t>(p[1]) << 8);
}

std::uint32_t ReadU32LE(const std::uint8_t* p) noexcept {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

bool EqualsIgnoreCase(std::string_view a, std::string_view b) noexcept {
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

bool StartsWithIgnoreCase(std::string_view str, std::string_view prefix) noexcept {
  if (str.size() < prefix.size()) {
    return false;
  }
  return EqualsIgnoreCase(str.substr(0, prefix.size()), prefix);
}

bool WalkDirectory(std::ifstream& fp, std::uint64_t base_offset, std::uint64_t file_size,
                   std::uint32_t sector, std::uint32_t size, const std::string& prefix,
                   std::vector<XdvdfsEntry>& out, int depth = 0) {
  if (sector == 0 || size == 0 || depth > 32) {
    return true;
  }
  const std::uint64_t dir_off = base_offset + static_cast<std::uint64_t>(sector) * kSectorSize;
  if (dir_off + size > file_size || size > 64u * 1024u * 1024u) {
    return false;
  }
  std::vector<std::uint8_t> data(size);
  fp.seekg(static_cast<std::streamoff>(dir_off), std::ios::beg);
  fp.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
  if (!fp) {
    return false;
  }

  std::vector<std::uint32_t> stack;
  stack.push_back(0);
  std::unordered_set<std::uint32_t> visited;

  while (!stack.empty()) {
    const std::uint32_t off = stack.back();
    stack.pop_back();
    if (!visited.insert(off).second || off + 14u > data.size()) {
      continue;
    }
    const std::uint16_t left = ReadU16LE(data.data() + off);
    const std::uint16_t right = ReadU16LE(data.data() + off + 2);
    const std::uint32_t fsec = ReadU32LE(data.data() + off + 4);
    const std::uint32_t fsz = ReadU32LE(data.data() + off + 8);
    const std::uint8_t attr = data[off + 12];
    const std::uint8_t nlen = data[off + 13];

    if (left != 0 && left != 0xFFFFu) {
      stack.push_back(static_cast<std::uint32_t>(left) * 4u);
    }
    if (right != 0 && right != 0xFFFFu) {
      stack.push_back(static_cast<std::uint32_t>(right) * 4u);
    }
    if (nlen == 0 || off + 14u + nlen > data.size()) {
      continue;
    }
    std::string name(reinterpret_cast<const char*>(data.data() + off + 14u), nlen);
    if (name == "." || name == "..") {
      continue;
    }

    const std::string rel = prefix.empty() ? name : (prefix + "/" + name);
    const bool is_dir = (attr & 0x10u) != 0;
    out.push_back(XdvdfsEntry{rel, is_dir, fsec, fsz});
    if (is_dir) {
      if (!WalkDirectory(fp, base_offset, file_size, fsec, fsz, rel, out, depth + 1)) {
        return false;
      }
    }
  }
  return true;
}

}  // namespace

const XdvdfsEntry* XdvdfsImage::FindFile(std::string_view rel_path_ci) const {
  for (const auto& entry : entries) {
    if (!entry.is_dir && EqualsIgnoreCase(entry.path, rel_path_ci)) {
      return &entry;
    }
  }
  return nullptr;
}

XdvdfsResult OpenXdvdfsIso(const std::filesystem::path& iso_path) {
  XdvdfsResult res;
  std::error_code ec;
  if (!std::filesystem::is_regular_file(iso_path, ec)) {
    res.error = "ISO file does not exist or is not a regular file: " + iso_path.string();
    return res;
  }
  const std::uint64_t file_size = std::filesystem::file_size(iso_path, ec);
  if (ec || file_size < 33u * kSectorSize) {
    res.error = "ISO file is too small to contain an XDVDFS header: " + iso_path.string();
    return res;
  }

  std::ifstream fp(iso_path, std::ios::binary);
  if (!fp) {
    res.error = "Failed to open ISO file for reading: " + iso_path.string();
    return res;
  }

  bool found = false;
  for (const auto& cand : kPartitionCandidates) {
    const std::uint64_t hdr_off = cand.base_offset + 32ULL * kSectorSize;
    if (hdr_off + kSectorSize > file_size) {
      continue;
    }
    std::uint8_t hdr[64]{};
    fp.clear();
    fp.seekg(static_cast<std::streamoff>(hdr_off), std::ios::beg);
    fp.read(reinterpret_cast<char*>(hdr), sizeof(hdr));
    if (!fp) {
      continue;
    }
    if (std::memcmp(hdr, kXdvdfsMagic, sizeof(kXdvdfsMagic)) == 0) {
      res.image.iso_path = iso_path;
      res.image.partition_kind = cand.label;
      res.image.base_offset = cand.base_offset;
      res.image.root_sector = ReadU32LE(hdr + 20);
      res.image.root_size = ReadU32LE(hdr + 24);
      found = true;
      break;
    }
  }

  if (!found) {
    res.error =
        "No valid Xbox 360 XDVDFS (MICROSOFT*XBOX*MEDIA) partition found in: " + iso_path.string();
    return res;
  }

  if (!WalkDirectory(fp, res.image.base_offset, file_size, res.image.root_sector,
                     res.image.root_size, "", res.image.entries)) {
    res.error = "Failed to traverse XDVDFS directory table in: " + iso_path.string();
    return res;
  }

  res.ok = true;
  return res;
}

std::optional<std::vector<std::uint8_t>> ReadXdvdfsEntryHead(const XdvdfsImage& image,
                                                             const XdvdfsEntry& entry,
                                                             std::size_t max_bytes) {
  std::ifstream fp(image.iso_path, std::ios::binary);
  if (!fp) {
    return std::nullopt;
  }
  const std::size_t to_read =
      static_cast<std::size_t>(std::min<std::uint64_t>(max_bytes, entry.size));
  std::vector<std::uint8_t> buf(to_read);
  fp.seekg(static_cast<std::streamoff>(image.FileOffset(entry)), std::ios::beg);
  fp.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(to_read));
  if (!fp) {
    return std::nullopt;
  }
  return buf;
}

std::optional<std::string> ComputeXdvdfsEntrySha256(const XdvdfsImage& image,
                                                    const XdvdfsEntry& entry) {
  std::ifstream fp(image.iso_path, std::ios::binary);
  if (!fp) {
    return std::nullopt;
  }
  return ComputeStreamRangeSha256(fp, image.FileOffset(entry), entry.size);
}

bool ExtractXdvdfsIso(const XdvdfsImage& image, const std::filesystem::path& dest_dir,
                      bool xex_only, std::string& error_out,
                      const ExtractProgressCallback& progress) {
  std::ifstream fp(image.iso_path, std::ios::binary);
  if (!fp) {
    error_out = "Failed to open ISO for extraction: " + image.iso_path.string();
    return false;
  }

  std::vector<const XdvdfsEntry*> targets;
  for (const auto& entry : image.entries) {
    if (entry.is_dir) {
      continue;
    }
    if (StartsWithIgnoreCase(entry.path, "$SystemUpdate/")) {
      continue;
    }
    if (xex_only && !EqualsIgnoreCase(entry.path, "default.xex")) {
      continue;
    }
    targets.push_back(&entry);
  }

  std::error_code ec;
  std::filesystem::create_directories(dest_dir, ec);
  if (ec) {
    error_out = "Failed to create extraction directory " + dest_dir.string() + ": " + ec.message();
    return false;
  }

  std::vector<char> chunk_buf(4 * 1024 * 1024);
  for (std::size_t i = 0; i < targets.size(); ++i) {
    const XdvdfsEntry& entry = *targets[i];
    if (progress) {
      progress(i, targets.size(), entry.path);
    }

    std::filesystem::path out_path = dest_dir;
    std::size_t start = 0;
    while (start < entry.path.size()) {
      const std::size_t slash = entry.path.find('/', start);
      const std::string part = (slash == std::string::npos) ? entry.path.substr(start)
                                                            : entry.path.substr(start, slash - start);
      if (!part.empty()) {
        out_path /= part;
      }
      if (slash == std::string::npos) {
        break;
      }
      start = slash + 1;
    }

    if (std::filesystem::is_regular_file(out_path, ec) &&
        std::filesystem::file_size(out_path, ec) == entry.size && !ec) {
      continue;
    }

    std::filesystem::create_directories(out_path.parent_path(), ec);
    if (ec) {
      error_out = "Failed to create directory for " + out_path.string() + ": " + ec.message();
      return false;
    }

    std::ofstream out(out_path, std::ios::binary | std::ios::trunc);
    if (!out) {
      error_out = "Failed to open output file for writing: " + out_path.string();
      return false;
    }

    fp.clear();
    fp.seekg(static_cast<std::streamoff>(image.FileOffset(entry)), std::ios::beg);
    std::uint64_t remaining = entry.size;
    while (remaining > 0) {
      const std::size_t to_read =
          static_cast<std::size_t>(std::min<std::uint64_t>(chunk_buf.size(), remaining));
      fp.read(chunk_buf.data(), static_cast<std::streamsize>(to_read));
      const std::streamsize got = fp.gcount();
      if (got <= 0) {
        error_out = "Unexpected EOF while extracting " + entry.path;
        return false;
      }
      out.write(chunk_buf.data(), got);
      if (!out) {
        error_out = "Write failed while extracting " + out_path.string();
        return false;
      }
      remaining -= static_cast<std::uint64_t>(got);
    }
  }

  if (progress) {
    progress(targets.size(), targets.size(), "done");
  }
  return true;
}

}  // namespace stranglehold::assets
