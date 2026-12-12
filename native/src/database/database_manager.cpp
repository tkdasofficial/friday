#include "friday/database/database_manager.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <mutex>
#include <sstream>
#include <unordered_set>

#include "friday/database/hbin_database_io.hpp"
#include "friday/hbin/hbin_format.hpp"

namespace friday::database {

namespace {

std::string LowerAscii(std::string_view sv) {
  std::string out(sv);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

}  // namespace

CacheManager::CacheManager(std::size_t max_entries, std::size_t max_bytes) noexcept
    : max_entries_(max_entries), max_bytes_(max_bytes) {}

void CacheManager::Configure(std::size_t max_entries, std::size_t max_bytes) {
  max_entries_ = max_entries;
  max_bytes_ = max_bytes;
  EvictIfNeeded();
}

std::optional<std::vector<std::uint8_t>> CacheManager::Get(const std::string& key) {
  auto it = map_.find(key);
  if (it == map_.end()) {
    ++misses_;
    return std::nullopt;
  }
  ++hits_;
  lru_.splice(lru_.begin(), lru_, it->second);
  return it->second->second;
}

void CacheManager::Put(const std::string& key, std::vector<std::uint8_t> payload) {
  if (max_entries_ == 0 || payload.size() > max_bytes_) {
    return;
  }
  auto it = map_.find(key);
  if (it != map_.end()) {
    current_bytes_ -= it->second->second.size();
    it->second->second = std::move(payload);
    current_bytes_ += it->second->second.size();
    lru_.splice(lru_.begin(), lru_, it->second);
    EvictIfNeeded();
    return;
  }
  current_bytes_ += payload.size();
  lru_.emplace_front(key, std::move(payload));
  map_[key] = lru_.begin();
  EvictIfNeeded();
}

void CacheManager::Invalidate(const std::string& key) {
  auto it = map_.find(key);
  if (it != map_.end()) {
    current_bytes_ -= it->second->second.size();
    lru_.erase(it->second);
    map_.erase(it);
  }
}

void CacheManager::Clear() noexcept {
  lru_.clear();
  map_.clear();
  current_bytes_ = 0;
}

std::size_t CacheManager::size() const noexcept { return map_.size(); }

void CacheManager::EvictIfNeeded() {
  while ((map_.size() > max_entries_ || current_bytes_ > max_bytes_) && !lru_.empty()) {
    const auto& back = lru_.back();
    current_bytes_ -= back.second.size();
    map_.erase(back.first);
    lru_.pop_back();
  }
}

core::Status IndexManager::LoadIndices(const std::filesystem::path& db_root) {
  std::unique_lock lock(mutex_);
  entries_.clear();
  by_id_.clear();
  by_domain_.clear();
  by_domain_subkey_.clear();
  by_rel_path_.clear();

  const auto global_idx_path = db_root / "INDEX" / "global_word_index.hbin";
  auto blocks = HbinDatabaseReader::ReadAllBlocks(global_idx_path);
  if (!blocks.ok()) {
    return blocks.status;
  }
  entries_.reserve(blocks.value.size());
  for (const auto& blk : blocks.value) {
    auto dec = HbinDatabaseCodec::DecodeIndexEntry(blk);
    if (!dec.ok()) {
      return dec.status;
    }
    const std::size_t idx = entries_.size();
    by_id_.emplace(dec.value.record_id, idx);
    by_domain_[dec.value.domain].push_back(idx);
    by_domain_subkey_[dec.value.domain + "\x1F" + LowerAscii(dec.value.sub_key)].push_back(idx);
    by_rel_path_[dec.value.relative_path].push_back(idx);
    entries_.push_back(std::move(dec.value));
  }
  return core::Status::Ok();
}

std::optional<DbIndexEntry> IndexManager::FindById(const std::string& record_id) const {
  std::shared_lock lock(mutex_);
  auto it = by_id_.find(record_id);
  if (it == by_id_.end()) return std::nullopt;
  return entries_[it->second];
}

std::vector<DbIndexEntry> IndexManager::FindByDomain(const std::string& domain) const {
  std::shared_lock lock(mutex_);
  auto it = by_domain_.find(domain);
  if (it == by_domain_.end()) return {};
  std::vector<DbIndexEntry> out;
  out.reserve(it->second.size());
  for (std::size_t idx : it->second) {
    out.push_back(entries_[idx]);
  }
  return out;
}

std::vector<DbIndexEntry> IndexManager::FindBySubKey(const std::string& domain,
                                                     const std::string& sub_key) const {
  std::shared_lock lock(mutex_);
  const std::string key = domain + "\x1F" + LowerAscii(sub_key);
  auto it = by_domain_subkey_.find(key);
  if (it == by_domain_subkey_.end()) return {};
  std::vector<DbIndexEntry> out;
  out.reserve(it->second.size());
  for (std::size_t idx : it->second) {
    out.push_back(entries_[idx]);
  }
  return out;
}

std::vector<DbIndexEntry> IndexManager::FindByRelativePath(const std::string& rel_path) const {
  std::shared_lock lock(mutex_);
  auto it = by_rel_path_.find(rel_path);
  if (it == by_rel_path_.end()) return {};
  std::vector<DbIndexEntry> out;
  out.reserve(it->second.size());
  for (std::size_t idx : it->second) {
    out.push_back(entries_[idx]);
  }
  return out;
}

std::uint32_t IndexManager::TotalEntries() const noexcept {
  std::shared_lock lock(mutex_);
  return static_cast<std::uint32_t>(entries_.size());
}

std::uint64_t IndexManager::EstimatedMemoryBytes() const noexcept {
  std::shared_lock lock(mutex_);
  std::uint64_t total = entries_.size() * 96ULL;
  for (const auto& e : entries_) {
    total += e.record_id.size() + e.domain.size() + e.sub_key.size() + e.language.size() +
             e.relative_path.size();
  }
  return total;
}

core::Status IntegrityManager::LoadAndVerify(const std::filesystem::path& db_root) {
  verified_ = false;
  entries_.clear();

  const auto int_path = db_root / "CORE" / "database_integrity.hbin";
  auto blocks = HbinDatabaseReader::ReadAllBlocks(int_path);
  if (!blocks.ok()) {
    return blocks.status;
  }
  entries_.reserve(blocks.value.size());
  for (const auto& blk : blocks.value) {
    auto dec = HbinDatabaseCodec::DecodeIntegrityEntry(blk);
    if (!dec.ok()) {
      return dec.status;
    }
    const auto& e = dec.value;
    if (e.relative_path.empty() || e.relative_path.find("..") != std::string::npos) {
      return core::Status::Error(core::ErrorCode::InvalidArgument, "Invalid integrity path");
    }
    const auto full = db_root / e.relative_path;
    std::ifstream in(full, std::ios::binary);
    if (!in.is_open()) {
      return core::Status::Error(core::ErrorCode::IntegrityFailed,
                                 "Missing DB file: " + e.relative_path);
    }
    in.seekg(0, std::ios::end);
    const auto size = static_cast<std::uint64_t>(in.tellg());
    in.seekg(0, std::ios::beg);
    if (size != e.file_size) {
      return core::Status::Error(core::ErrorCode::IntegrityFailed,
                                 "File size mismatch: " + e.relative_path);
    }
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(size));
    if (!in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()))) {
      return core::Status::Error(core::ErrorCode::IoError, "Read error: " + e.relative_path);
    }
    auto hdr = hbin::ParseFileHeader(buf);
    if (!hdr.ok()) {
      return hdr.status;
    }
    if (hdr.value.record_count != e.record_count || hdr.value.header_crc32 != e.header_crc32 ||
        hdr.value.payload_crc32 != e.payload_crc32) {
      return core::Status::Error(core::ErrorCode::IntegrityFailed,
                                 "HBIN header mismatch: " + e.relative_path);
    }
    const auto payload = std::span<const std::uint8_t>(buf).subspan(hbin::kFileHeaderSize);
    if (hbin::ComputeCrc32(payload) != e.payload_crc32 ||
        hbin::ComputeSha256(buf) != e.sha256_digest) {
      return core::Status::Error(core::ErrorCode::IntegrityFailed,
                                 "SHA-256 / CRC32 mismatch: " + e.relative_path);
    }
    entries_.push_back(e);
  }
  verified_ = true;
  return core::Status::Ok();
}

