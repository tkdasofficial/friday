#include "friday/config/config_manager.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <mutex>
#include <sstream>
#include <unordered_map>

#include "friday/database/hbin_database_io.hpp"
#include "friday/hbin/hbin_format.hpp"

namespace friday::config {

namespace {

constexpr std::size_t kMaxConfigFileBytes = 1024U * 1024U;  // 1 MiB safety limit

struct JsonVal {
  enum class Type { Null, Bool, Int, Double, String, Array, Object };
  Type type{Type::Null};
  bool bool_val{false};
  std::int64_t int_val{0};
  std::string str_val{};
  std::vector<JsonVal> arr_val{};
  std::unordered_map<std::string, JsonVal> obj_val{};
};

class StrictJsonParser {
 public:
  explicit StrictJsonParser(std::string_view src) : src_(src) {}

  bool Parse(JsonVal& out) {
    SkipWs();
    if (!ParseValue(out)) return false;
    SkipWs();
    return pos_ == src_.size();
  }

 private:
  void SkipWs() {
    while (pos_ < src_.size() &&
           std::isspace(static_cast<unsigned char>(src_[pos_]))) {
      ++pos_;
    }
  }

  bool ParseValue(JsonVal& out) {
    SkipWs();
    if (pos_ >= src_.size()) return false;
    const char c = src_[pos_];
    if (c == '{') return ParseObject(out);
    if (c == '[') return ParseArray(out);
    if (c == '"') {
      out.type = JsonVal::Type::String;
      return ParseString(out.str_val);
    }
    if (src_.substr(pos_, 4) == "true") {
      pos_ += 4;
      out.type = JsonVal::Type::Bool;
      out.bool_val = true;
      return true;
    }
    if (src_.substr(pos_, 5) == "false") {
      pos_ += 5;
      out.type = JsonVal::Type::Bool;
      out.bool_val = false;
      return true;
    }
    if (src_.substr(pos_, 4) == "null") {
      pos_ += 4;
      out.type = JsonVal::Type::Null;
      return true;
    }
    if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
      return ParseNumber(out);
    }
    return false;
  }

  bool ParseString(std::string& out) {
    if (pos_ >= src_.size() || src_[pos_] != '"') return false;
    ++pos_;
    out.clear();
    while (pos_ < src_.size()) {
      const char ch = src_[pos_++];
      if (ch == '"') return true;
      if (ch == '\\') {
        if (pos_ >= src_.size()) return false;
        const char esc = src_[pos_++];
        switch (esc) {
          case '"': out.push_back('"'); break;
          case '\\': out.push_back('\\'); break;
          case '/': out.push_back('/'); break;
          case 'b': out.push_back('\b'); break;
          case 'f': out.push_back('\f'); break;
          case 'n': out.push_back('\n'); break;
          case 'r': out.push_back('\r'); break;
          case 't': out.push_back('\t'); break;
          default: return false;
        }
      } else {
        if (static_cast<unsigned char>(ch) < 0x20U) return false;
        out.push_back(ch);
      }
    }
    return false;
  }

