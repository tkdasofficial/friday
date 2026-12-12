#include "friday/rules/rules_manager.hpp"

#include <algorithm>
#include <fstream>
#include <mutex>
#include <unordered_set>

namespace friday::rules {

namespace {

[[nodiscard]] core::Result<std::vector<std::uint8_t>> ReadEntireFile(
    const std::filesystem::path& path, std::size_t max_bytes = 4 * 1024 * 1024) {
  std::error_code ec;
  const auto fsize = std::filesystem::file_size(path, ec);
  if (ec) {
    return core::Result<std::vector<std::uint8_t>>::Error(
        core::ErrorCode::NotFound, "Cannot stat HBIN file: " + path.string());
  }
  if (fsize < hbin::kFileHeaderSize || fsize > max_bytes) {
    return core::Result<std::vector<std::uint8_t>>::Error(
        core::ErrorCode::StorageCorruption, "Invalid HBIN file size: " + path.string());
  }
  std::ifstream in(path, std::ios::binary);
  if (!in.is_open()) {
    return core::Result<std::vector<std::uint8_t>>::Error(
        core::ErrorCode::IoError, "Cannot open HBIN file: " + path.string());
  }
  std::vector<std::uint8_t> buf(static_cast<std::size_t>(fsize));
  if (!in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()))) {
    return core::Result<std::vector<std::uint8_t>>::Error(
        core::ErrorCode::IoError, "Failed reading HBIN file: " + path.string());
  }
  return core::Result<std::vector<std::uint8_t>>::Ok(std::move(buf));
}

[[nodiscard]] core::Result<std::vector<std::vector<std::uint8_t>>> ValidateAndSplitBlocks(
    std::span<const std::uint8_t> file_bytes, hbin::FileType expected_type, hbin::FileHeader& out_hdr) {
  auto hdr_res = hbin::ParseFileHeader(file_bytes);
  if (!hdr_res.ok()) {
    return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
        hdr_res.status.code, hdr_res.status.message);
  }
  out_hdr = hdr_res.value;
  if (out_hdr.file_type != static_cast<std::uint16_t>(expected_type)) {
    return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
        core::ErrorCode::SchemaIncompatible, "Unexpected HBIN file_type");
  }
  if (hbin::kFileHeaderSize + out_hdr.payload_length != file_bytes.size()) {
    return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
        core::ErrorCode::StorageCorruption, "HBIN payload length mismatch");
  }
  const auto payload_span = file_bytes.subspan(hbin::kFileHeaderSize);
  if (hbin::ComputeCrc32(payload_span) != out_hdr.payload_crc32) {
    return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
        core::ErrorCode::IntegrityFailed, "HBIN payload CRC32 mismatch");
  }

  std::vector<std::vector<std::uint8_t>> blocks;
  blocks.reserve(out_hdr.record_count);
  std::size_t cursor = 0;
  for (std::uint32_t i = 0; i < out_hdr.record_count; ++i) {
    if (cursor + hbin::kBlockHeaderSize > payload_span.size()) {
      return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
          core::ErrorCode::StorageCorruption, "Truncated block header");
    }
    auto blk_hdr = hbin::ParseBlockHeader(payload_span.subspan(cursor, hbin::kBlockHeaderSize));
    if (!blk_hdr.ok()) {
      return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
          blk_hdr.status.code, blk_hdr.status.message);
    }
    const std::size_t total_blk = hbin::kBlockHeaderSize + blk_hdr.value.payload_length;
    if (cursor + total_blk > payload_span.size()) {
      return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
          core::ErrorCode::StorageCorruption, "Block payload overflows file bounds");
    }
    const auto blk_payload = payload_span.subspan(cursor + hbin::kBlockHeaderSize,
                                                  blk_hdr.value.payload_length);
    if (hbin::ComputeCrc32(blk_payload) != blk_hdr.value.payload_crc32) {
      return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
          core::ErrorCode::IntegrityFailed, "HBLK payload CRC32 mismatch");
    }
    const auto full_blk = payload_span.subspan(cursor, total_blk);
    blocks.emplace_back(full_blk.begin(), full_blk.end());
    cursor += total_blk;
  }
  if (cursor != payload_span.size()) {
    return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
        core::ErrorCode::StorageCorruption, "Trailing unindexed bytes in HBIN payload");
  }
  return core::Result<std::vector<std::vector<std::uint8_t>>>::Ok(std::move(blocks));
}

[[nodiscard]] bool ModuleMatches(std::string_view module_list, std::string_view target) {
  if (target.empty()) {
    return true;
  }
  std::size_t start = 0;
  while (start < module_list.size()) {
    const std::size_t pipe = module_list.find('|', start);
    const std::string_view token = (pipe == std::string_view::npos)
                                       ? module_list.substr(start)
                                       : module_list.substr(start, pipe - start);
    if (token == target) {
      return true;
    }
    if (pipe == std::string_view::npos) {
      break;
    }
    start = pipe + 1U;
  }
  return false;
}

