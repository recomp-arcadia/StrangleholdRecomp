// Clean-Room SHA-256 implementation (FIPS 180-4).
#include "assets/sha256.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <vector>

namespace stranglehold::assets {

namespace {

constexpr std::array<std::uint32_t, 64> kRoundConstants = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u,
    0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu,
    0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu,
    0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
    0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
    0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u,
    0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u,
    0xc67178f2u,
};

constexpr std::uint32_t RotR(std::uint32_t x, unsigned n) noexcept {
  return (x >> n) | (x << (32u - n));
}

}  // namespace

Sha256::Sha256() {
  state_[0] = 0x6a09e667u;
  state_[1] = 0xbb67ae85u;
  state_[2] = 0x3c6ef372u;
  state_[3] = 0xa54ff53au;
  state_[4] = 0x510e527fu;
  state_[5] = 0x9b05688cu;
  state_[6] = 0x1f83d9abu;
  state_[7] = 0x5be0cd19u;
}

void Sha256::Transform(const std::uint8_t block[64]) {
  std::uint32_t w[64];
  for (int i = 0; i < 16; ++i) {
    w[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24) |
           (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16) |
           (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8) |
           static_cast<std::uint32_t>(block[i * 4 + 3]);
  }
  for (int i = 16; i < 64; ++i) {
    const std::uint32_t s0 = RotR(w[i - 15], 7) ^ RotR(w[i - 15], 18) ^ (w[i - 15] >> 3);
    const std::uint32_t s1 = RotR(w[i - 2], 17) ^ RotR(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }

  std::uint32_t a = state_[0];
  std::uint32_t b = state_[1];
  std::uint32_t c = state_[2];
  std::uint32_t d = state_[3];
  std::uint32_t e = state_[4];
  std::uint32_t f = state_[5];
  std::uint32_t g = state_[6];
  std::uint32_t h = state_[7];

  for (int i = 0; i < 64; ++i) {
    const std::uint32_t S1 = RotR(e, 6) ^ RotR(e, 11) ^ RotR(e, 25);
    const std::uint32_t ch = (e & f) ^ ((~e) & g);
    const std::uint32_t temp1 = h + S1 + ch + kRoundConstants[i] + w[i];
    const std::uint32_t S0 = RotR(a, 2) ^ RotR(a, 13) ^ RotR(a, 22);
    const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
    const std::uint32_t temp2 = S0 + maj;

    h = g;
    g = f;
    f = e;
    e = d + temp1;
    d = c;
    c = b;
    b = a;
    a = temp1 + temp2;
  }

  state_[0] += a;
  state_[1] += b;
  state_[2] += c;
  state_[3] += d;
  state_[4] += e;
  state_[5] += f;
  state_[6] += g;
  state_[7] += h;
}

void Sha256::Update(const std::uint8_t* data, std::size_t length) {
  bit_count_ += static_cast<std::uint64_t>(length) * 8u;
  std::size_t offset = 0;
  if (buffer_len_ > 0) {
    const std::size_t take = std::min(length, 64u - buffer_len_);
    std::memcpy(buffer_ + buffer_len_, data, take);
    buffer_len_ += take;
    offset += take;
    if (buffer_len_ == 64) {
      Transform(buffer_);
      buffer_len_ = 0;
    }
  }
  while (offset + 64 <= length) {
    Transform(data + offset);
    offset += 64;
  }
  if (offset < length) {
    buffer_len_ = length - offset;
    std::memcpy(buffer_, data + offset, buffer_len_);
  }
}

std::array<std::uint8_t, 32> Sha256::Finalize() {
  const std::uint64_t total_bits = bit_count_;
  buffer_[buffer_len_++] = 0x80u;
  if (buffer_len_ > 56) {
    std::memset(buffer_ + buffer_len_, 0, 64 - buffer_len_);
    Transform(buffer_);
    buffer_len_ = 0;
  }
  std::memset(buffer_ + buffer_len_, 0, 56 - buffer_len_);
  for (int i = 0; i < 8; ++i) {
    buffer_[56 + i] = static_cast<std::uint8_t>((total_bits >> (56 - i * 8)) & 0xFFu);
  }
  Transform(buffer_);

  std::array<std::uint8_t, 32> digest{};
  for (int i = 0; i < 8; ++i) {
    digest[i * 4 + 0] = static_cast<std::uint8_t>((state_[i] >> 24) & 0xFFu);
    digest[i * 4 + 1] = static_cast<std::uint8_t>((state_[i] >> 16) & 0xFFu);
    digest[i * 4 + 2] = static_cast<std::uint8_t>((state_[i] >> 8) & 0xFFu);
    digest[i * 4 + 3] = static_cast<std::uint8_t>(state_[i] & 0xFFu);
  }
  return digest;
}

std::string Sha256::FinalizeHex() {
  static constexpr char kHex[] = "0123456789abcdef";
  const auto digest = Finalize();
  std::string out;
  out.reserve(64);
  for (std::uint8_t b : digest) {
    out.push_back(kHex[b >> 4]);
    out.push_back(kHex[b & 0x0Fu]);
  }
  return out;
}

std::optional<std::string> ComputeFileSha256(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    return std::nullopt;
  }
  Sha256 hasher;
  std::vector<std::uint8_t> buf(1024 * 1024);
  while (file) {
    file.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    const std::streamsize got = file.gcount();
    if (got > 0) {
      hasher.Update(buf.data(), static_cast<std::size_t>(got));
    }
  }
  if (file.bad()) {
    return std::nullopt;
  }
  return hasher.FinalizeHex();
}

std::optional<std::string> ComputeStreamRangeSha256(std::istream& stream, std::uint64_t offset,
                                                    std::uint64_t byte_count) {
  stream.clear();
  stream.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
  if (!stream) {
    return std::nullopt;
  }
  Sha256 hasher;
  std::vector<std::uint8_t> buf(1024 * 1024);
  std::uint64_t remaining = byte_count;
  while (remaining > 0) {
    const std::size_t to_read =
        static_cast<std::size_t>(std::min<std::uint64_t>(buf.size(), remaining));
    stream.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(to_read));
    const std::streamsize got = stream.gcount();
    if (got <= 0) {
      return std::nullopt;
    }
    hasher.Update(buf.data(), static_cast<std::size_t>(got));
    remaining -= static_cast<std::uint64_t>(got);
  }
  return hasher.FinalizeHex();
}

}  // namespace stranglehold::assets