  bool ParseNumber(JsonVal& out) {
    const std::size_t start = pos_;
    if (src_[pos_] == '-') ++pos_;
    if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
      return false;
    }
    while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
      ++pos_;
    }
    bool is_float = false;
    if (pos_ < src_.size() && (src_[pos_] == '.' || src_[pos_] == 'e' || src_[pos_] == 'E')) {
      is_float = true;
      if (src_[pos_] == '.') {
        ++pos_;
        if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
          return false;
        }
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
          ++pos_;
        }
      }
      if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
        ++pos_;
        if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
        if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
          return false;
        }
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
          ++pos_;
        }
      }
    }
    const std::string token(src_.substr(start, pos_ - start));
    if (is_float) {
      out.type = JsonVal::Type::Double;
      return true;
    }
    try {
      std::size_t idx = 0;
      const long long parsed = std::stoll(token, &idx, 10);
      if (idx != token.size()) return false;
      out.type = JsonVal::Type::Int;
      out.int_val = static_cast<std::int64_t>(parsed);
      return true;
    } catch (...) {
      return false;
    }
  }

  bool ParseArray(JsonVal& out) {
    if (pos_ >= src_.size() || src_[pos_] != '[') return false;
    ++pos_;
    out.type = JsonVal::Type::Array;
    out.arr_val.clear();
    SkipWs();
    if (pos_ < src_.size() && src_[pos_] == ']') {
      ++pos_;
      return true;
    }
    while (true) {
      JsonVal elem;
      if (!ParseValue(elem)) return false;
      out.arr_val.push_back(std::move(elem));
      SkipWs();
      if (pos_ >= src_.size()) return false;
      if (src_[pos_] == ']') {
        ++pos_;
        return true;
      }
      if (src_[pos_] != ',') return false;
      ++pos_;
    }
  }

  bool ParseObject(JsonVal& out) {
    if (pos_ >= src_.size() || src_[pos_] != '{') return false;
    ++pos_;
    out.type = JsonVal::Type::Object;
    out.obj_val.clear();
    SkipWs();
    if (pos_ < src_.size() && src_[pos_] == '}') {
      ++pos_;
      return true;
    }
    while (true) {
      SkipWs();
      std::string key;
      if (!ParseString(key)) return false;
      SkipWs();
      if (pos_ >= src_.size() || src_[pos_] != ':') return false;
      ++pos_;
      JsonVal val;
      if (!ParseValue(val)) return false;
      out.obj_val.emplace(std::move(key), std::move(val));
      SkipWs();
      if (pos_ >= src_.size()) return false;
      if (src_[pos_] == '}') {
        ++pos_;
        return true;
      }
      if (src_[pos_] != ',') return false;
      ++pos_;
    }
  }

  std::string_view src_;
  std::size_t pos_{0};
};

std::string Trim(std::string_view sv) {
  std::size_t b = 0;
  while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
  std::size_t e = sv.size();
  while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
  return std::string(sv.substr(b, e - b));
}

std::string BytesToHex(std::span<const std::uint8_t> bytes) {
  std::ostringstream oss;
  oss << std::hex << std::setfill('0');
  for (std::uint8_t b : bytes) {
    oss << std::setw(2) << static_cast<unsigned int>(b);
  }
  return oss.str();
}

bool ContainsForbiddenKey(const std::string& key) {
  return key == "api_key" || key == "gemini_api_key" || key == "secret" ||
         key == "password" || key == "token" || key == "permissions";
}

bool ReadStringField(const std::unordered_map<std::string, JsonVal>& obj,
                     const std::string& key,
                     bool required,
                     std::string& target,
                     std::string& err_out) {
  auto it = obj.find(key);
  if (it == obj.end()) {
    if (required) {
      err_out = "Missing mandatory config field: " + key;
      return false;
    }
    return true;
  }
  if (it->second.type != JsonVal::Type::String) {
    err_out = "Config field must be a string: " + key;
    return false;
  }
  target = it->second.str_val;
  return true;
}

bool ReadBoolField(const std::unordered_map<std::string, JsonVal>& obj,
                   const std::string& key,
                   bool required,
                   bool& target,
                   std::string& err_out) {
  auto it = obj.find(key);
  if (it == obj.end()) {
    if (required) {
      err_out = "Missing mandatory config field: " + key;
      return false;
    }
    return true;
  }
  if (it->second.type != JsonVal::Type::Bool) {
    err_out = "Config field must be a boolean: " + key;
    return false;
  }
  target = it->second.bool_val;
  return true;
}

