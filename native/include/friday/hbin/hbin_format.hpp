#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include "friday/core/status.hpp"

namespace friday::hbin {

inline constexpr std::array<std::uint8_t, 4> kHbinMagic = {'H', 'B', 'I', 'N'};
inline constexpr std::array<std::uint8_t, 4> kHblkMagic = {'H', 'B', 'L', 'K'};
inline constexpr std::uint16_t kSchemaMajor = 1;
inline constexpr std::uint16_t kSchemaMinor = 0;
inline constexpr std::uint16_t kBlockVersionV1 = 1;
inline constexpr std::uint16_t kBlockVersionV2 = 2;
inline constexpr std::size_t kFileHeaderSize = 32;
inline constexpr std::size_t kBlockHeaderSize = 20;
inline constexpr std::uint32_t kMaxBlockPayloadBytes = 65536;

enum class FileType : std::uint16_t {
  RuleModule = 1,
  RegistryManifest = 2,
  RegistryIndex = 3,
  RegistryVersion = 4,
  RegistryIntegrity = 5,
  ConversationRecord = 6,
};

enum FileFlags : std::uint16_t {
  kFlagCriticalPreload = 1U << 0U,
  kFlagImmutableCore = 1U << 1U,
  kFlagReadOnly = 1U << 2U,
};

enum class BlockType : std::uint16_t {
  RuleRecord = 0x0101,
  ManifestEntry = 0x0201,
  IndexEntry = 0x0202,
  VersionEntry = 0x0203,
  IntegrityEntry = 0x0204,
};

struct FileHeader {
  std::array<std::uint8_t, 4> magic{};
  std::uint16_t schema_major{0};
  std::uint16_t schema_minor{0};
  std::uint16_t file_type{0};
  std::uint16_t flags{0};
  std::uint32_t record_count{0};
  std::uint64_t payload_length{0};
  std::uint32_t header_crc32{0};
  std::uint32_t payload_crc32{0};
};

struct BlockHeader {
  std::array<std::uint8_t, 4> magic{};
  std::uint16_t block_version{0};
  std::uint16_t block_type{0};
  std::uint32_t payload_length{0};
  std::uint32_t payload_crc32{0};
  std::uint32_t block_flags{0};
};

[[nodiscard]] std::uint32_t ComputeCrc32(std::span<const std::uint8_t> data) noexcept;

[[nodiscard]] std::array<std::uint8_t, 32> ComputeSha256(std::span<const std::uint8_t> data) noexcept;

[[nodiscard]] core::Result<FileHeader> ParseFileHeader(std::span<const std::uint8_t> bytes) noexcept;

[[nodiscard]] core::Result<BlockHeader> ParseBlockHeader(std::span<const std::uint8_t> bytes) noexcept;

// Bounds-checked little-endian binary cursor (never casts raw structs over disk buffers).
class ByteReader {
 public:
  explicit ByteReader(std::span<const std::uint8_t> data) noexcept : data_(data) {}

  [[nodiscard]] std::size_t remaining() const noexcept { return data_.size() - offset_; }
  [[nodiscard]] std::size_t offset() const noexcept { return offset_; }
  [[nodiscard]] bool eof() const noexcept { return offset_ == data_.size(); }

  [[nodiscard]] bool ReadU8(std::uint8_t& out) noexcept;
  [[nodiscard]] bool ReadU16(std::uint16_t& out) noexcept;
  [[nodiscard]] bool ReadU32(std::uint32_t& out) noexcept;
  [[nodiscard]] bool ReadU64(std::uint64_t& out) noexcept;
  [[nodiscard]] bool ReadStr16(std::string& out);
  [[nodiscard]] bool ReadBytes(std::span<std::uint8_t> out) noexcept;

 private:
  std::span<const std::uint8_t> data_;
  std::size_t offset_{0};
};

class ByteWriter {
 public:
  void WriteU8(std::uint8_t v);
  void WriteU16(std::uint16_t v);
  void WriteU32(std::uint32_t v);
  void WriteU64(std::uint64_t v);
  [[nodiscard]] bool WriteStr16(std::string_view s);
  void WriteBytes(std::span<const std::uint8_t> bytes);

  [[nodiscard]] const std::vector<std::uint8_t>& buffer() const noexcept { return buf_; }
  [[nodiscard]] std::vector<std::uint8_t> TakeBuffer() noexcept { return std::move(buf_); }

 private:
  std::vector<std::uint8_t> buf_{};
};

[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeBlock(
    BlockType type, std::span<const std::uint8_t> payload, std::uint32_t block_flags);

[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeBlockVersioned(
    BlockType type,
    std::uint16_t block_version,
    std::span<const std::uint8_t> payload,
    std::uint32_t block_flags);

[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeHbinFile(
    FileType file_type, std::uint16_t flags, const std::vector<std::vector<std::uint8_t>>& blocks);

}  // namespace friday::hbin