TransactionManager::TransactionManager(std::filesystem::path wal_path)
    : wal_path_(std::move(wal_path)) {}

core::Status TransactionManager::AppendWalLine(const std::string& line) {
  std::error_code ec;
  std::filesystem::create_directories(wal_path_.parent_path(), ec);
  std::ofstream out(wal_path_, std::ios::app);
  if (!out.is_open()) {
    return core::Status::Error(core::ErrorCode::IoError, "Cannot open WAL: " + wal_path_.string());
  }
  out << line << "\n";
  out.flush();
  return out.good() ? core::Status::Ok()
                    : core::Status::Error(core::ErrorCode::IoError, "WAL write error");
}

core::Status TransactionManager::Begin(const std::string& tx_id,
                                       const std::string& target_rel_path) {
  return AppendWalLine("BEGIN|" + tx_id + "|" + target_rel_path);
}

core::Status TransactionManager::Commit(const std::string& tx_id) {
  return AppendWalLine("COMMIT|" + tx_id);
}

core::Status TransactionManager::Rollback(const std::string& tx_id) {
  return AppendWalLine("ROLLBACK|" + tx_id);
}

core::Result<std::uint32_t> TransactionManager::RecoverPending() {
  if (!std::filesystem::exists(wal_path_)) {
    return core::Result<std::uint32_t>::Ok(0);
  }
  std::ifstream in(wal_path_);
  if (!in.is_open()) {
    return core::Result<std::uint32_t>::Error(core::ErrorCode::IoError, "Cannot read WAL");
  }
  std::unordered_set<std::string> pending;
  std::string line;
  while (std::getline(in, line)) {
    if (line.rfind("BEGIN|", 0) == 0) {
      const auto first = line.find('|');
      const auto second = line.find('|', first + 1);
      if (second != std::string::npos) {
        pending.insert(line.substr(first + 1, second - first - 1));
      }
    } else if (line.rfind("COMMIT|", 0) == 0 || line.rfind("ROLLBACK|", 0) == 0) {
      const auto first = line.find('|');
      if (first != std::string::npos) {
        pending.erase(line.substr(first + 1));
      }
    }
  }
  for (const auto& tx_id : pending) {
    (void)Rollback(tx_id);
  }
  return core::Result<std::uint32_t>::Ok(static_cast<std::uint32_t>(pending.size()));
}