template <typename UIntT>
bool ReadUIntField(const std::unordered_map<std::string, JsonVal>& obj,
                   const std::string& key,
                   bool required,
                   UIntT& target,
                   std::string& err_out) {
  auto it = obj.find(key);
  if (it == obj.end()) {
    if (required) {
      err_out = "Missing mandatory config field: " + key;
      return false;
    }
    return true;
  }
  if (it->second.type != JsonVal::Type::Int || it->second.int_val < 0 ||
      it->second.int_val > static_cast<std::int64_t>(std::numeric_limits<UIntT>::max())) {
    err_out = "Config field must be a valid non-negative integer: " + key;
    return false;
  }
  target = static_cast<UIntT>(it->second.int_val);
  return true;
}

}  // namespace

database::RuntimeConfig ConfigManager::DefaultConfig() {
  return database::RuntimeConfig{};
}

void ConfigManager::ApplySafeDefaults(database::RuntimeConfig& cfg) {
  const auto def = DefaultConfig();
  if (cfg.environment.empty()) cfg.environment = def.environment;
  if (cfg.voice_profile.empty()) cfg.voice_profile = def.voice_profile;
  if (cfg.rules_cache_capacity == 0U) cfg.rules_cache_capacity = def.rules_cache_capacity;
  if (cfg.db_cache_entries == 0U) cfg.db_cache_entries = def.db_cache_entries;
  if (cfg.db_cache_max_bytes == 0U) cfg.db_cache_max_bytes = def.db_cache_max_bytes;
  if (cfg.audio_frame_ms == 0U) cfg.audio_frame_ms = def.audio_frame_ms;
  if (cfg.vad_silence_threshold_ms == 0U) {
    cfg.vad_silence_threshold_ms = def.vad_silence_threshold_ms;
  }
  if (cfg.default_language.empty()) cfg.default_language = def.default_language;
  if (cfg.supported_languages.empty()) cfg.supported_languages = def.supported_languages;
  if (cfg.max_context_turns == 0U) cfg.max_context_turns = def.max_context_turns;
  if (cfg.max_memory_budget_mb == 0U) cfg.max_memory_budget_mb = def.max_memory_budget_mb;
}

