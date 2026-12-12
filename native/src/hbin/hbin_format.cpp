#include "friday/hbin/hbin_format.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace friday::hbin {

namespace {

constexpr std::array<std::uint32_t, 64> kSha256K = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
    0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
    0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
    0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
    0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
    0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U,
};

[[nodiscard]] constexpr std::uint32_t Rotr(std::uint32_t x, std::uint32_t n) noexcept {
  return std::rotr(x, static_cast<int>(n));
}

[[nodiscard]] std::uint16_t ReadLe16(std::span<const std::uint8_t> s, std::size_t off) noexcept {
  return static_cast<std::uint16_t>(s[off]) | (static_cast<std::uint16_t>(s[off + 1]) << 8U);
}

[[nodiscard]] std::uint32_t ReadLe32(std::span<const std::uint8_t> s, std::size_t off) noexcept {
  return static_cast<std::uint32_t>(s[off]) | (static_cast<std::uint32_t>(s[off + 1]) << 8U) |
         (static_cast<std::uint32_t>(s[off + 2]) << 16U) |
         (static_cast<std::uint32_t>(s[off + 3]) << 24U);
}

[[nodiscard]] std::uint64_t ReadLe64(std::span<const std::uint8_t> s, std::size_t off) noexcept {
  std::uint64_t v = 0;
  for (std::size_t i = 0; i < 8; ++i) {
    v |= (static_cast<std::uint64_t>(s[off + i]) << (i * 8U));
  }
  return v;
}

}  // namespace

std::uint32_t ComputeCrc32(std::span<const std::uint8_t> data) noexcept {
  std::uint32_t crc = 0xFFFFFFFFU;
  for (std::uint8_t byte : data) {
    crc ^= byte;
    for (int bit = 0; bit < 8; ++bit) {
      const std::uint32_t mask = static_cast<std::uint32_t>(-static_cast<std::int32_t>(crc & 1U));
      crc = (crc >> 1U) ^ (0xEDB88320U & mask);
    }
  }
  return ~crc;
}

