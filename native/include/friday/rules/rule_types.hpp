#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace friday::rules {

enum class SeverityTier : std::uint8_t {
  Low = 0,
  Medium = 1,
  High = 2,
  Critical = 3,
};

enum class DirectiveMode : std::uint8_t {
  MustDo = 1,
  MustNotDo = 2,
  MustSupport = 3,
};

enum class ConflictPolicy : std::uint8_t {
  DenyOverridesAllow = 0,
  HigherPriorityWins = 1,
  FailClosed = 2,
};

enum EnforcementStage : std::uint32_t {
  kStageInputProcessing = 1U << 0U,
  kStageReasoning = 1U << 1U,
  kStageResponseGeneration = 1U << 2U,
  kStageOutputValidation = 1U << 3U,
  kStageVoicePipeline = 1U << 4U,
  kStageMemoryAccess = 1U << 5U,
  kStageSystemLifecycle = 1U << 6U,
};

struct RuleRecord {
  std::string rule_id;
  std::string category;
  std::string rule_name;
  std::uint16_t priority{0};
  SeverityTier severity{SeverityTier::Low};
  DirectiveMode directive_mode{DirectiveMode::MustDo};
  std::string description;
  std::string requirement;
  std::string applicable_module;
  std::uint32_t version_packed{0};
  std::string version_str;
  bool enabled{true};
  std::uint32_t stage_mask{0};
  ConflictPolicy conflict_policy{ConflictPolicy::DenyOverridesAllow};
};

struct ManifestEntry {
  std::string relative_path;
  std::string category;
  std::uint16_t file_type{0};
  std::uint16_t flags{0};
  std::uint32_t rule_count{0};
  std::uint32_t min_priority{0};
  std::uint32_t max_priority{0};
  std::uint32_t schema_version_packed{0};
  std::string ruleset_version;
};

struct IndexEntry {
  std::string rule_id;
  std::string category;
  std::string relative_path;
  std::string applicable_module;
  std::uint64_t block_offset{0};
  std::uint32_t block_total_size{0};
  std::uint16_t priority{0};
  SeverityTier severity{SeverityTier::Low};
  DirectiveMode directive_mode{DirectiveMode::MustDo};
  bool enabled{true};
  std::uint32_t stage_mask{0};
};

struct VersionEntry {
  std::string registry_id;
  std::string ruleset_version;
  std::uint32_t ruleset_version_packed{0};
  std::uint16_t hbin_schema_major{0};
  std::uint16_t hbin_schema_minor{0};
  std::uint32_t min_runtime_version_packed{0};
  std::uint32_t total_modules{0};
  std::uint32_t total_rules{0};
  std::string created_date;
  std::string release_notes;
};

struct IntegrityEntry {
  std::string relative_path;
  std::uint64_t file_size{0};
  std::uint32_t record_count{0};
  std::uint32_t header_crc32{0};
  std::uint32_t payload_crc32{0};
  std::array<std::uint8_t, 32> sha256_digest{};
};

struct EnforcementContext {
  EnforcementStage stage{kStageInputProcessing};
  std::string target_module;
  std::string text;
  std::string user_language{"en"};
  std::string detected_language{"en"};
  bool mic_enabled{false};
  bool assistant_enabled{false};
  bool is_tts_playback_active{false};
  bool is_echo_detected{false};
  bool is_untrusted_external{false};
  bool is_memory_record{false};
  bool has_explicit_authorization{false};
  bool request_camera{false};
  bool request_network{false};
  bool request_uncertain_claim{false};
  float stt_confidence{1.0F};
  std::string previous_response;
  std::string session_id{"default"};
};

struct EnforcementDecision {
  bool allowed{true};
  bool requires_clarification{false};
  bool requires_refusal{false};
  bool suppress_audio{false};
  bool cancel_tts{false};
  std::vector<std::string> triggered_rule_ids;
  std::string winning_rule_id;
  std::string reason;
  std::string safe_response_override;
};

struct RegistryStats {
  bool initialized{false};
  bool integrity_verified{false};
  bool critical_rules_loaded{false};
  std::uint32_t total_indexed_rules{0};
  std::uint32_t total_modules{0};
  std::uint32_t cached_rules_count{0};
  std::uint32_t cache_capacity{0};
  std::uint64_t cache_hits{0};
  std::uint64_t cache_misses{0};
  std::uint64_t disk_block_reads{0};
  std::string ruleset_version;
};

}  // namespace friday::rules