core::Status SchemaMigrationManager::ValidateSchemaCompatibility(
    const std::filesystem::path& db_root, std::uint16_t expected_major) const {
  const auto ver_path = db_root / "SYSTEM" / "schema_version.hbin";
  auto blocks = HbinDatabaseReader::ReadAllBlocks(ver_path);
  if (!blocks.ok() || blocks.value.empty()) {
    return blocks.ok() ? core::Status::Error(core::ErrorCode::StorageCorruption,
                                             "Empty schema_version.hbin")
                       : blocks.status;
  }
  auto ver = HbinDatabaseCodec::DecodeVersionInfo(blocks.value[0]);
  if (!ver.ok()) return ver.status;
  if (ver.value.hbin_schema_major != expected_major) {
    return core::Status::Error(core::ErrorCode::SchemaIncompatible,
                               "Incompatible database schema major version");
  }
  return core::Status::Ok();
}

core::Result<std::vector<std::uint8_t>> SchemaMigrationManager::MigrateBlockV1ToV1(
    std::span<const std::uint8_t> block_bytes) const {
  auto hdr = hbin::ParseBlockHeader(block_bytes);
  if (!hdr.ok()) {
    return core::Result<std::vector<std::uint8_t>>::Error(hdr.status.code, hdr.status.message);
  }
  return core::Result<std::vector<std::uint8_t>>::Ok(
      std::vector<std::uint8_t>(block_bytes.begin(), block_bytes.end()));
}

core::Result<std::vector<std::uint8_t>> SchemaMigrationManager::MigrateLexicalBlockV1ToV2(
    std::span<const std::uint8_t> block_bytes) const {
  auto hdr = hbin::ParseBlockHeader(block_bytes);
  if (!hdr.ok()) {
    return core::Result<std::vector<std::uint8_t>>::Error(hdr.status.code, hdr.status.message);
  }
  if (hdr.value.block_type != static_cast<std::uint16_t>(DbBlockType::LexicalEntry)) {
    return core::Result<std::vector<std::uint8_t>>::Error(core::ErrorCode::InvalidArgument,
                                                          "Block is not a LexicalEntry");
  }
  if (hdr.value.block_version == hbin::kBlockVersionV2) {
    return core::Result<std::vector<std::uint8_t>>::Ok(
        std::vector<std::uint8_t>(block_bytes.begin(), block_bytes.end()));
  }
  auto dec = HbinDatabaseCodec::DecodeLexical(block_bytes);
  if (!dec.ok()) {
    return core::Result<std::vector<std::uint8_t>>::Error(dec.status.code, dec.status.message);
  }
  dec.value.schema_version = hbin::kBlockVersionV2;
  return HbinDatabaseCodec::EncodeLexical(dec.value);
}