core::Result<database::RuntimeConfig> ConfigManager::ParseConfigJsonl(
    std::string_view jsonl_content) {
  std::istringstream iss{std::string(jsonl_content)};
  std::string line;
  std::string active_json_line;
  while (std::getline(iss, line)) {
    const std::string trimmed = Trim(line);
    if (trimmed.empty() || trimmed[0] == '#') {
      continue;
    }
    if (!active_json_line.empty()) {
      return core::Result<database::RuntimeConfig>::Error(
          core::ErrorCode::InvalidArgument,
          "Config JSONL must contain exactly one active configuration object");
    }
    active_json_line = trimmed;
  }

  if (active_json_line.empty()) {
    return core::Result<database::RuntimeConfig>::Error(
        core::ErrorCode::InvalidArgument, "Config JSONL is empty");
  }

  JsonVal root;
  StrictJsonParser parser(active_json_line);
  if (!parser.Parse(root) || root.type != JsonVal::Type::Object) {
    return core::Result<database::RuntimeConfig>::Error(
        core::ErrorCode::DecodeFailure, "Malformed JSON object in config JSONL");
  }

  for (const auto& [key, _] : root.obj_val) {
    if (ContainsForbiddenKey(key)) {
      return core::Result<database::RuntimeConfig>::Error(
          core::ErrorCode::RuleViolation,
          "Forbidden credential/permission key in config: " + key);
    }
  }

  database::RuntimeConfig cfg = DefaultConfig();
  std::string err;
  const auto& obj = root.obj_val;

  // Mandatory fields
  if (!ReadStringField(obj, "config_id", true, cfg.config_id, err) ||
      !ReadUIntField(obj, "schema_version", true, cfg.schema_version, err) ||
      !ReadStringField(obj, "version", true, cfg.version, err) ||
      !ReadStringField(obj, "assistant_identity", true, cfg.assistant_identity, err) ||
      !ReadBoolField(obj, "offline_only", true, cfg.offline_only, err) ||
      !ReadUIntField(obj, "audio_sample_rate_hz", true, cfg.audio_sample_rate_hz, err) ||
      !ReadUIntField(obj, "audio_channels", true, cfg.audio_channels, err)) {
    return core::Result<database::RuntimeConfig>::Error(core::ErrorCode::InvalidArgument, err);
  }

  // Optional fields (preserve safe defaults when omitted; strictly type-checked when present)
  if (!ReadStringField(obj, "environment", false, cfg.environment, err) ||
      !ReadStringField(obj, "voice_profile", false, cfg.voice_profile, err) ||
      !ReadBoolField(obj, "assistant_enabled_by_default", false,
                     cfg.assistant_enabled_by_default, err) ||
      !ReadBoolField(obj, "strict_integrity_check", false, cfg.strict_integrity_check, err) ||
      !ReadUIntField(obj, "rules_cache_capacity", false, cfg.rules_cache_capacity, err) ||
      !ReadUIntField(obj, "db_cache_entries", false, cfg.db_cache_entries, err) ||
      !ReadUIntField(obj, "db_cache_max_bytes", false, cfg.db_cache_max_bytes, err) ||
      !ReadUIntField(obj, "audio_frame_ms", false, cfg.audio_frame_ms, err) ||
      !ReadUIntField(obj, "vad_silence_threshold_ms", false, cfg.vad_silence_threshold_ms, err) ||
      !ReadBoolField(obj, "echo_cancellation_enabled", false,
                     cfg.echo_cancellation_enabled, err) ||
      !ReadBoolField(obj, "barge_in_enabled", false, cfg.barge_in_enabled, err) ||
      !ReadStringField(obj, "default_language", false, cfg.default_language, err) ||
      !ReadUIntField(obj, "max_context_turns", false, cfg.max_context_turns, err) ||
      !ReadUIntField(obj, "max_memory_budget_mb", false, cfg.max_memory_budget_mb, err)) {
    return core::Result<database::RuntimeConfig>::Error(core::ErrorCode::InvalidArgument, err);
  }

  if (auto it = obj.find("supported_languages"); it != obj.end()) {
    if (it->second.type != JsonVal::Type::Array || it->second.arr_val.empty()) {
      return core::Result<database::RuntimeConfig>::Error(
          core::ErrorCode::InvalidArgument,
          "supported_languages must be a non-empty array of strings");
    }
    cfg.supported_languages.clear();
    for (const auto& elem : it->second.arr_val) {
      if (elem.type != JsonVal::Type::String) {
        return core::Result<database::RuntimeConfig>::Error(
            core::ErrorCode::InvalidArgument,
            "supported_languages elements must be strings");
      }
      cfg.supported_languages.push_back(elem.str_val);
    }
  }

  ApplySafeDefaults(cfg);
  if (auto st = ValidateConfig(cfg); !st.ok()) {
    return core::Result<database::RuntimeConfig>::Error(st.code, st.message);
  }
  return core::Result<database::RuntimeConfig>::Ok(std::move(cfg));
}