std::array<std::uint8_t, 32> ComputeSha256(std::span<const std::uint8_t> data) noexcept {
  std::array<std::uint32_t, 8> state = {
      0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
      0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U,
  };

  const std::uint64_t bit_len = static_cast<std::uint64_t>(data.size()) * 8ULL;
  const std::size_t rem = data.size() % 64U;
  const std::size_t pad_zeros = (rem < 56U) ? (55U - rem) : (119U - rem);
  const std::size_t total_len = data.size() + 1U + pad_zeros + 8U;

  auto get_padded_byte = [&](std::size_t idx) noexcept -> std::uint8_t {
    if (idx < data.size()) {
      return data[idx];
    }
    if (idx == data.size()) {
      return 0x80U;
    }
    if (idx >= total_len - 8U) {
      const std::size_t shift = (total_len - 1U - idx) * 8U;
      return static_cast<std::uint8_t>((bit_len >> shift) & 0xFFU);
    }
    return 0x00U;
  };

  std::array<std::uint32_t, 64> w{};
  for (std::size_t chunk = 0; chunk < total_len; chunk += 64U) {
    for (std::size_t i = 0; i < 16U; ++i) {
      const std::size_t b = chunk + i * 4U;
      w[i] = (static_cast<std::uint32_t>(get_padded_byte(b)) << 24U) |
             (static_cast<std::uint32_t>(get_padded_byte(b + 1U)) << 16U) |
             (static_cast<std::uint32_t>(get_padded_byte(b + 2U)) << 8U) |
             static_cast<std::uint32_t>(get_padded_byte(b + 3U));
    }
    for (std::size_t i = 16U; i < 64U; ++i) {
      const std::uint32_t s0 = Rotr(w[i - 15U], 7U) ^ Rotr(w[i - 15U], 18U) ^ (w[i - 15U] >> 3U);
      const std::uint32_t s1 = Rotr(w[i - 2U], 17U) ^ Rotr(w[i - 2U], 19U) ^ (w[i - 2U] >> 10U);
      w[i] = w[i - 16U] + s0 + w[i - 7U] + s1;
    }

    std::uint32_t a = state[0];
    std::uint32_t b = state[1];
    std::uint32_t c = state[2];
    std::uint32_t d = state[3];
    std::uint32_t e = state[4];
    std::uint32_t f = state[5];
    std::uint32_t g = state[6];
    std::uint32_t h = state[7];

    for (std::size_t i = 0; i < 64U; ++i) {
      const std::uint32_t S1 = Rotr(e, 6U) ^ Rotr(e, 11U) ^ Rotr(e, 25U);
      const std::uint32_t ch = (e & f) ^ ((~e) & g);
      const std::uint32_t temp1 = h + S1 + ch + kSha256K[i] + w[i];
      const std::uint32_t S0 = Rotr(a, 2U) ^ Rotr(a, 13U) ^ Rotr(a, 22U);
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

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
  }

  std::array<std::uint8_t, 32> digest{};
  for (std::size_t i = 0; i < 8U; ++i) {
    digest[i * 4U + 0U] = static_cast<std::uint8_t>((state[i] >> 24U) & 0xFFU);
    digest[i * 4U + 1U] = static_cast<std::uint8_t>((state[i] >> 16U) & 0xFFU);
    digest[i * 4U + 2U] = static_cast<std::uint8_t>((state[i] >> 8U) & 0xFFU);
    digest[i * 4U + 3U] = static_cast<std::uint8_t>(state[i] & 0xFFU);
  }
  return digest;
}

core::Result<FileHeader> ParseFileHeader(std::span<const std::uint8_t> bytes) noexcept {
  if (bytes.size() < kFileHeaderSize) {
    return core::Result<FileHeader>::Error(core::ErrorCode::DecodeFailure, "HBIN header truncated");
  }
  FileHeader h{};
  std::copy_n(bytes.begin(), 4, h.magic.begin());
  if (h.magic != kHbinMagic) {
    return core::Result<FileHeader>::Error(core::ErrorCode::DecodeFailure, "Invalid HBIN magic");
  }
  h.schema_major = ReadLe16(bytes, 4);
  h.schema_minor = ReadLe16(bytes, 6);
  if (h.schema_major != kSchemaMajor) {
    return core::Result<FileHeader>::Error(core::ErrorCode::SchemaIncompatible,
                                           "Unsupported HBIN schema major version");
  }
  h.file_type = ReadLe16(bytes, 8);
  h.flags = ReadLe16(bytes, 10);
  h.record_count = ReadLe32(bytes, 12);
  h.payload_length = ReadLe64(bytes, 16);
  h.header_crc32 = ReadLe32(bytes, 24);
  h.payload_crc32 = ReadLe32(bytes, 28);

  const std::uint32_t expected_hdr_crc = ComputeCrc32(bytes.subspan(0, 24));
  if (expected_hdr_crc != h.header_crc32) {
    return core::Result<FileHeader>::Error(core::ErrorCode::IntegrityFailed,
                                           "HBIN header CRC32 mismatch");
  }
  return core::Result<FileHeader>::Ok(h);
}

core::Result<BlockHeader> ParseBlockHeader(std::span<const std::uint8_t> bytes) noexcept {
  if (bytes.size() < kBlockHeaderSize) {
    return core::Result<BlockHeader>::Error(core::ErrorCode::DecodeFailure, "HBLK header truncated");
  }
  BlockHeader b{};
  std::copy_n(bytes.begin(), 4, b.magic.begin());
  if (b.magic != kHblkMagic) {
    return core::Result<BlockHeader>::Error(core::ErrorCode::DecodeFailure, "Invalid HBLK magic");
  }
  b.block_version = ReadLe16(bytes, 4);
  if (b.block_version != kBlockVersionV1 && b.block_version != kBlockVersionV2) {
    return core::Result<BlockHeader>::Error(core::ErrorCode::SchemaIncompatible,
                                           "Unsupported HBLK block version");
  }
  b.block_type = ReadLe16(bytes, 6);
  b.payload_length = ReadLe32(bytes, 8);
  b.payload_crc32 = ReadLe32(bytes, 12);
  b.block_flags = ReadLe32(bytes, 16);
  if (b.payload_length > kMaxBlockPayloadBytes) {
    return core::Result<BlockHeader>::Error(core::ErrorCode::StorageCorruption,
                                           "HBLK payload exceeds safety limit");
  }
  return core::Result<BlockHeader>::Ok(b);
}

bool ByteReader::ReadU8(std::uint8_t& out) noexcept {
  if (remaining() < 1U) {
    return false;
  }
  out = data_[offset_++];
  return true;
}

bool ByteReader::ReadU16(std::uint16_t& out) noexcept {
  if (remaining() < 2U) {
    return false;
  }
  out = ReadLe16(data_, offset_);
  offset_ += 2U;
  return true;
}

bool ByteReader::ReadU32(std::uint32_t& out) noexcept {
  if (remaining() < 4U) {
    return false;
  }
  out = ReadLe32(data_, offset_);
  offset_ += 4U;
  return true;
}

bool ByteReader::ReadU64(std::uint64_t& out) noexcept {
  if (remaining() < 8U) {
    return false;
  }
  out = ReadLe64(data_, offset_);
  offset_ += 8U;
  return true;
}

bool ByteReader::ReadStr16(std::string& out) {
  std::uint16_t len = 0;
  if (!ReadU16(len)) {
    return false;
  }
  if (remaining() < len) {
    return false;
  }
  out.assign(reinterpret_cast<const char*>(data_.data() + offset_), len);
  offset_ += len;
  return true;
}

bool ByteReader::ReadBytes(std::span<std::uint8_t> out) noexcept {
  if (remaining() < out.size()) {
    return false;
  }
  std::copy_n(data_.begin() + static_cast<std::ptrdiff_t>(offset_), out.size(), out.begin());
  offset_ += out.size();
  return true;
}

void ByteWriter::WriteU8(std::uint8_t v) { buf_.push_back(v); }

void ByteWriter::WriteU16(std::uint16_t v) {
  buf_.push_back(static_cast<std::uint8_t>(v & 0xFFU));
  buf_.push_back(static_cast<std::uint8_t>((v >> 8U) & 0xFFU));
}

void ByteWriter::WriteU32(std::uint32_t v) {
  for (std::size_t i = 0; i < 4; ++i) {
    buf_.push_back(static_cast<std::uint8_t>((v >> (i * 8U)) & 0xFFU));
  }
}

void ByteWriter::WriteU64(std::uint64_t v) {
  for (std::size_t i = 0; i < 8; ++i) {
    buf_.push_back(static_cast<std::uint8_t>((v >> (i * 8U)) & 0xFFU));
  }
}

bool ByteWriter::WriteStr16(std::string_view s) {
  if (s.size() > 65535U) {
    return false;
  }
  WriteU16(static_cast<std::uint16_t>(s.size()));
  buf_.insert(buf_.end(), reinterpret_cast<const std::uint8_t*>(s.data()),
              reinterpret_cast<const std::uint8_t*>(s.data() + s.size()));
  return true;
}

void ByteWriter::WriteBytes(std::span<const std::uint8_t> bytes) {
  buf_.insert(buf_.end(), bytes.begin(), bytes.end());
}

core::Result<std::vector<std::uint8_t>> EncodeBlock(
    BlockType type, std::span<const std::uint8_t> payload, std::uint32_t block_flags) {
  return EncodeBlockVersioned(type, kBlockVersionV1, payload, block_flags);
}

core::Result<std::vector<std::uint8_t>> EncodeBlockVersioned(
    BlockType type,
    std::uint16_t block_version,
    std::span<const std::uint8_t> payload,
    std::uint32_t block_flags) {
  if (block_version != kBlockVersionV1 && block_version != kBlockVersionV2) {
    return core::Result<std::vector<std::uint8_t>>::Error(
        core::ErrorCode::SchemaIncompatible, "Unsupported HBLK block version for encoding");
  }
  if (payload.size() > kMaxBlockPayloadBytes) {
    return core::Result<std::vector<std::uint8_t>>::Error(
        core::ErrorCode::InvalidArgument, "Block payload exceeds maximum allowed size");
  }
  ByteWriter w;
  w.WriteBytes(kHblkMagic);
  w.WriteU16(block_version);
  w.WriteU16(static_cast<std::uint16_t>(type));
  w.WriteU32(static_cast<std::uint32_t>(payload.size()));
  w.WriteU32(ComputeCrc32(payload));
  w.WriteU32(block_flags);
  w.WriteBytes(payload);
  return core::Result<std::vector<std::uint8_t>>::Ok(w.TakeBuffer());
}

core::Result<std::vector<std::uint8_t>> EncodeHbinFile(
    FileType file_type, std::uint16_t flags, const std::vector<std::vector<std::uint8_t>>& blocks) {
  std::uint64_t payload_len = 0;
  for (const auto& b : blocks) {
    payload_len += b.size();
  }
  std::vector<std::uint8_t> payload;
  payload.reserve(static_cast<std::size_t>(payload_len));
  for (const auto& b : blocks) {
    payload.insert(payload.end(), b.begin(), b.end());
  }

  ByteWriter prefix;
  prefix.WriteBytes(kHbinMagic);
  prefix.WriteU16(kSchemaMajor);
  prefix.WriteU16(kSchemaMinor);
  prefix.WriteU16(static_cast<std::uint16_t>(file_type));
  prefix.WriteU16(flags);
  prefix.WriteU32(static_cast<std::uint32_t>(blocks.size()));
  prefix.WriteU64(payload_len);

  const std::uint32_t header_crc = ComputeCrc32(prefix.buffer());
  const std::uint32_t payload_crc = ComputeCrc32(payload);

  prefix.WriteU32(header_crc);
  prefix.WriteU32(payload_crc);

  auto out = prefix.TakeBuffer();
  out.insert(out.end(), payload.begin(), payload.end());
  return core::Result<std::vector<std::uint8_t>>::Ok(std::move(out));
}

}  // namespace friday::hbin