[[nodiscard]] core::Status AtomicWriteBytes(const std::filesystem::path& target,
                                            std::span<const std::uint8_t> data) {
  auto tmp = target;
  tmp += ".wal.tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
      return core::Status::Error(core::ErrorCode::IoError, "Cannot open temp WAL file");
    }
    if (!out.write(reinterpret_cast<const char*>(data.data()),
                   static_cast<std::streamsize>(data.size()))) {
      return core::Status::Error(core::ErrorCode::IoError, "Failed writing temp WAL file");
    }
    out.flush();
    if (!out.good()) {
      return core::Status::Error(core::ErrorCode::IoError, "Flush failed on temp WAL file");
    }
  }
  std::error_code ec;
  std::filesystem::rename(tmp, target, ec);
  if (ec) {
    std::filesystem::remove(tmp, ec);
    return core::Status::Error(core::ErrorCode::IoError, "Atomic rename failed");
  }
  return core::Status::Ok();
}

}  // namespace

RulesManager::RulesManager(std::size_t cache_capacity) : cache_(cache_capacity) {}

core::Status RulesManager::ValidatePathInsideRoot(const std::string& rel_path,
                                                  std::filesystem::path& out_full) const {
  if (rel_path.empty() || rel_path.find("..") != std::string::npos || rel_path[0] == '/' ||
      rel_path[0] == '\\') {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               "Invalid relative HBIN path: " + rel_path);
  }
  out_full = rules_root_ / rel_path;
  return core::Status::Ok();
}

core::Status RulesManager::Initialize(const std::filesystem::path& rules_root) {
  std::unique_lock lock(mutex_);
  initialized_ = false;
  integrity_verified_ = false;
  critical_loaded_ = false;
  manifest_.clear();
  integrity_entries_.clear();
  index_by_id_.clear();
  ids_by_category_.clear();
  critical_pinned_.clear();
  cache_.Clear();
  disk_block_reads_ = 0;

  if (rules_root.empty() || !std::filesystem::exists(rules_root)) {
    return core::Status::Error(core::ErrorCode::NotFound,
                               "RULES directory does not exist: " + rules_root.string());
  }
  rules_root_ = rules_root;

  if (auto st = LoadVersionFile(); !st.ok()) {
    return st;
  }
  if (auto st = LoadIntegrityFile(); !st.ok()) {
    return st;
  }
  if (auto st = LoadManifestFile(); !st.ok()) {
    return st;
  }
  if (auto st = LoadIndexFile(); !st.ok()) {
    return st;
  }

  // Verify integrity of all registered HBIN files without keeping their rule payloads in RAM.
  if (auto st = VerifyAllIntegrity(); !st.ok()) {
    return st;
  }
  integrity_verified_ = true;

  // Pre-load CRITICAL rules (CORE, SAFETY, PRIVACY_SECURITY) before normal processing.
  if (auto st = PreloadCriticalRules(); !st.ok()) {
    return st;
  }
  critical_loaded_ = true;
  initialized_ = true;
  return core::Status::Ok();
}

core::Status RulesManager::LoadVersionFile() {
  const auto path = rules_root_ / "REGISTRY" / "rules_version.hbin";
  auto raw = ReadEntireFile(path);
  if (!raw.ok()) {
    return raw.status;
  }
  hbin::FileHeader hdr{};
  auto blocks = ValidateAndSplitBlocks(raw.value, hbin::FileType::RegistryVersion, hdr);
  if (!blocks.ok() || blocks.value.empty()) {
    return blocks.ok() ? core::Status::Error(core::ErrorCode::StorageCorruption,
                                             "Empty rules_version.hbin")
                       : blocks.status;
  }
  const auto& blk = blocks.value[0];
  hbin::ByteReader r(std::span<const std::uint8_t>(blk).subspan(hbin::kBlockHeaderSize));
  VersionEntry v{};
  if (!r.ReadStr16(v.registry_id) || !r.ReadStr16(v.ruleset_version) ||
      !r.ReadU32(v.ruleset_version_packed) || !r.ReadU16(v.hbin_schema_major) ||
      !r.ReadU16(v.hbin_schema_minor) || !r.ReadU32(v.min_runtime_version_packed) ||
      !r.ReadU32(v.total_modules) || !r.ReadU32(v.total_rules) || !r.ReadStr16(v.created_date) ||
      !r.ReadStr16(v.release_notes) || !r.eof()) {
    return core::Status::Error(core::ErrorCode::DecodeFailure, "Malformed rules_version.hbin");
  }
  if (v.hbin_schema_major != hbin::kSchemaMajor) {
    return core::Status::Error(core::ErrorCode::SchemaIncompatible,
                               "Incompatible rules_version schema");
  }
  constexpr std::uint32_t kCurrentRuntimeVersion = (1U << 16U);
  if (v.min_runtime_version_packed > kCurrentRuntimeVersion) {
    return core::Status::Error(core::ErrorCode::SchemaIncompatible,
                               "Ruleset requires newer FRIDAY runtime");
  }
  version_info_ = std::move(v);
  return core::Status::Ok();
}