core::Status ConfigManager::ValidateConfig(const database::RuntimeConfig& cfg) {
  if (cfg.config_id.empty()) {
    return core::Status::Error(core::ErrorCode::InvalidArgument, "config_id must be non-empty");
  }
  if (cfg.schema_version < kMinConfigSchemaVersion ||
      cfg.schema_version > kCurrentConfigSchemaVersion) {
    return core::Status::Error(
        core::ErrorCode::SchemaIncompatible,
        "Unsupported config schema_version: " + std::to_string(cfg.schema_version));
  }
  if (cfg.version.empty()) {
    return core::Status::Error(core::ErrorCode::InvalidArgument, "version must be non-empty");
  }
  if (cfg.environment != "production" && cfg.environment != "development" &&
      cfg.environment != "test") {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               "Invalid environment: " + cfg.environment);
  }
  if (cfg.assistant_identity != "FRIDAY") {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               "assistant_identity must be FRIDAY");
  }
  if (cfg.voice_profile != "female_default") {
    return core::Status::Error(core::ErrorCode::RuleViolation,
                               "Unsupported voice_profile (FRD-PERS-002): " + cfg.voice_profile);
  }
  if (!cfg.offline_only) {
    return core::Status::Error(core::ErrorCode::RuleViolation,
                               "offline_only must be true (FRD-SYST-009)");
  }
  if (cfg.rules_cache_capacity < 8U || cfg.rules_cache_capacity > 256U) {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               "rules_cache_capacity out of range [8..256]");
  }
  if (cfg.db_cache_entries < 16U || cfg.db_cache_entries > 512U) {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               "db_cache_entries out of range [16..512]");
  }
  if (cfg.db_cache_max_bytes < 65536U || cfg.db_cache_max_bytes > 2097152U) {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               "db_cache_max_bytes out of range [65536..2097152]");
  }
  if (cfg.audio_sample_rate_hz != 16000U) {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               "audio_sample_rate_hz must be 16000 Hz");
  }
  if (cfg.audio_channels != 1U) {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               "audio_channels must be 1 (mono)");
  }
  if (cfg.audio_frame_ms < 10U || cfg.audio_frame_ms > 40U) {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               "audio_frame_ms out of range [10..40]");
  }
  if (cfg.vad_silence_threshold_ms < 300U || cfg.vad_silence_threshold_ms > 2500U) {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               "vad_silence_threshold_ms out of range [300..2500]");
  }
  if (cfg.default_language != "auto" && cfg.default_language != "en" &&
      cfg.default_language != "hi" && cfg.default_language != "hinglish") {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               "Invalid default_language: " + cfg.default_language);
  }
  if (cfg.supported_languages.empty()) {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               "supported_languages must not be empty");
  }
  for (const auto& lang : cfg.supported_languages) {
    if (lang != "en" && lang != "hi" && lang != "hinglish") {
      return core::Status::Error(core::ErrorCode::InvalidArgument,
                                 "Unsupported language entry: " + lang);
    }
  }
  if (cfg.max_context_turns < 1U || cfg.max_context_turns > 16U) {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               "max_context_turns out of range [1..16]");
  }
  if (cfg.max_memory_budget_mb < 16U || cfg.max_memory_budget_mb > 512U) {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               "max_memory_budget_mb out of range [16..512]");
  }
  return core::Status::Ok();
}

