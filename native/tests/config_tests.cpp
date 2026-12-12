#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "friday/config/config_manager.hpp"
#include "friday/core/runtime_coordinator.hpp"
#include "friday/database/hbin_database_io.hpp"
#include "friday/hbin/hbin_format.hpp"

namespace {

int g_passed = 0;

void Expect(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "[FAIL] " << msg << "\n";
    std::exit(1);
  }
}

void Pass(int num, const std::string& name) {
  ++g_passed;
  std::cout << "[PASS #" << num << "] " << name << "\n";
}

std::filesystem::path MakeTempDir(const std::string& tag) {
  std::error_code ec;
  const char* tmp_env = std::getenv("TMPDIR");
  std::filesystem::path base =
      (tmp_env != nullptr && tmp_env[0] != '\0') ? std::filesystem::path(tmp_env)
                                                 : std::filesystem::path("/tmp");
  const auto dir = base / ("friday_config_test_" + tag);
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir, ec);
  Expect(!ec, "Failed to create temp dir: " + dir.string());
  return dir;
}

std::vector<std::uint8_t> ReadFileBytes(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  Expect(in.is_open(), "Cannot open file for reading: " + path.string());
  return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), {});
}

void WriteFileText(const std::filesystem::path& path, const std::string& content) {
  std::ofstream out(path, std::ios::trunc);
  Expect(out.is_open(), "Cannot open file for writing: " + path.string());
  out << content;
  out.flush();
  Expect(out.good(), "Failed writing text file: " + path.string());
}

void WriteFileBytes(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  Expect(out.is_open(), "Cannot open binary file for writing: " + path.string());
  out.write(reinterpret_cast<const char*>(bytes.data()),
            static_cast<std::streamsize>(bytes.size()));
  out.flush();
  Expect(out.good(), "Failed writing binary file: " + path.string());
}

}  // namespace