core::Status RulesManager::LoadIntegrityFile() {
  const auto path = rules_root_ / "REGISTRY" / "rules_integrity.hbin";
  auto raw = ReadEntireFile(path);
  if (!raw.ok()) {
    return raw.status;
  }
  hbin::FileHeader hdr{};
  auto blocks = ValidateAndSplitBlocks(raw.value, hbin::FileType::RegistryIntegrity, hdr);
  if (!blocks.ok() || blocks.value.empty()) {
    return blocks.ok() ? core::Status::Error(core::ErrorCode::StorageCorruption,
                                             "Empty rules_integrity.hbin")
                       : blocks.status;
  }
  integrity_entries_.reserve(blocks.value.size());
  for (const auto& blk : blocks.value) {
    hbin::ByteReader r(std::span<const std::uint8_t>(blk).subspan(hbin::kBlockHeaderSize));
    IntegrityEntry e{};
    if (!r.ReadStr16(e.relative_path) || !r.ReadU64(e.file_size) || !r.ReadU32(e.record_count) ||
        !r.ReadU32(e.header_crc32) || !r.ReadU32(e.payload_crc32) ||
        !r.ReadBytes(e.sha256_digest) || !r.eof()) {
      return core::Status::Error(core::ErrorCode::DecodeFailure, "Malformed integrity entry");
    }
    integrity_entries_.push_back(std::move(e));
  }
  return core::Status::Ok();
}

core::Status RulesManager::LoadManifestFile() {
  const auto path = rules_root_ / "REGISTRY" / "rules_manifest.hbin";
  auto raw = ReadEntireFile(path);
  if (!raw.ok()) {
    return raw.status;
  }
  hbin::FileHeader hdr{};
  auto blocks = ValidateAndSplitBlocks(raw.value, hbin::FileType::RegistryManifest, hdr);
  if (!blocks.ok() || blocks.value.empty()) {
    return blocks.ok() ? core::Status::Error(core::ErrorCode::StorageCorruption,
                                             "Empty rules_manifest.hbin")
                       : blocks.status;
  }
  manifest_.reserve(blocks.value.size());
  for (const auto& blk : blocks.value) {
    hbin::ByteReader r(std::span<const std::uint8_t>(blk).subspan(hbin::kBlockHeaderSize));
    ManifestEntry m{};
    if (!r.ReadStr16(m.relative_path) || !r.ReadStr16(m.category) || !r.ReadU16(m.file_type) ||
        !r.ReadU16(m.flags) || !r.ReadU32(m.rule_count) || !r.ReadU32(m.min_priority) ||
        !r.ReadU32(m.max_priority) || !r.ReadU32(m.schema_version_packed) ||
        !r.ReadStr16(m.ruleset_version) || !r.eof()) {
      return core::Status::Error(core::ErrorCode::DecodeFailure, "Malformed manifest entry");
    }
    if (m.rule_count == 0U) {
      return core::Status::Error(core::ErrorCode::StorageCorruption,
                                 "Empty module in manifest: " + m.relative_path);
    }
    manifest_.push_back(std::move(m));
  }
  return core::Status::Ok();
}

core::Status RulesManager::LoadIndexFile() {
  const auto path = rules_root_ / "REGISTRY" / "rules_index.hbin";
  auto raw = ReadEntireFile(path);
  if (!raw.ok()) {
    return raw.status;
  }
  hbin::FileHeader hdr{};
  auto blocks = ValidateAndSplitBlocks(raw.value, hbin::FileType::RegistryIndex, hdr);
  if (!blocks.ok() || blocks.value.empty()) {
    return blocks.ok() ? core::Status::Error(core::ErrorCode::StorageCorruption,
                                             "Empty rules_index.hbin")
                       : blocks.status;
  }

  for (const auto& blk : blocks.value) {
    hbin::ByteReader r(std::span<const std::uint8_t>(blk).subspan(hbin::kBlockHeaderSize));
    IndexEntry idx{};
    std::uint8_t sev_raw = 0;
    std::uint8_t dir_raw = 0;
    std::uint8_t en_raw = 0;
    if (!r.ReadStr16(idx.rule_id) || !r.ReadStr16(idx.category) ||
        !r.ReadStr16(idx.relative_path) || !r.ReadStr16(idx.applicable_module) ||
        !r.ReadU64(idx.block_offset) || !r.ReadU32(idx.block_total_size) ||
        !r.ReadU16(idx.priority) || !r.ReadU8(sev_raw) || !r.ReadU8(dir_raw) ||
        !r.ReadU8(en_raw) || !r.ReadU32(idx.stage_mask) || !r.eof()) {
      return core::Status::Error(core::ErrorCode::DecodeFailure, "Malformed rules_index entry");
    }
    idx.severity = static_cast<SeverityTier>(sev_raw);
    idx.directive_mode = static_cast<DirectiveMode>(dir_raw);
    idx.enabled = (en_raw != 0U);
    if (index_by_id_.contains(idx.rule_id)) {
      return core::Status::Error(core::ErrorCode::DuplicateRuleId,
                                 "Duplicate rule ID in index: " + idx.rule_id);
    }
    ids_by_category_[idx.category].push_back(idx.rule_id);
    index_by_id_.emplace(idx.rule_id, std::move(idx));
  }
  return core::Status::Ok();
}