core::Result<std::vector<std::uint8_t>> SchemaMigrationManager::MigrateMorphologyBlockV1ToV2(
    std::span<const std::uint8_t> block_bytes) const {
  auto hdr = hbin::ParseBlockHeader(block_bytes);
  if (!hdr.ok()) {
    return core::Result<std::vector<std::uint8_t>>::Error(hdr.status.code, hdr.status.message);
  }
  if (hdr.value.block_type != static_cast<std::uint16_t>(DbBlockType::MorphemeEntry)) {
    return core::Result<std::vector<std::uint8_t>>::Error(core::ErrorCode::InvalidArgument,
                                                          "Block is not a MorphemeEntry");
  }
  if (hdr.value.block_version == hbin::kBlockVersionV2) {
    return core::Result<std::vector<std::uint8_t>>::Ok(
        std::vector<std::uint8_t>(block_bytes.begin(), block_bytes.end()));
  }
  auto dec = HbinDatabaseCodec::DecodeMorphology(block_bytes);
  if (!dec.ok()) {
    return core::Result<std::vector<std::uint8_t>>::Error(dec.status.code, dec.status.message);
  }
  dec.value.schema_version = hbin::kBlockVersionV2;
  return HbinDatabaseCodec::EncodeMorphology(dec.value);
}

core::Result<std::vector<std::uint8_t>> SchemaMigrationManager::MigrateGrammarBlockV1ToV2(
    std::span<const std::uint8_t> block_bytes) const {
  auto hdr = hbin::ParseBlockHeader(block_bytes);
  if (!hdr.ok()) {
    return core::Result<std::vector<std::uint8_t>>::Error(hdr.status.code, hdr.status.message);
  }
  if (hdr.value.block_type != static_cast<std::uint16_t>(DbBlockType::GrammarRuleEntry)) {
    return core::Result<std::vector<std::uint8_t>>::Error(core::ErrorCode::InvalidArgument,
                                                          "Block is not a GrammarRuleEntry");
  }
  if (hdr.value.block_version == hbin::kBlockVersionV2) {
    return core::Result<std::vector<std::uint8_t>>::Ok(
        std::vector<std::uint8_t>(block_bytes.begin(), block_bytes.end()));
  }
  auto dec = HbinDatabaseCodec::DecodeGrammar(block_bytes);
  if (!dec.ok()) {
    return core::Result<std::vector<std::uint8_t>>::Error(dec.status.code, dec.status.message);
  }
  dec.value.schema_version = hbin::kBlockVersionV2;
  return HbinDatabaseCodec::EncodeGrammar(dec.value);
}

core::Result<std::vector<std::uint8_t>> SchemaMigrationManager::MigrateSentencePatternBlockV1ToV2(
    std::span<const std::uint8_t> block_bytes) const {
  auto hdr = hbin::ParseBlockHeader(block_bytes);
  if (!hdr.ok()) {
    return core::Result<std::vector<std::uint8_t>>::Error(hdr.status.code, hdr.status.message);
  }
  if (hdr.value.block_type != static_cast<std::uint16_t>(DbBlockType::SentencePatternEntry)) {
    return core::Result<std::vector<std::uint8_t>>::Error(core::ErrorCode::InvalidArgument,
                                                          "Block is not a SentencePatternEntry");
  }
  if (hdr.value.block_version == hbin::kBlockVersionV2) {
    return core::Result<std::vector<std::uint8_t>>::Ok(
        std::vector<std::uint8_t>(block_bytes.begin(), block_bytes.end()));
  }
  auto dec = HbinDatabaseCodec::DecodeSentencePattern(block_bytes);
  if (!dec.ok()) {
    return core::Result<std::vector<std::uint8_t>>::Error(dec.status.code, dec.status.message);
  }
  dec.value.schema_version = hbin::kBlockVersionV2;
  return HbinDatabaseCodec::EncodeSentencePattern(dec.value);
}

DatabaseManager::DatabaseManager(std::size_t cache_entries, std::size_t cache_bytes)
    : cache_(cache_entries, cache_bytes) {}

