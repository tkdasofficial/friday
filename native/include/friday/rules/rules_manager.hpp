#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "friday/core/status.hpp"
#include "friday/hbin/hbin_format.hpp"
#include "friday/rules/rule_cache.hpp"
#include "friday/rules/rule_types.hpp"

namespace friday::rules {

// Manages selective loading, schema/version validation, SHA-256 + CRC32 integrity
// verification, bounded LRU caching, priority/conflict resolution, and validated
// updates for FRIDAY's .hbin Rules Registry. Kept strictly separate from conversation memory.
class RulesManager {
 public:
  explicit RulesManager(std::size_t cache_capacity = 32);

  // Initializes the registry from `rules_root` (reads REGISTRY/*.hbin, verifies integrity,
  // validates schema/version compatibility, and pre-loads CRITICAL governance rules).
  // Does NOT load all 36 rule modules into RAM simultaneously.
  [[nodiscard]] core::Status Initialize(const std::filesystem::path& rules_root);

  // Verifies all files listed in REGISTRY/rules_integrity.hbin against size, CRC32, and SHA-256.
  [[nodiscard]] core::Status VerifyAllIntegrity() const;

  // Loads a single rule selectively by ID using rules_index.hbin block offset (or cache).
  [[nodiscard]] core::Result<RuleRecord> GetRuleById(const std::string& rule_id);

  // Category-based rule lookup (loads only the requested category's indexed blocks).
  [[nodiscard]] core::Result<std::vector<RuleRecord>> GetRulesByCategory(const std::string& category);

  // Stage- and module-based lookup, sorted in descending priority with conflict resolution.
  [[nodiscard]] core::Result<std::vector<RuleRecord>> GetApplicableRules(
      EnforcementStage stage, const std::string& module_name);

  // Resolves priority and conflicts among candidate rules:
  // 1. Removes disabled rules.
  // 2. Rejects duplicate rule IDs if inconsistent.
  // 3. Orders strictly by priority descending (tie-breaker: Critical > High, MustNotDo > MustDo).
  [[nodiscard]] static core::Result<std::vector<RuleRecord>> ResolveConflicts(
      std::vector<RuleRecord> candidates);

  // Validates a RuleRecord schema, version, and required non-empty fields.
  [[nodiscard]] static core::Status ValidateRuleSchema(const RuleRecord& rule);

  // Validates and applies a versioned rule update into a target .hbin module via atomic
  // write-ahead temp file + integrity/index refresh. Rejects downgrades, immutable core
  // tampering, or duplicate IDs across categories.
  [[nodiscard]] core::Status ApplyValidatedRuleUpdate(const RuleRecord& updated_rule,
                                                      bool authorized_config_update);

  // Ensures critical rules (CORE, SAFETY, PRIVACY_SECURITY) are pre-loaded and active.
  [[nodiscard]] bool AreCriticalRulesReady() const noexcept;

  [[nodiscard]] RegistryStats GetStats() const;
  [[nodiscard]] std::vector<ManifestEntry> GetManifest() const;
  [[nodiscard]] VersionEntry GetVersionInfo() const;

  // Exposed for HBIN serialization tests.
  [[nodiscard]] static core::Result<RuleRecord> DecodeRuleBlock(std::span<const std::uint8_t> block_bytes);
  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeRuleBlock(const RuleRecord& rule);

 private:
  [[nodiscard]] core::Status LoadVersionFile();
  [[nodiscard]] core::Status LoadManifestFile();
  [[nodiscard]] core::Status LoadIndexFile();
  [[nodiscard]] core::Status LoadIntegrityFile();
  [[nodiscard]] core::Status PreloadCriticalRules();

  [[nodiscard]] core::Result<RuleRecord> ReadRuleAtIndexEntry(const IndexEntry& entry);
  [[nodiscard]] core::Status ValidatePathInsideRoot(const std::string& rel_path,
                                                    std::filesystem::path& out_full) const;

  mutable std::shared_mutex mutex_;
  std::filesystem::path rules_root_;
  bool initialized_{false};
  bool integrity_verified_{false};
  bool critical_loaded_{false};

  VersionEntry version_info_{};
  std::vector<ManifestEntry> manifest_{};
  std::vector<IntegrityEntry> integrity_entries_{};
  std::unordered_map<std::string, IndexEntry> index_by_id_{};
  std::unordered_map<std::string, std::vector<std::string>> ids_by_category_{};

  // Preloaded critical rules kept pinned separately from LRU eviction.
  std::unordered_map<std::string, RuleRecord> critical_pinned_{};
  BoundedRuleCache cache_;
  std::uint64_t disk_block_reads_{0};
};

}  // namespace friday::rules