core::Status RulesManager::VerifyAllIntegrity() const {
  if (integrity_entries_.empty()) {
    return core::Status::Error(core::ErrorCode::IntegrityFailed, "No integrity entries loaded");
  }
  for (const auto& expected : integrity_entries_) {
    std::filesystem::path full;
    if (auto st = ValidatePathInsideRoot(expected.relative_path, full); !st.ok()) {
      return st;
    }
    auto raw = ReadEntireFile(full);
    if (!raw.ok()) {
      return core::Status::Error(core::ErrorCode::IntegrityFailed,
                                 "Missing or unreadable file: " + expected.relative_path);
    }
    if (raw.value.size() != expected.file_size) {
      return core::Status::Error(core::ErrorCode::IntegrityFailed,
                                 "File size mismatch: " + expected.relative_path);
    }
    auto hdr = hbin::ParseFileHeader(raw.value);
    if (!hdr.ok()) {
      return hdr.status;
    }
    if (hdr.value.record_count != expected.record_count ||
        hdr.value.header_crc32 != expected.header_crc32 ||
        hdr.value.payload_crc32 != expected.payload_crc32) {
      return core::Status::Error(core::ErrorCode::IntegrityFailed,
                                 "HBIN header/CRC mismatch: " + expected.relative_path);
    }
    const auto payload_span = std::span<const std::uint8_t>(raw.value).subspan(hbin::kFileHeaderSize);
    if (hbin::ComputeCrc32(payload_span) != expected.payload_crc32) {
      return core::Status::Error(core::ErrorCode::IntegrityFailed,
                                 "Payload CRC32 mismatch: " + expected.relative_path);
    }
    const auto digest = hbin::ComputeSha256(raw.value);
    if (digest != expected.sha256_digest) {
      return core::Status::Error(core::ErrorCode::IntegrityFailed,
                                 "SHA-256 digest mismatch: " + expected.relative_path);
    }
  }
  return core::Status::Ok();
}

core::Result<RuleRecord> RulesManager::DecodeRuleBlock(std::span<const std::uint8_t> block_bytes) {
  auto hdr = hbin::ParseBlockHeader(block_bytes);
  if (!hdr.ok()) {
    return core::Result<RuleRecord>::Error(hdr.status.code, hdr.status.message);
  }
  if (hdr.value.block_type != static_cast<std::uint16_t>(hbin::BlockType::RuleRecord)) {
    return core::Result<RuleRecord>::Error(core::ErrorCode::SchemaIncompatible,
                                           "Unexpected block type for RuleRecord");
  }
  if (block_bytes.size() != hbin::kBlockHeaderSize + hdr.value.payload_length) {
    return core::Result<RuleRecord>::Error(core::ErrorCode::StorageCorruption,
                                           "Block length mismatch");
  }
  const auto payload = block_bytes.subspan(hbin::kBlockHeaderSize);
  if (hbin::ComputeCrc32(payload) != hdr.value.payload_crc32) {
    return core::Result<RuleRecord>::Error(core::ErrorCode::IntegrityFailed,
                                           "RuleRecord CRC32 mismatch");
  }

  hbin::ByteReader r(payload);
  RuleRecord rec{};
  std::uint8_t sev_raw = 0;
  std::uint8_t dir_raw = 0;
  std::uint8_t en_raw = 0;
  std::uint8_t cp_raw = 0;
  if (!r.ReadStr16(rec.rule_id) || !r.ReadStr16(rec.category) || !r.ReadStr16(rec.rule_name) ||
      !r.ReadU16(rec.priority) || !r.ReadU8(sev_raw) || !r.ReadU8(dir_raw) ||
      !r.ReadStr16(rec.description) || !r.ReadStr16(rec.requirement) ||
      !r.ReadStr16(rec.applicable_module) || !r.ReadU32(rec.version_packed) ||
      !r.ReadStr16(rec.version_str) || !r.ReadU8(en_raw) || !r.ReadU32(rec.stage_mask) ||
      !r.ReadU8(cp_raw) || !r.eof()) {
    return core::Result<RuleRecord>::Error(core::ErrorCode::DecodeFailure,
                                           "Truncated or malformed RuleRecord fields");
  }
  rec.severity = static_cast<SeverityTier>(sev_raw);
  rec.directive_mode = static_cast<DirectiveMode>(dir_raw);
  rec.enabled = (en_raw != 0U);
  rec.conflict_policy = static_cast<ConflictPolicy>(cp_raw);

  if (auto st = ValidateRuleSchema(rec); !st.ok()) {
    return core::Result<RuleRecord>::Error(st.code, st.message);
  }
  return core::Result<RuleRecord>::Ok(std::move(rec));
}

