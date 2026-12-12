#pragma once

#include <filesystem>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <vector>

#include "friday/ai_engine/llm_engine.hpp"
#include "friday/audio/audio_pipeline.hpp"
#include "friday/core/status.hpp"
#include "friday/database/database_manager.hpp"
#include "friday/language/language_engine.hpp"
#include "friday/language/language_pipeline.hpp"
#include "friday/memory/memory_engine.hpp"
#include "friday/rules/rule_enforcer.hpp"
#include "friday/rules/rules_manager.hpp"

namespace friday::core {

struct RuntimeSnapshot {
  AssistantState state{AssistantState::Disabled};
  bool rules_ready{false};
  bool integrity_verified{false};
  std::uint32_t total_rules{0};
  std::uint32_t cached_rules{0};
  std::string ruleset_version;
  bool db_ready{false};
  bool db_integrity_verified{false};
  std::uint32_t db_indexed_records{0};
  std::uint32_t db_cache_entries{0};
  std::uint32_t db_cache_capacity{0};
  std::uint64_t db_ram_bytes{0};
  std::string db_version;
  std::string last_error_code{"OK"};
  std::string last_error_message;
  std::uint64_t frames_processed{0};
  std::uint64_t dropped_frames{0};
  bool vad_speech_active{false};
  bool tts_active{false};
  std::string last_rule_checked;
};

// Single RuntimeCoordinator managing FRIDAY's state machine and native modules.
class RuntimeCoordinator {
 public:
  RuntimeCoordinator();

  [[nodiscard]] Status Initialize(const std::filesystem::path& rules_root,
                                  const std::filesystem::path& db_root = {});
  [[nodiscard]] Status Start(bool mic_permission_granted, bool fgs_eligible);
  [[nodiscard]] Status Stop();
  void SetPausedRestricted(const std::string& reason);

  [[nodiscard]] Status PushAudioFrame(std::span<const std::int16_t> pcm,
                                      const audio::AudioFrameMetadata& meta);
  [[nodiscard]] Status SetPlaybackReference(std::span<const std::int16_t> ref_pcm, bool tts_active);
  [[nodiscard]] Status CancelSpeech();

  // Processes a finalized utterance through RulesManager + LanguageUnderstandingPipeline +
  // MemoryEngine + LlmEngine.
  [[nodiscard]] Result<ai_engine::GenerationResult> ProcessUtterance(
      const std::string& utterance,
      const std::string& session_id = "default",
      float stt_confidence = 1.0F,
      bool is_untrusted_external = false);

  [[nodiscard]] Result<language::StructuredLanguageRepresentation> AnalyzeUtterance(
      const std::string& utterance,
      const std::vector<std::string>& prior_turns = {});

  [[nodiscard]] std::string InspectKnowledgeJson(const std::string& mode,
                                                 const std::string& query);

  [[nodiscard]] RuntimeSnapshot GetSnapshot() const;
  [[nodiscard]] rules::RulesManager& rules_manager() noexcept { return rules_manager_; }
  [[nodiscard]] rules::RuleEnforcer& rule_enforcer() noexcept { return rule_enforcer_; }
  [[nodiscard]] database::DatabaseManager& database_manager() noexcept { return db_manager_; }
  [[nodiscard]] language::LanguageUnderstandingPipeline* language_pipeline() noexcept {
    return lang_pipeline_.get();
  }

 private:
  mutable std::mutex mutex_;
  AssistantState state_{AssistantState::Disabled};
  std::string last_error_code_{"OK"};
  std::string last_error_message_{};
  std::string last_rule_checked_{};

  rules::RulesManager rules_manager_;
  rules::RuleEnforcer rule_enforcer_;
  database::DatabaseManager db_manager_;
  std::unique_ptr<language::LanguageUnderstandingPipeline> lang_pipeline_;
  audio::AudioPipeline audio_pipeline_;
  language::LanguageEngine language_engine_;
  memory::MemoryEngine memory_engine_;
  ai_engine::LlmEngine llm_engine_;
};

}  // namespace friday::core