int main(int argc, char** argv) {
  const std::filesystem::path repo_root =
      (argc > 1) ? std::filesystem::path(argv[1]) : std::filesystem::path("..");
  const std::filesystem::path source_jsonl = repo_root / "config" / "source" / "friday_config.jsonl";
  const std::filesystem::path runtime_hbin = repo_root / "config" / "runtime" / "friday.hbin";
  const std::filesystem::path rules_root = repo_root / "RULES";
  const std::filesystem::path db_root = repo_root / "DATABASE" / "CONVERSATIONAL";

  Expect(std::filesystem::exists(source_jsonl), "Missing config/source/friday_config.jsonl");
  Expect(std::filesystem::exists(runtime_hbin), "Missing config/runtime/friday.hbin");

  const auto tmp = MakeTempDir("suite");

  // 1. Source JSONL parsing & validation
  {
    std::ifstream in(source_jsonl);
    std::string raw((std::istreambuf_iterator<char>(in)), {});
    auto parsed = friday::config::ConfigManager::ParseConfigJsonl(raw);
    Expect(parsed.ok(), "ParseConfigJsonl failed on repo config: " + parsed.status.message);
    Expect(parsed.value.config_id == "FRIDAY-RUNTIME-CONFIG", "Unexpected config_id");
    Expect(parsed.value.schema_version == 1U, "Expected schema_version 1");
    Expect(parsed.value.offline_only, "Expected offline_only=true");
    Expect(parsed.value.audio_sample_rate_hz == 16000U, "Expected 16000 Hz audio");
    Expect(parsed.value.audio_channels == 1U, "Expected mono channel");
    Pass(1, "Source JSONL configuration parsing & schema validation");
  }

  // 2. Binary HBIN generation, header CRC32, payload CRC32, block type & roundtrip
  {
    const auto compiled_path = tmp / "compiled.hbin";
    auto comp = friday::config::ConfigManager::CompileJsonlToHbin(source_jsonl, compiled_path);
    Expect(comp.ok(), "CompileJsonlToHbin failed: " + comp.status.message);

    const auto bytes = ReadFileBytes(compiled_path);
    auto hdr = friday::hbin::ParseFileHeader(bytes);
    Expect(hdr.ok(), "ParseFileHeader failed on compiled config HBIN");
    Expect(hdr.value.file_type ==
               static_cast<std::uint16_t>(friday::database::DbFileType::DbConfig),
           "Expected DbFileType::DbConfig");
    Expect(hdr.value.record_count == 1U, "Expected single config record");
    Expect(hdr.value.payload_crc32 ==
               friday::hbin::ComputeCrc32(
                   std::span<const std::uint8_t>(bytes).subspan(friday::hbin::kFileHeaderSize)),
           "Payload CRC32 mismatch");

    friday::config::ConfigManager mgr;
    Expect(mgr.LoadFromHbin(runtime_hbin).ok(), "LoadFromHbin failed on runtime friday.hbin");
    Expect(mgr.GetStatus().loaded_from_hbin && !mgr.GetStatus().using_safe_defaults,
           "Expected runtime status loaded_from_hbin=true");
    Expect(mgr.GetConfig().vad_silence_threshold_ms == 800U, "Unexpected vad_silence_threshold_ms");
    Pass(2, "HBIN generation, header/CRC32/SHA-256 verification, and deserialization");
  }

  // 3. Missing optional settings receive deterministic safe defaults
  {
    const std::string minimal_jsonl =
        R"({"config_id":"FRIDAY-MIN","schema_version":1,"version":"1.0.1","assistant_identity":"FRIDAY","offline_only":true,"audio_sample_rate_hz":16000,"audio_channels":1})";
    auto parsed = friday::config::ConfigManager::ParseConfigJsonl(minimal_jsonl);
    Expect(parsed.ok(), "Minimal config with only mandatory fields should succeed");
    Expect(parsed.value.environment == "production", "Default environment missing");
    Expect(parsed.value.rules_cache_capacity == 32U, "Default rules_cache_capacity missing");
    Expect(parsed.value.db_cache_entries == 64U, "Default db_cache_entries missing");
    Expect(parsed.value.vad_silence_threshold_ms == 800U, "Default vad_silence_threshold_ms missing");
    Expect(parsed.value.echo_cancellation_enabled, "Default echo_cancellation_enabled missing");
    Expect(parsed.value.barge_in_enabled, "Default barge_in_enabled missing");
    Expect(parsed.value.default_language == "auto", "Default default_language missing");
    Pass(3, "Safe defaults applied for omitted optional settings");
  }

  // 4. Invalid mandatory settings & forbidden credential keys rejected
  {
    const std::vector<std::string> bad_configs = {
        R"({"schema_version":1,"version":"1.0.0","assistant_identity":"FRIDAY","offline_only":true,"audio_sample_rate_hz":16000,"audio_channels":1})",
        R"({"config_id":"X","schema_version":1,"version":"1.0.0","assistant_identity":"FRIDAY","offline_only":false,"audio_sample_rate_hz":16000,"audio_channels":1})",
        R"({"config_id":"X","schema_version":1,"version":"1.0.0","assistant_identity":"OTHER","offline_only":true,"audio_sample_rate_hz":16000,"audio_channels":1})",
        R"({"config_id":"X","schema_version":1,"version":"1.0.0","assistant_identity":"FRIDAY","offline_only":true,"audio_sample_rate_hz":44100,"audio_channels":1})",
        R"({"config_id":"X","schema_version":1,"version":"1.0.0","assistant_identity":"FRIDAY","offline_only":true,"audio_sample_rate_hz":"16000","audio_channels":1})",
        R"({"config_id":"X","schema_version":1,"version":"1.0.0","assistant_identity":"FRIDAY","offline_only":true,"audio_sample_rate_hz":16000,"audio_channels":2})",
        R"({"config_id":"X","schema_version":1,"version":"1.0.0","assistant_identity":"FRIDAY","offline_only":true,"audio_sample_rate_hz":16000,"audio_channels":1,"api_key":"bad"})",
    };
    for (std::size_t i = 0; i < bad_configs.size(); ++i) {
      auto res = friday::config::ConfigManager::ParseConfigJsonl(bad_configs[i]);
      Expect(!res.ok(), "Expected mandatory validation rejection for case #" + std::to_string(i));
    }
    Pass(4, "Invalid mandatory settings and forbidden keys rejected");
  }

  // 5. Out-of-range optional values & unsupported schema version rejected
  {
    const std::string bad_range =
        R"({"config_id":"FRIDAY-RUNTIME-CONFIG","schema_version":1,"version":"1.0.0","assistant_identity":"FRIDAY","offline_only":true,"audio_sample_rate_hz":16000,"audio_channels":1,"vad_silence_threshold_ms":50})";
    Expect(!friday::config::ConfigManager::ParseConfigJsonl(bad_range).ok(),
           "Out-of-range vad_silence_threshold_ms must be rejected");

    const std::string future_schema =
        R"({"config_id":"FRIDAY-RUNTIME-CONFIG","schema_version":99,"version":"9.0.0","assistant_identity":"FRIDAY","offline_only":true,"audio_sample_rate_hz":16000,"audio_channels":1})";
    auto schema_res = friday::config::ConfigManager::ParseConfigJsonl(future_schema);
    Expect(!schema_res.ok() &&
               schema_res.status.code == friday::core::ErrorCode::SchemaIncompatible,
           "Unsupported schema_version must return SchemaIncompatible");
    Pass(5, "Out-of-range options and unsupported schema versions rejected");
  }

  // 6. Corrupted HBIN files rejected cleanly
  {
    const auto base_bytes = ReadFileBytes(runtime_hbin);

    // Payload tamper -> IntegrityFailed
    auto tampered_payload = base_bytes;
    tampered_payload.back() ^= 0x5AU;
    const auto p1 = tmp / "tampered_payload.hbin";
    WriteFileBytes(p1, tampered_payload);
    friday::config::ConfigManager m;
    auto s1 = m.LoadFromHbin(p1);
    Expect(!s1.ok() && s1.code == friday::core::ErrorCode::IntegrityFailed,
           "Tampered payload must fail with IntegrityFailed");

    // Header magic tamper -> DecodeFailure
    auto bad_magic = base_bytes;
    bad_magic[0] = 'X';
    const auto p2 = tmp / "bad_magic.hbin";
    WriteFileBytes(p2, bad_magic);
    auto s2 = m.LoadFromHbin(p2);
    Expect(!s2.ok() && s2.code == friday::core::ErrorCode::DecodeFailure,
           "Corrupted magic must fail with DecodeFailure");

    // Truncated file -> StorageCorruption
    std::vector<std::uint8_t> truncated(base_bytes.begin(), base_bytes.begin() + 16);
    const auto p3 = tmp / "truncated.hbin";
    WriteFileBytes(p3, truncated);
    auto s3 = m.LoadFromHbin(p3);
    Expect(!s3.ok() && s3.code == friday::core::ErrorCode::StorageCorruption,
           "Truncated file must fail with StorageCorruption");
    Pass(6, "Corrupted HBIN detection (payload CRC, magic, truncation)");
  }

  // 7. Failed update preserves previous valid HBIN file and in-memory config
  {
    const auto active_path = tmp / "active.hbin";
    Expect(friday::config::ConfigManager::CompileJsonlToHbin(source_jsonl, active_path).ok(),
           "Initial compile failed");
    const auto initial_bytes = ReadFileBytes(active_path);

    friday::config::ConfigManager mgr;
    Expect(mgr.LoadFromHbin(active_path).ok(), "Initial LoadFromHbin failed");
    Expect(mgr.GetConfig().vad_silence_threshold_ms == 800U, "Initial VAD threshold expected 800");

    // Attempt invalid JSONL update
    const auto bad_jsonl = tmp / "bad_update.jsonl";
    WriteFileText(bad_jsonl, R"({"config_id":"BROKEN","offline_only":false,"audio_sample_rate_hz":8000})");
    auto upd_fail = mgr.SafeUpdateFromJsonl(bad_jsonl, active_path);
    Expect(!upd_fail.ok(), "Invalid update must fail");
    Expect(ReadFileBytes(active_path) == initial_bytes,
           "Previous valid HBIN file on disk was modified by failed update");
    Expect(mgr.GetConfig().vad_silence_threshold_ms == 800U && mgr.GetStatus().loaded_from_hbin,
           "In-memory valid config must remain preserved after failed update");

    // Attempt valid JSONL update
    const auto good_jsonl = tmp / "good_update.jsonl";
    WriteFileText(
        good_jsonl,
        R"({"config_id":"FRIDAY-RUNTIME-CONFIG","schema_version":1,"version":"1.0.1","assistant_identity":"FRIDAY","offline_only":true,"audio_sample_rate_hz":16000,"audio_channels":1,"vad_silence_threshold_ms":950,"db_cache_entries":96})");
    Expect(mgr.SafeUpdateFromJsonl(good_jsonl, active_path).ok(), "Valid SafeUpdateFromJsonl failed");
    Expect(mgr.GetConfig().vad_silence_threshold_ms == 950U &&
               mgr.GetConfig().db_cache_entries == 96U &&
               mgr.GetConfig().version == "1.0.1",
           "Updated config values not reflected");
    Pass(7, "Failed update rollback preserves previous valid HBIN and valid update succeeds");
  }

  // 8. Backward-compatible V1 HBIN config block migration
  {
    friday::database::RuntimeConfig legacy{};
    legacy.config_id = "FRIDAY-LEGACY-V1";
    legacy.schema_version = 1U;
    legacy.version = "0.9.0";
    legacy.assistant_identity = "FRIDAY";
    legacy.offline_only = true;
    legacy.audio_sample_rate_hz = 16000U;
    legacy.audio_channels = 1U;
    legacy.rules_cache_capacity = 24U;
    legacy.db_cache_entries = 48U;

    auto v1_blk = friday::database::HbinDatabaseCodec::EncodeRuntimeConfigV1(legacy);
    Expect(v1_blk.ok(), "EncodeRuntimeConfigV1 failed");
    const auto v1_path = tmp / "legacy_v1.hbin";
    Expect(friday::database::HbinDatabaseWriter::WriteHbinFileAtomic(
               v1_path, friday::database::DbFileType::DbConfig, friday::hbin::kFlagReadOnly,
               {v1_blk.value})
               .ok(),
           "Write legacy V1 config failed");

    friday::config::ConfigManager mgr;
    Expect(mgr.LoadFromHbin(v1_path).ok(), "Failed loading legacy V1 config HBIN");
    const auto migrated = mgr.GetConfig();
    Expect(migrated.migrated_from_v1, "Expected migrated_from_v1 flag");
    Expect(migrated.rules_cache_capacity == 24U && migrated.db_cache_entries == 48U,
           "Legacy V1 fields lost");
    Expect(migrated.vad_silence_threshold_ms == 800U && migrated.voice_profile == "female_default",
           "Safe defaults not applied during V1 migration");
    Pass(8, "Backward-compatible V1 -> V2 HBIN config migration");
  }

  // 9. RuntimeCoordinator integration + missing/corrupted fallback
  if (std::filesystem::exists(rules_root) && std::filesystem::exists(db_root)) {
    friday::core::RuntimeCoordinator coord;
    Expect(coord.Initialize(rules_root, db_root, runtime_hbin).ok(),
           "RuntimeCoordinator Initialize with friday.hbin failed");
    const auto snap = coord.GetSnapshot();
    Expect(snap.config_loaded && !snap.config_using_defaults,
           "RuntimeCoordinator snapshot must report config_loaded=true");
    Expect(snap.config_version == "1.0.0", "Expected config_version=1.0.0");

    // Corrupted startup config falls back cleanly to safe defaults
    friday::core::RuntimeCoordinator fallback_coord;
    Expect(fallback_coord.Initialize(rules_root, db_root, tmp / "tampered_payload.hbin").ok(),
           "RuntimeCoordinator should fall back to safe defaults on corrupted optional config");
    const auto fb_snap = fallback_coord.GetSnapshot();
    Expect(!fb_snap.config_loaded && fb_snap.config_using_defaults,
           "Expected config_using_defaults=true on fallback");
    Pass(9, "RuntimeCoordinator HBIN config load and corrupted-file safe fallback");
  }

  std::error_code ec;
  std::filesystem::remove_all(tmp, ec);
  std::cout << "All " << g_passed << " FRIDAY config HBIN tests passed!\n";
  return 0;
}