core::Result<database::RuntimeConfig> ConfigManager::ReadAndVerifyHbinFile(
    const std::filesystem::path& hbin_path,
    std::array<std::uint8_t, 32>* out_sha256,
    std::uint64_t* out_file_size) {
  std::error_code ec;
  const auto fsize = std::filesystem::file_size(hbin_path, ec);
  if (ec) {
    return core::Result<database::RuntimeConfig>::Error(
        core::ErrorCode::NotFound, "Config HBIN file not found: " + hbin_path.string());
  }
  if (fsize < hbin::kFileHeaderSize || fsize > kMaxConfigFileBytes) {
    return core::Result<database::RuntimeConfig>::Error(
        core::ErrorCode::StorageCorruption,
        "Invalid config HBIN file size: " + hbin_path.string());
  }

  std::ifstream in(hbin_path, std::ios::binary);
  if (!in.is_open()) {
    return core::Result<database::RuntimeConfig>::Error(
        core::ErrorCode::IoError, "Cannot open config HBIN file: " + hbin_path.string());
  }
  std::vector<std::uint8_t> raw(static_cast<std::size_t>(fsize));
  if (!in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()))) {
    return core::Result<database::RuntimeConfig>::Error(
        core::ErrorCode::IoError, "Failed reading config HBIN file");
  }

  auto hdr = hbin::ParseFileHeader(raw);
  if (!hdr.ok()) {
    return core::Result<database::RuntimeConfig>::Error(hdr.status.code, hdr.status.message);
  }
  if (hdr.value.file_type != static_cast<std::uint16_t>(database::DbFileType::DbConfig)) {
    return core::Result<database::RuntimeConfig>::Error(
        core::ErrorCode::SchemaIncompatible, "Unexpected HBIN file_type for config");
  }
  if (hdr.value.record_count != 1U) {
    return core::Result<database::RuntimeConfig>::Error(
        core::ErrorCode::StorageCorruption, "Config HBIN must contain exactly 1 block");
  }
  if (hbin::kFileHeaderSize + hdr.value.payload_length != raw.size()) {
    return core::Result<database::RuntimeConfig>::Error(
        core::ErrorCode::StorageCorruption, "Config HBIN payload length mismatch");
  }

  const auto payload_span = std::span<const std::uint8_t>(raw).subspan(hbin::kFileHeaderSize);
  if (hbin::ComputeCrc32(payload_span) != hdr.value.payload_crc32) {
    return core::Result<database::RuntimeConfig>::Error(
        core::ErrorCode::IntegrityFailed, "Config HBIN payload CRC32 mismatch");
  }

  if (payload_span.size() < hbin::kBlockHeaderSize) {
    return core::Result<database::RuntimeConfig>::Error(
        core::ErrorCode::StorageCorruption, "Truncated config HBLK block header");
  }
  auto blk_hdr = hbin::ParseBlockHeader(payload_span.first(hbin::kBlockHeaderSize));
  if (!blk_hdr.ok()) {
    return core::Result<database::RuntimeConfig>::Error(blk_hdr.status.code,
                                                        blk_hdr.status.message);
  }
  if (hbin::kBlockHeaderSize + blk_hdr.value.payload_length != payload_span.size()) {
    return core::Result<database::RuntimeConfig>::Error(
        core::ErrorCode::StorageCorruption, "Config HBLK block size mismatch");
  }

  auto decoded = database::HbinDatabaseCodec::DecodeRuntimeConfig(payload_span);
  if (!decoded.ok()) {
    return decoded;
  }

  ApplySafeDefaults(decoded.value);
  if (auto st = ValidateConfig(decoded.value); !st.ok()) {
    return core::Result<database::RuntimeConfig>::Error(st.code, st.message);
  }

  if (out_sha256 != nullptr) {
    *out_sha256 = hbin::ComputeSha256(raw);
  }
  if (out_file_size != nullptr) {
    *out_file_size = static_cast<std::uint64_t>(raw.size());
  }
  return decoded;
}