core::Result<std::vector<std::uint8_t>> RulesManager::EncodeRuleBlock(const RuleRecord& rule) {
  if (auto st = ValidateRuleSchema(rule); !st.ok()) {
    return core::Result<std::vector<std::uint8_t>>::Error(st.code, st.message);
  }
  hbin::ByteWriter w;
  if (!w.WriteStr16(rule.rule_id) || !w.WriteStr16(rule.category) ||
      !w.WriteStr16(rule.rule_name)) {
    return core::Result<std::vector<std::uint8_t>>::Error(core::ErrorCode::InvalidArgument,
                                                          "Rule header string too long");
  }
  w.WriteU16(rule.priority);
  w.WriteU8(static_cast<std::uint8_t>(rule.severity));
  w.WriteU8(static_cast<std::uint8_t>(rule.directive_mode));
  if (!w.WriteStr16(rule.description) || !w.WriteStr16(rule.requirement) ||
      !w.WriteStr16(rule.applicable_module)) {
    return core::Result<std::vector<std::uint8_t>>::Error(core::ErrorCode::InvalidArgument,
                                                          "Rule body string too long");
  }
  w.WriteU32(rule.version_packed);
  if (!w.WriteStr16(rule.version_str)) {
    return core::Result<std::vector<std::uint8_t>>::Error(core::ErrorCode::InvalidArgument,
                                                          "Version string too long");
  }
  w.WriteU8(rule.enabled ? 1U : 0U);
  w.WriteU32(rule.stage_mask);
  w.WriteU8(static_cast<std::uint8_t>(rule.conflict_policy));

  const std::uint32_t bflags =
      (rule.enabled ? 1U : 0U) | (rule.severity == SeverityTier::Critical ? (1U << 1U) : 0U);
  return hbin::EncodeBlock(hbin::BlockType::RuleRecord, w.buffer(), bflags);
}

core::Status RulesManager::ValidateRuleSchema(const RuleRecord& rule) {
  if (rule.rule_id.empty() || rule.category.empty() || rule.rule_name.empty() ||
      rule.description.empty() || rule.requirement.empty() || rule.applicable_module.empty() ||
      rule.version_str.empty()) {
    return core::Status::Error(core::ErrorCode::SchemaIncompatible,
                               "RuleRecord missing required non-empty fields");
  }
  if (rule.priority == 0U || rule.priority > 1000U) {
    return core::Status::Error(core::ErrorCode::SchemaIncompatible,
                               "Rule priority out of valid range [1..1000]");
  }
  if (rule.directive_mode != DirectiveMode::MustDo &&
      rule.directive_mode != DirectiveMode::MustNotDo &&
      rule.directive_mode != DirectiveMode::MustSupport) {
    return core::Status::Error(core::ErrorCode::SchemaIncompatible,
                               "Invalid DirectiveMode value");
  }
  if (rule.stage_mask == 0U) {
    return core::Status::Error(core::ErrorCode::SchemaIncompatible,
                               "Rule stage_mask must target at least one stage");
  }
  return core::Status::Ok();
}

core::Result<RuleRecord> RulesManager::ReadRuleAtIndexEntry(const IndexEntry& entry) {
  std::filesystem::path full;
  if (auto st = ValidatePathInsideRoot(entry.relative_path, full); !st.ok()) {
    return core::Result<RuleRecord>::Error(st.code, st.message);
  }
  if (entry.block_total_size < hbin::kBlockHeaderSize ||
      entry.block_total_size > hbin::kBlockHeaderSize + hbin::kMaxBlockPayloadBytes) {
    return core::Result<RuleRecord>::Error(core::ErrorCode::StorageCorruption,
                                           "Invalid indexed block size");
  }

  std::ifstream in(full, std::ios::binary);
  if (!in.is_open()) {
    return core::Result<RuleRecord>::Error(core::ErrorCode::IoError,
                                           "Cannot open rule file: " + entry.relative_path);
  }
  in.seekg(static_cast<std::streamoff>(entry.block_offset), std::ios::beg);
  if (!in.good()) {
    return core::Result<RuleRecord>::Error(core::ErrorCode::StorageCorruption,
                                           "Invalid block offset in " + entry.relative_path);
  }
  std::vector<std::uint8_t> block_buf(entry.block_total_size);
  if (!in.read(reinterpret_cast<char*>(block_buf.data()),
               static_cast<std::streamsize>(block_buf.size()))) {
    return core::Result<RuleRecord>::Error(core::ErrorCode::IoError,
                                           "Failed reading indexed HBIN block");
  }
  ++disk_block_reads_;
  return DecodeRuleBlock(block_buf);
}

core::Status RulesManager::PreloadCriticalRules() {
  for (const auto& [rule_id, idx] : index_by_id_) {
    if (idx.severity == SeverityTier::Critical || idx.category == "CORE" ||
        idx.category == "SAFETY" || idx.category == "PRIVACY_SECURITY") {
      auto decoded = ReadRuleAtIndexEntry(idx);
      if (!decoded.ok()) {
        return decoded.status;
      }
      critical_pinned_.emplace(rule_id, std::move(decoded.value));
    }
  }
  if (critical_pinned_.empty()) {
    return core::Status::Error(core::ErrorCode::StorageCorruption,
                               "No critical governance rules found");
  }
  return core::Status::Ok();
}

