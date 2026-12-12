#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <shared_mutex>
#include <string>
#include <string_view>

#include "friday/core/status.hpp"
#include "friday/database/db_types.hpp"

namespace friday::config {

inline constexpr std::uint16_t kMinConfigSchemaVersion = 1;
inline constexpr std::uint16_t kCurrentConfigSchemaVersion = 1;

struct ConfigCompileReport {
  std::filesystem::path output_hbin_path;
  std::uint64_t file_size_bytes{0};
  std::uint32_t header_crc32{0};
  std::uint32_t payload_crc32{0};
  std::array<std::uint8_t, 32> sha256_digest{};
  database::RuntimeConfig config{};
};

struct ConfigRuntimeStatus {
  bool loaded_from_hbin{false};
  bool using_safe_defaults{true};
  bool migrated_from_v1{false};
  std::uint16_t schema_version{kCurrentConfigSchemaVersion};
  std::string version{"1.0.0"};
  std::string config_sha256_hex{};
  std::string last_error{};
};

// Offline C++23 Runtime Configuration Manager backed by FRIDAY's HBIN format (config/runtime/friday.hbin).
// Validates JSONL source configs against schema constraints, compiles atomic CRC32-verified .hbin
// binaries, supports backward-compatible V1->V2 migration, enforces safe defaults for omitted optional
// settings, and preserves previously valid runtime state whenever an update fails.
class ConfigManager {
 public:
  ConfigManager() = default;

  [[nodiscard]] static database::RuntimeConfig DefaultConfig();
  static void ApplySafeDefaults(database::RuntimeConfig& cfg);

  [[nodiscard]] static core::Result<database::RuntimeConfig> ParseConfigJsonl(
      std::string_view jsonl_content);

  [[nodiscard]] static core::Status ValidateConfig(const database::RuntimeConfig& cfg);

  [[nodiscard]] static core::Result<ConfigCompileReport> CompileJsonlToHbin(
      const std::filesystem::path& jsonl_path,
      const std::filesystem::path& output_hbin_path);

  [[nodiscard]] static core::Result<database::RuntimeConfig> ReadAndVerifyHbinFile(
      const std::filesystem::path& hbin_path,
      std::array<std::uint8_t, 32>* out_sha256 = nullptr,
      std::uint64_t* out_file_size = nullptr);

  // Loads and validates runtime configuration from `hbin_path`.
  // On any failure, preserves the previously active valid configuration untouched.
  [[nodiscard]] core::Status LoadFromHbin(const std::filesystem::path& hbin_path);

  // Safely compiles and applies a JSONL update to `target_hbin_path` via staging file +
  // full HBIN verification. If parsing, validation, or serialization fails, `target_hbin_path`
  // and the in-memory active config remain untouched at the previous valid version.
  [[nodiscard]] core::Status SafeUpdateFromJsonl(
      const std::filesystem::path& jsonl_path,
      const std::filesystem::path& target_hbin_path);

  // Loads from `hbin_path` when present and valid; otherwise falls back cleanly to safe defaults
  // while recording the fallback status so startup does not crash on missing/corrupt optional storage.
  void LoadWithSafeFallback(const std::filesystem::path& hbin_path);

  void ResetToDefaults();

  [[nodiscard]] database::RuntimeConfig GetConfig() const;
  [[nodiscard]] ConfigRuntimeStatus GetStatus() const;

 private:
  mutable std::shared_mutex mutex_;
  database::RuntimeConfig active_config_{DefaultConfig()};
  ConfigRuntimeStatus status_{};
};

}  // namespace friday::config
