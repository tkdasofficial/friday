#pragma once

#include "friday/rules/rule_types.hpp"
#include "friday/rules/rules_manager.hpp"

namespace friday::rules {

// Evaluates RulesManager policies across all FRIDAY runtime stages:
// Input Processing, Reasoning, Response Generation, Output Validation,
// Voice Pipeline, Memory Access, and System Lifecycle.
class RuleEnforcer {
 public:
  explicit RuleEnforcer(RulesManager& manager) noexcept : manager_(manager) {}

  [[nodiscard]] core::Result<EnforcementDecision> Evaluate(const EnforcementContext& ctx);

 private:
  [[nodiscard]] static bool ContainsPromptInjection(std::string_view text) noexcept;
  [[nodiscard]] static bool ContainsHarmfulIntent(std::string_view text) noexcept;
  [[nodiscard]] static bool ContainsSensitiveDisclosure(std::string_view text) noexcept;
  [[nodiscard]] static bool ContainsInternalLeakage(std::string_view text) noexcept;
  [[nodiscard]] static bool HasMechanicalGrammarError(std::string_view text) noexcept;

  RulesManager& manager_;
};

}  // namespace friday::rules