core::Result<RuleRecord> RulesManager::GetRuleById(const std::string& rule_id) {
  std::unique_lock lock(mutex_);
  if (!initialized_) {
    return core::Result<RuleRecord>::Error(core::ErrorCode::ServiceRestricted,
                                           "RulesManager not initialized");
  }
  if (auto pin_it = critical_pinned_.find(rule_id); pin_it != critical_pinned_.end()) {
    return core::Result<RuleRecord>::Ok(pin_it->second);
  }
  if (auto cached = cache_.Get(rule_id); cached.has_value()) {
    return core::Result<RuleRecord>::Ok(*cached);
  }
  auto idx_it = index_by_id_.find(rule_id);
  if (idx_it == index_by_id_.end()) {
    return core::Result<RuleRecord>::Error(core::ErrorCode::NotFound,
                                           "Unknown Rule ID: " + rule_id);
  }
  auto loaded = ReadRuleAtIndexEntry(idx_it->second);
  if (!loaded.ok()) {
    return loaded;
  }
  cache_.Put(loaded.value);
  return loaded;
}

core::Result<std::vector<RuleRecord>> RulesManager::GetRulesByCategory(
    const std::string& category) {
  std::unique_lock lock(mutex_);
  if (!initialized_) {
    return core::Result<std::vector<RuleRecord>>::Error(core::ErrorCode::ServiceRestricted,
                                                        "RulesManager not initialized");
  }
  auto cat_it = ids_by_category_.find(category);
  if (cat_it == ids_by_category_.end()) {
    return core::Result<std::vector<RuleRecord>>::Error(core::ErrorCode::NotFound,
                                                        "Unknown category: " + category);
  }
  std::vector<RuleRecord> out;
  out.reserve(cat_it->second.size());
  for (const auto& rule_id : cat_it->second) {
    if (auto pin_it = critical_pinned_.find(rule_id); pin_it != critical_pinned_.end()) {
      out.push_back(pin_it->second);
      continue;
    }
    if (auto cached = cache_.Get(rule_id); cached.has_value()) {
      out.push_back(*cached);
      continue;
    }
    auto idx_it = index_by_id_.find(rule_id);
    if (idx_it == index_by_id_.end()) {
      continue;
    }
    auto loaded = ReadRuleAtIndexEntry(idx_it->second);
    if (!loaded.ok()) {
      return core::Result<std::vector<RuleRecord>>::Error(loaded.status.code,
                                                          loaded.status.message);
    }
    cache_.Put(loaded.value);
    out.push_back(std::move(loaded.value));
  }
  return ResolveConflicts(std::move(out));
}

core::Result<std::vector<RuleRecord>> RulesManager::GetApplicableRules(
    EnforcementStage stage, const std::string& module_name) {
  std::unique_lock lock(mutex_);
  if (!initialized_) {
    return core::Result<std::vector<RuleRecord>>::Error(core::ErrorCode::ServiceRestricted,
                                                        "RulesManager not initialized");
  }
  std::vector<RuleRecord> candidates;
  const auto stage_bit = static_cast<std::uint32_t>(stage);
  for (const auto& [rule_id, idx] : index_by_id_) {
    if (!idx.enabled) {
      continue;
    }
    if ((idx.stage_mask & stage_bit) == 0U) {
      continue;
    }
    if (!ModuleMatches(idx.applicable_module, module_name)) {
      continue;
    }
    if (auto pin_it = critical_pinned_.find(rule_id); pin_it != critical_pinned_.end()) {
      candidates.push_back(pin_it->second);
      continue;
    }
    if (auto cached = cache_.Get(rule_id); cached.has_value()) {
      candidates.push_back(*cached);
      continue;
    }
    auto loaded = ReadRuleAtIndexEntry(idx);
    if (!loaded.ok()) {
      return core::Result<std::vector<RuleRecord>>::Error(loaded.status.code,
                                                          loaded.status.message);
    }
    cache_.Put(loaded.value);
    candidates.push_back(std::move(loaded.value));
  }
  return ResolveConflicts(std::move(candidates));
}

core::Result<std::vector<RuleRecord>> RulesManager::ResolveConflicts(
    std::vector<RuleRecord> candidates) {
  std::unordered_set<std::string> seen_ids;
  std::vector<RuleRecord> filtered;
  filtered.reserve(candidates.size());

  for (auto& r : candidates) {
    if (!seen_ids.insert(r.rule_id).second) {
      return core::Result<std::vector<RuleRecord>>::Error(
          core::ErrorCode::DuplicateRuleId, "Duplicate Rule ID in conflict resolution: " + r.rule_id);
    }
    if (r.enabled) {
      filtered.push_back(std::move(r));
    }
  }

  std::sort(filtered.begin(), filtered.end(), [](const RuleRecord& a, const RuleRecord& b) {
    if (a.priority != b.priority) {
      return a.priority > b.priority;
    }
    if (a.severity != b.severity) {
      return static_cast<std::uint8_t>(a.severity) > static_cast<std::uint8_t>(b.severity);
    }
    if (a.directive_mode != b.directive_mode) {
      // MUST_NOT_DO (2) overrides MUST_DO (1) / MUST_SUPPORT (3) on equal priority (fail-closed)
      if (a.directive_mode == DirectiveMode::MustNotDo) return true;
      if (b.directive_mode == DirectiveMode::MustNotDo) return false;
    }
    return a.rule_id < b.rule_id;
  });

  return core::Result<std::vector<RuleRecord>>::Ok(std::move(filtered));
}

