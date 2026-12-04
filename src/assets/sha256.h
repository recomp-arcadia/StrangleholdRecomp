// Clean-Room SHA-256 implementation for StrangleholdRecomp asset validation.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>

namespace stranglehold::assets {

class Sha256 {
 public:
  Sha256();

  void Update(const std::uint8_t* data, std::size_t length);
  std::array<std::uint8_t, 32> Finalize();
  std::string FinalizeHex();

 private:
  void Transform(const std::uint8_t block[64]);

  std::uint32_t state_[8];
  std::uint64_t bit_count_ = 0;
  std::uint8_t buffer_[64]{};
  std::size_t buffer_len_ = 0;
};

/** Computes lowercase hex SHA-256 of an entire file on disk. */
std::optional<std::string> ComputeFileSha256(const std::filesystem::path& path);

/** Computes lowercase hex SHA-256 of `byte_count` bytes starting at `offset` in an open stream. */
std::optional<std::string> ComputeStreamRangeSha256(std::istream& stream, std::uint64_t offset,
                                                    std::uint64_t byte_count);

}  // namespace stranglehold::assets
