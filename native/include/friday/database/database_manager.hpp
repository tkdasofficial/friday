#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <list>
#include <memory>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "friday/core/status.hpp"
#include "friday/database/db_types.hpp"

namespace friday::database {

// Bounded LRU cache holding serialized block bytes or decoded records within a strict RAM budget.
class CacheManager {
 public:
  explicit CacheManager(std::size_t max_entries = 128, std::size_t max_bytes = 512 * 1024) noexcept;

  void Configure(std::size_t max_entries, std::size_t max_bytes);
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> Get(const std::string& key);
  void Put(const std::string& key, std::vector<std::uint8_t> payload);
  void Invalidate(const std::string& key);
  void Clear() noexcept;

  [[nodiscard]] std::size_t size() const noexcept;
  [[nodiscard]] std::size_t capacity() const noexcept { return max_entries_; }
  [[nodiscard]] std::size_t current_bytes() const noexcept { return current_bytes_; }
  [[nodiscard]] std::uint64_t hits() const noexcept { return hits_; }
  [[nodiscard]] std::uint64_t misses() const noexcept { return misses_; }

 private:
  void EvictIfNeeded();

  using Item = std::pair<std::string, std::vector<std::uint8_t>>;
  std::size_t max_entries_;
  std::size_t max_bytes_;
  std::size_t current_bytes_{0};
  std::list<Item> lru_;
  std::unordered_map<std::string, std::list<Item>::iterator> map_;
  std::uint64_t hits_{0};
  std::uint64_t misses_{0};
};

class IndexManager {
 public:
  [[nodiscard]] core::Status LoadIndices(const std::filesystem::path& db_root);
  [[nodiscard]] std::optional<DbIndexEntry> FindById(const std::string& record_id) const;
  [[nodiscard]] std::vector<DbIndexEntry> FindByDomain(const std::string& domain) const;
  [[nodiscard]] std::vector<DbIndexEntry> FindBySubKey(const std::string& domain,
                                                       const std::string& sub_key) const;
  [[nodiscard]] std::vector<DbIndexEntry> FindByRelativePath(const std::string& rel_path) const;
  [[nodiscard]] std::uint32_t TotalEntries() const noexcept;
  [[nodiscard]] std::uint64_t EstimatedMemoryBytes() const noexcept;

 private:
  mutable std::shared_mutex mutex_;
  std::vector<DbIndexEntry> entries_;
  std::unordered_map<std::string, std::size_t> by_id_;
  std::unordered_map<std::string, std::vector<std::size_t>> by_domain_;
  std::unordered_map<std::string, std::vector<std::size_t>> by_domain_subkey_;
  std::unordered_map<std::string, std::vector<std::size_t>> by_rel_path_;
};

class IntegrityManager {
 public:
  [[nodiscard]] core::Status LoadAndVerify(const std::filesystem::path& db_root);
  [[nodiscard]] bool IsVerified() const noexcept { return verified_; }
  [[nodiscard]] std::size_t VerifiedFileCount() const noexcept { return entries_.size(); }

 private:
  std::vector<DbIntegrityEntry> entries_;
  bool verified_{false};
};

class TransactionManager {
 public:
  explicit TransactionManager(std::filesystem::path wal_path);

  [[nodiscard]] core::Status Begin(const std::string& tx_id, const std::string& target_rel_path);
  [[nodiscard]] core::Status Commit(const std::string& tx_id);
  [[nodiscard]] core::Status Rollback(const std::string& tx_id);
  [[nodiscard]] core::Result<std::uint32_t> RecoverPending();

 private:
  [[nodiscard]] core::Status AppendWalLine(const std::string& line);
  std::filesystem::path wal_path_;
};

class SchemaMigrationManager {
 public:
  [[nodiscard]] core::Status ValidateSchemaCompatibility(const std::filesystem::path& db_root,
                                                         std::uint16_t expected_major) const;
  [[nodiscard]] core::Result<std::vector<std::uint8_t>> MigrateBlockV1ToV1(
      std::span<const std::uint8_t> block_bytes) const;
  [[nodiscard]] core::Result<std::vector<std::uint8_t>> MigrateLexicalBlockV1ToV2(
      std::span<const std::uint8_t> block_bytes) const;
  [[nodiscard]] core::Result<std::vector<std::uint8_t>> MigrateMorphologyBlockV1ToV2(
      std::span<const std::uint8_t> block_bytes) const;
  [[nodiscard]] core::Result<std::vector<std::uint8_t>> MigrateGrammarBlockV1ToV2(
      std::span<const std::uint8_t> block_bytes) const;
  [[nodiscard]] core::Result<std::vector<std::uint8_t>> MigrateSentencePatternBlockV1ToV2(
      std::span<const std::uint8_t> block_bytes) const;
};

class DatabaseManager {
 public:
  explicit DatabaseManager(std::size_t cache_entries = 128,
                           std::size_t cache_bytes = 512 * 1024);

  [[nodiscard]] core::Status Initialize(const std::filesystem::path& db_root);
  [[nodiscard]] core::Status Reload();
  void ConfigureCache(std::size_t max_entries, std::size_t max_bytes);
  [[nodiscard]] bool IsInitialized() const noexcept;
  [[nodiscard]] core::Result<std::vector<std::uint8_t>> LoadRecordBlock(const std::string& record_id);
  [[nodiscard]] std::vector<DbIndexEntry> QueryDomain(const std::string& domain) const;
  [[nodiscard]] std::vector<DbIndexEntry> QuerySubKey(const std::string& domain,
                                                      const std::string& sub_key) const;
  [[nodiscard]] std::vector<DbIndexEntry> QueryFile(const std::string& rel_path) const;

  [[nodiscard]] DbStats GetStats() const;
  [[nodiscard]] const std::filesystem::path& root() const noexcept { return db_root_; }
  [[nodiscard]] IndexManager& index_manager() noexcept { return index_; }
  [[nodiscard]] TransactionManager* transaction_manager() noexcept { return tx_mgr_.get(); }
  [[nodiscard]] SchemaMigrationManager& migration_manager() noexcept { return migration_; }

 private:
  core::Status InitializeUnlocked(const std::filesystem::path& db_root);

  std::filesystem::path db_root_;
  bool initialized_{false};
  DbVersionInfo version_info_{};
  IndexManager index_;
  CacheManager cache_;
  IntegrityManager integrity_;
  SchemaMigrationManager migration_;
  std::unique_ptr<TransactionManager> tx_mgr_;
  mutable std::shared_mutex mutex_;
  std::uint64_t disk_reads_{0};
};

}  // namespace friday::database