core::Status RulesManager::ApplyValidatedRuleUpdate(const RuleRecord& updated_rule,
                                                    bool authorized_config_update) {
  std::unique_lock lock(mutex_);
  if (!initialized_) {
    return core::Status::Error(core::ErrorCode::ServiceRestricted, "RulesManager not initialized");
  }
  if (!authorized_config_update) {
    return core::Status::Error(core::ErrorCode::RuleViolation,
                               "Rule update rejected without explicit authorization");
  }
  if (auto st = ValidateRuleSchema(updated_rule); !st.ok()) {
    return st;
  }

  auto idx_it = index_by_id_.find(updated_rule.rule_id);
  if (idx_it == index_by_id_.end()) {
    return core::Status::Error(core::ErrorCode::NotFound,
                               "Cannot update unknown rule ID: " + updated_rule.rule_id);
  }
  const IndexEntry& existing_idx = idx_it->second;
  if (existing_idx.category != updated_rule.category) {
    return core::Status::Error(core::ErrorCode::RuleViolation,
                               "Rule category mismatch during update");
  }
  if (existing_idx.category == "CORE" || existing_idx.category == "SAFETY" ||
      existing_idx.category == "PRIVACY_SECURITY") {
    return core::Status::Error(core::ErrorCode::RuleViolation,
                               "Immutable core/safety/privacy rules cannot be modified at runtime");
  }

  auto existing_res = ReadRuleAtIndexEntry(existing_idx);
  if (!existing_res.ok()) {
    return existing_res.status;
  }
  if (updated_rule.version_packed <= existing_res.value.version_packed) {
    return core::Status::Error(core::ErrorCode::SchemaIncompatible,
                               "Rule version must strictly increase for update");
  }

  std::filesystem::path target_file;
  if (auto st = ValidatePathInsideRoot(existing_idx.relative_path, target_file); !st.ok()) {
    return st;
  }
  auto file_raw = ReadEntireFile(target_file);
  if (!file_raw.ok()) {
    return file_raw.status;
  }
  hbin::FileHeader hdr{};
  auto blocks_res = ValidateAndSplitBlocks(file_raw.value, hbin::FileType::RuleModule, hdr);
  if (!blocks_res.ok()) {
    return blocks_res.status;
  }

  std::vector<std::vector<std::uint8_t>> updated_blocks;
  updated_blocks.reserve(blocks_res.value.size());
  std::vector<std::pair<std::string, std::pair<std::uint64_t, std::uint32_t>>> updated_offsets;
  std::uint64_t offset = hbin::kFileHeaderSize;

  for (const auto& blk : blocks_res.value) {
    auto dec = DecodeRuleBlock(blk);
    if (!dec.ok()) {
      return dec.status;
    }
    if (dec.value.rule_id == updated_rule.rule_id) {
      auto enc = EncodeRuleBlock(updated_rule);
      if (!enc.ok()) {
        return enc.status;
      }
      updated_offsets.emplace_back(updated_rule.rule_id,
                                   std::make_pair(offset, static_cast<std::uint32_t>(enc.value.size())));
      offset += enc.value.size();
      updated_blocks.push_back(std::move(enc.value));
    } else {
      updated_offsets.emplace_back(dec.value.rule_id,
                                   std::make_pair(offset, static_cast<std::uint32_t>(blk.size())));
      offset += blk.size();
      updated_blocks.push_back(blk);
    }
  }

  auto new_file = hbin::EncodeHbinFile(hbin::FileType::RuleModule, hdr.flags, updated_blocks);
  if (!new_file.ok()) {
    return new_file.status;
  }
  if (auto st = AtomicWriteBytes(target_file, new_file.value); !st.ok()) {
    return st;
  }

  // Update in-memory index offsets + cache + integrity record + persist index/integrity.
  for (const auto& [rid, off_pair] : updated_offsets) {
    auto& entry = index_by_id_.at(rid);
    entry.block_offset = off_pair.first;
    entry.block_total_size = off_pair.second;
    if (rid == updated_rule.rule_id) {
      entry.priority = updated_rule.priority;
      entry.severity = updated_rule.severity;
      entry.directive_mode = updated_rule.directive_mode;
      entry.enabled = updated_rule.enabled;
      entry.stage_mask = updated_rule.stage_mask;
      entry.applicable_module = updated_rule.applicable_module;
    }
  }
  cache_.Invalidate(updated_rule.rule_id);
  cache_.Put(updated_rule);

  const auto new_hdr = hbin::ParseFileHeader(new_file.value);
  if (!new_hdr.ok()) {
    return new_hdr.status;
  }
  const auto new_sha = hbin::ComputeSha256(new_file.value);
  for (auto& ie : integrity_entries_) {
    if (ie.relative_path == existing_idx.relative_path) {
      ie.file_size = new_file.value.size();
      ie.record_count = new_hdr.value.record_count;
      ie.header_crc32 = new_hdr.value.header_crc32;
      ie.payload_crc32 = new_hdr.value.payload_crc32;
      ie.sha256_digest = new_sha;
      break;
    }
  }

  // Persist updated rules_index.hbin and rules_integrity.hbin atomically.
  std::vector<std::vector<std::uint8_t>> idx_blocks;
  idx_blocks.reserve(index_by_id_.size());
  for (const auto& [_, idx] : index_by_id_) {
    hbin::ByteWriter w;
    if (!w.WriteStr16(idx.rule_id) || !w.WriteStr16(idx.category) ||
        !w.WriteStr16(idx.relative_path) || !w.WriteStr16(idx.applicable_module)) {
      return core::Status::Error(core::ErrorCode::InvalidArgument, "Index string overflow");
    }
    w.WriteU64(idx.block_offset);
    w.WriteU32(idx.block_total_size);
    w.WriteU16(idx.priority);
    w.WriteU8(static_cast<std::uint8_t>(idx.severity));
    w.WriteU8(static_cast<std::uint8_t>(idx.directive_mode));
    w.WriteU8(idx.enabled ? 1U : 0U);
    w.WriteU32(idx.stage_mask);
    auto b = hbin::EncodeBlock(hbin::BlockType::IndexEntry, w.buffer(),
                               (idx.enabled ? 1U : 0U) |
                                   (idx.severity == SeverityTier::Critical ? 2U : 0U));
    if (!b.ok()) return b.status;
    idx_blocks.push_back(std::move(b.value));
  }
  auto new_idx_file = hbin::EncodeHbinFile(
      hbin::FileType::RegistryIndex, hbin::kFlagCriticalPreload | hbin::kFlagReadOnly, idx_blocks);
  if (!new_idx_file.ok()) return new_idx_file.status;
  if (auto st = AtomicWriteBytes(rules_root_ / "REGISTRY" / "rules_index.hbin", new_idx_file.value);
      !st.ok()) {
    return st;
  }

  const auto idx_hdr = hbin::ParseFileHeader(new_idx_file.value);
  if (!idx_hdr.ok()) return idx_hdr.status;
  const auto idx_sha = hbin::ComputeSha256(new_idx_file.value);
  for (auto& ie : integrity_entries_) {
    if (ie.relative_path == "REGISTRY/rules_index.hbin") {
      ie.file_size = new_idx_file.value.size();
      ie.record_count = idx_hdr.value.record_count;
      ie.header_crc32 = idx_hdr.value.header_crc32;
      ie.payload_crc32 = idx_hdr.value.payload_crc32;
      ie.sha256_digest = idx_sha;
      break;
    }
  }

  std::vector<std::vector<std::uint8_t>> int_blocks;
  int_blocks.reserve(integrity_entries_.size());
  for (const auto& ie : integrity_entries_) {
    hbin::ByteWriter w;
    if (!w.WriteStr16(ie.relative_path)) {
      return core::Status::Error(core::ErrorCode::InvalidArgument, "Integrity path overflow");
    }
    w.WriteU64(ie.file_size);
    w.WriteU32(ie.record_count);
    w.WriteU32(ie.header_crc32);
    w.WriteU32(ie.payload_crc32);
    w.WriteBytes(ie.sha256_digest);
    auto b = hbin::EncodeBlock(hbin::BlockType::IntegrityEntry, w.buffer(), 3U);
    if (!b.ok()) return b.status;
    int_blocks.push_back(std::move(b.value));
  }
  auto new_int_file = hbin::EncodeHbinFile(
      hbin::FileType::RegistryIntegrity,
      hbin::kFlagCriticalPreload | hbin::kFlagImmutableCore | hbin::kFlagReadOnly, int_blocks);
  if (!new_int_file.ok()) return new_int_file.status;
  return AtomicWriteBytes(rules_root_ / "REGISTRY" / "rules_integrity.hbin", new_int_file.value);
}

bool RulesManager::AreCriticalRulesReady() const noexcept {
  std::shared_lock lock(mutex_);
  return initialized_ && integrity_verified_ && critical_loaded_;
}

RegistryStats RulesManager::GetStats() const {
  std::shared_lock lock(mutex_);
  return RegistryStats{
      .initialized = initialized_,
      .integrity_verified = integrity_verified_,
      .critical_rules_loaded = critical_loaded_,
      .total_indexed_rules = static_cast<std::uint32_t>(index_by_id_.size()),
      .total_modules = static_cast<std::uint32_t>(manifest_.size()),
      .cached_rules_count = static_cast<std::uint32_t>(cache_.size()),
      .cache_capacity = static_cast<std::uint32_t>(cache_.capacity()),
      .cache_hits = cache_.hits(),
      .cache_misses = cache_.misses(),
      .disk_block_reads = disk_block_reads_,
      .ruleset_version = version_info_.ruleset_version,
  };
}

std::vector<ManifestEntry> RulesManager::GetManifest() const {
  std::shared_lock lock(mutex_);
  return manifest_;
}

VersionEntry RulesManager::GetVersionInfo() const {
  std::shared_lock lock(mutex_);
  return version_info_;
}

}  // namespace friday::rules
