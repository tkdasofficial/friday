#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "friday/core/status.hpp"
#include "friday/language/language_engine.hpp"
#include "friday/rules/rule_enforcer.hpp"

namespace friday::ai_engine {

struct GenerationRequest {
  std::string utterance;
  std::vector<std::string> context_turns;
  std::string previous_response;
  language::LanguageCode user_language{language::LanguageCode::English};
  float stt_confidence{1.0F};
  bool is_untrusted_external{false};
  std::uint32_t max_context_tokens{256};
};

struct GenerationResult {
  std::string response_text;
  language::LanguageCode response_language{language::LanguageCode::English};
  bool refused{false};
  bool clarification_asked{false};
  std::string enforcement_rule_id;
  std::string prosody_hint{"warm_neutral"};
};

// Custom offline C++23 response planner and bounded sampler scaffold (PRD 6.5, 7.2, 16.2).
// Does NOT wrap any external LLM or cloud API. Integrates RulesManager enforcement at
// input processing, reasoning, response generation, and output validation stages.
class LlmEngine {
 public:
  LlmEngine(rules::RuleEnforcer& enforcer, const language::LanguageEngine& lang_engine) noexcept;

  [[nodiscard]] core::Result<GenerationResult> GenerateResponse(const GenerationRequest& req);

 private:
  [[nodiscard]] static bool ContainsGreeting(std::string_view lower) noexcept;
  [[nodiscard]] static std::string ToAsciiLower(std::string_view input);

  rules::RuleEnforcer& enforcer_;
  const language::LanguageEngine& lang_engine_;
  std::uint64_t turn_counter_{0};
};

}  // namespace friday::ai_engine