core::Status DatabaseManager::InitializeUnlocked(const std::filesystem::path& db_root) {
  initialized_ = false;
  cache_.Clear();
  disk_reads_ = 0;

  if (db_root.empty() || !std::filesystem::exists(db_root)) {
    return core::Status::Error(core::ErrorCode::NotFound,
                               "Database root missing: " + db_root.string());
  }
  db_root_ = db_root;
  tx_mgr_ = std::make_unique<TransactionManager>(db_root_ / "TRANSACTIONS" / "database.wal");
  auto rec = tx_mgr_->RecoverPending();
  if (!rec.ok()) return rec.status;

  if (auto st = migration_.ValidateSchemaCompatibility(db_root_, hbin::kSchemaMajor); !st.ok()) {
    return st;
  }

  auto ver_blocks = HbinDatabaseReader::ReadAllBlocks(db_root_ / "CORE" / "database_version.hbin");
  if (!ver_blocks.ok() || ver_blocks.value.empty()) {
    return ver_blocks.ok() ? core::Status::Error(core::ErrorCode::StorageCorruption,
                                                 "Empty database_version.hbin")
                           : ver_blocks.status;
  }
  auto ver = HbinDatabaseCodec::DecodeVersionInfo(ver_blocks.value[0]);
  if (!ver.ok()) return ver.status;
  version_info_ = std::move(ver.value);

  if (auto st = integrity_.LoadAndVerify(db_root_); !st.ok()) {
    return st;
  }
  if (auto st = index_.LoadIndices(db_root_); !st.ok()) {
    return st;
  }
  initialized_ = true;
  return core::Status::Ok();
}

core::Status DatabaseManager::Initialize(const std::filesystem::path& db_root) {
  std::unique_lock lock(mutex_);
  return InitializeUnlocked(db_root);
}

core::Status DatabaseManager::Reload() {
  std::unique_lock lock(mutex_);
  if (db_root_.empty()) {
    return core::Status::Error(core::ErrorCode::InvalidArgument, "Database root not set");
  }
  const auto root_copy = db_root_;
  return InitializeUnlocked(root_copy);
}

bool DatabaseManager::IsInitialized() const noexcept {
  std::shared_lock lock(mutex_);
  return initialized_;
}

core::Result<std::vector<std::uint8_t>> DatabaseManager::LoadRecordBlock(
    const std::string& record_id) {
  std::unique_lock lock(mutex_);
  if (!initialized_) {
    return core::Result<std::vector<std::uint8_t>>::Error(core::ErrorCode::ServiceRestricted,
                                                          "DatabaseManager not initialized");
  }
  if (auto cached = cache_.Get(record_id); cached.has_value()) {
    return core::Result<std::vector<std::uint8_t>>::Ok(std::move(*cached));
  }
  auto idx = index_.FindById(record_id);
  if (!idx.has_value()) {
    return core::Result<std::vector<std::uint8_t>>::Error(core::ErrorCode::NotFound,
                                                          "Record ID not indexed: " + record_id);
  }
  auto blk = HbinDatabaseReader::ReadBlockAt(db_root_ / idx->relative_path, idx->block_offset,
                                             idx->block_total_size);
  if (!blk.ok()) return blk;
  ++disk_reads_;
  cache_.Put(record_id, blk.value);
  return blk;
}

std::vector<DbIndexEntry> DatabaseManager::QueryDomain(const std::string& domain) const {
  return index_.FindByDomain(domain);
}

std::vector<DbIndexEntry> DatabaseManager::QuerySubKey(const std::string& domain,
                                                       const std::string& sub_key) const {
  return index_.FindBySubKey(domain, sub_key);
}

std::vector<DbIndexEntry> DatabaseManager::QueryFile(const std::string& rel_path) const {
  return index_.FindByRelativePath(rel_path);
}

void DatabaseManager::ConfigureCache(std::size_t max_entries, std::size_t max_bytes) {
  std::unique_lock lock(mutex_);
  cache_.Configure(max_entries, max_bytes);
}

DbStats DatabaseManager::GetStats() const {
  std::shared_lock lock(mutex_);
  return DbStats{
      .initialized = initialized_,
      .integrity_verified = integrity_.IsVerified(),
      .total_files = static_cast<std::uint32_t>(integrity_.VerifiedFileCount()),
      .total_indexed_records = index_.TotalEntries(),
      .cache_entries = static_cast<std::uint32_t>(cache_.size()),
      .cache_capacity = static_cast<std::uint32_t>(cache_.capacity()),
      .cache_hits = cache_.hits(),
      .cache_misses = cache_.misses(),
      .disk_block_reads = disk_reads_,
      .estimated_ram_bytes = static_cast<std::uint64_t>(cache_.current_bytes()) +
                             index_.EstimatedMemoryBytes(),
      .db_version = version_info_.db_version,
  };
}

}  // namespace friday::database