core::Result<ConfigCompileReport> ConfigManager::CompileJsonlToHbin(
    const std::filesystem::path& jsonl_path,
    const std::filesystem::path& output_hbin_path) {
  std::ifstream in(jsonl_path);
  if (!in.is_open()) {
    return core::Result<ConfigCompileReport>::Error(
        core::ErrorCode::NotFound, "Cannot open config JSONL: " + jsonl_path.string());
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  auto parsed = ParseConfigJsonl(ss.str());
  if (!parsed.ok()) {
    return core::Result<ConfigCompileReport>::Error(parsed.status.code, parsed.status.message);
  }

  auto encoded_blk = database::HbinDatabaseCodec::EncodeRuntimeConfig(parsed.value);
  if (!encoded_blk.ok()) {
    return core::Result<ConfigCompileReport>::Error(encoded_blk.status.code,
                                                    encoded_blk.status.message);
  }

  if (auto st = database::HbinDatabaseWriter::WriteHbinFileAtomic(
          output_hbin_path, database::DbFileType::DbConfig, hbin::kFlagReadOnly,
          {encoded_blk.value});
      !st.ok()) {
    return core::Result<ConfigCompileReport>::Error(st.code, st.message);
  }

  std::array<std::uint8_t, 32> sha{};
  std::uint64_t fsize = 0;
  auto verified = ReadAndVerifyHbinFile(output_hbin_path, &sha, &fsize);
  if (!verified.ok()) {
    return core::Result<ConfigCompileReport>::Error(verified.status.code, verified.status.message);
  }

  std::ifstream rb(output_hbin_path, std::ios::binary);
  std::vector<std::uint8_t> raw(static_cast<std::size_t>(fsize));
  rb.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
  auto hdr = hbin::ParseFileHeader(raw);
  if (!hdr.ok()) {
    return core::Result<ConfigCompileReport>::Error(hdr.status.code, hdr.status.message);
  }

  return core::Result<ConfigCompileReport>::Ok(ConfigCompileReport{
      .output_hbin_path = output_hbin_path,
      .file_size_bytes = fsize,
      .header_crc32 = hdr.value.header_crc32,
      .payload_crc32 = hdr.value.payload_crc32,
      .sha256_digest = sha,
      .config = std::move(verified.value),
  });
}

core::Status ConfigManager::LoadFromHbin(const std::filesystem::path& hbin_path) {
  std::array<std::uint8_t, 32> sha{};
  auto res = ReadAndVerifyHbinFile(hbin_path, &sha, nullptr);
  if (!res.ok()) {
    std::unique_lock lock(mutex_);
    status_.last_error = res.status.message;
    return res.status;
  }

  std::unique_lock lock(mutex_);
  active_config_ = std::move(res.value);
  status_.loaded_from_hbin = true;
  status_.using_safe_defaults = false;
  status_.migrated_from_v1 = active_config_.migrated_from_v1;
  status_.schema_version = active_config_.schema_version;
  status_.version = active_config_.version;
  status_.config_sha256_hex = BytesToHex(sha);
  status_.last_error.clear();
  return core::Status::Ok();
}

core::Status ConfigManager::SafeUpdateFromJsonl(const std::filesystem::path& jsonl_path,
                                                const std::filesystem::path& target_hbin_path) {
  auto staging_path = target_hbin_path;
  staging_path += ".staging";

  std::error_code ec;
  if (target_hbin_path.has_parent_path()) {
    std::filesystem::create_directories(target_hbin_path.parent_path(), ec);
  }

  auto compiled = CompileJsonlToHbin(jsonl_path, staging_path);
  if (!compiled.ok()) {
    std::filesystem::remove(staging_path, ec);
    std::unique_lock lock(mutex_);
    status_.last_error = compiled.status.message;
    return compiled.status;
  }

  std::filesystem::rename(staging_path, target_hbin_path, ec);
  if (ec) {
    std::filesystem::remove(staging_path, ec);
    std::unique_lock lock(mutex_);
    status_.last_error = "Atomic config update rename failed";
    return core::Status::Error(core::ErrorCode::IoError, status_.last_error);
  }

  return LoadFromHbin(target_hbin_path);
}

void ConfigManager::LoadWithSafeFallback(const std::filesystem::path& hbin_path) {
  if (!hbin_path.empty()) {
    auto st = LoadFromHbin(hbin_path);
    if (st.ok()) {
      return;
    }
    std::unique_lock lock(mutex_);
    active_config_ = DefaultConfig();
    status_.loaded_from_hbin = false;
    status_.using_safe_defaults = true;
    status_.migrated_from_v1 = false;
    status_.schema_version = active_config_.schema_version;
    status_.version = active_config_.version;
    status_.config_sha256_hex.clear();
    status_.last_error = st.message;
    return;
  }
  ResetToDefaults();
}

void ConfigManager::ResetToDefaults() {
  std::unique_lock lock(mutex_);
  active_config_ = DefaultConfig();
  status_ = ConfigRuntimeStatus{};
}

database::RuntimeConfig ConfigManager::GetConfig() const {
  std::shared_lock lock(mutex_);
  return active_config_;
}

ConfigRuntimeStatus ConfigManager::GetStatus() const {
  std::shared_lock lock(mutex_);
  return status_;
}

}  // namespace friday::config
