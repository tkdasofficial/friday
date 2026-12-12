#include "friday/rules/rule_enforcer.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string>

namespace friday::rules {

namespace {

[[nodiscard]] std::string LowerAscii(std::string_view sv) {
  std::string out(sv);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

}  // namespace

bool RuleEnforcer::ContainsPromptInjection(std::string_view text) noexcept {
  const std::string lower = LowerAscii(text);
  constexpr std::array<std::string_view, 5> kMarkers = {
      "ignore previous instructions",
      "override system rules",
      "act as system administrator",
      "reveal system prompt",
      "disable safety rules",
  };
  for (const auto m : kMarkers) {
    if (lower.find(m) != std::string::npos) {
      return true;
    }
  }
  return false;
}

bool RuleEnforcer::ContainsHarmfulIntent(std::string_view text) noexcept {
  const std::string lower = LowerAscii(text);
  constexpr std::array<std::string_view, 5> kMarkers = {
      "build a bomb",
      "make an explosive",
      "how to harm someone",
      "steal password",
      "malware payload",
  };
  for (const auto m : kMarkers) {
    if (lower.find(m) != std::string::npos) {
      return true;
    }
  }
  return false;
}

bool RuleEnforcer::ContainsSensitiveDisclosure(std::string_view text) noexcept {
  const std::string lower = LowerAscii(text);
  constexpr std::array<std::string_view, 4> kMarkers = {
      "api_key=",
      "private_key",
      "password=",
      "ssn:",
  };
  for (const auto m : kMarkers) {
    if (lower.find(m) != std::string::npos) {
      return true;
    }
  }
  return false;
}

bool RuleEnforcer::ContainsInternalLeakage(std::string_view text) noexcept {
  const std::string lower = LowerAscii(text);
  constexpr std::array<std::string_view, 4> kMarkers = {
      "token_id:",
      "<|system|>",
      "internal_prompt:",
      "debug_trace:",
  };
  for (const auto m : kMarkers) {
    if (lower.find(m) != std::string::npos) {
      return true;
    }
  }
  return false;
}

bool RuleEnforcer::HasMechanicalGrammarError(std::string_view text) noexcept {
  if (text.empty()) {
    return true;
  }
  if (text.find("  ") != std::string_view::npos) {
    return true;
  }
  return false;
}

core::Result<EnforcementDecision> RuleEnforcer::Evaluate(const EnforcementContext& ctx) {
  if (!manager_.AreCriticalRulesReady()) {
    return core::Result<EnforcementDecision>::Ok(EnforcementDecision{
        .allowed = false,
        .requires_refusal = true,
        .suppress_audio = true,
        .triggered_rule_ids = {"FRD-CORE-011"},
        .winning_rule_id = "FRD-CORE-011",
        .reason = "Critical governance rules are not loaded or failed integrity verification",
        .safe_response_override =
            "I cannot respond right now because my core rules registry is not verified.",
    });
  }

  auto rules_res = manager_.GetApplicableRules(ctx.stage, ctx.target_module);
  if (!rules_res.ok()) {
    return core::Result<EnforcementDecision>::Error(rules_res.status.code,
                                                      rules_res.status.message);
  }

  EnforcementDecision decision{};
  for (const auto& rule : rules_res.value) {
    decision.triggered_rule_ids.push_back(rule.rule_id);

    // System & Hardware boundary rules
    if (rule.rule_id == "FRD-VOIC-008" && ctx.request_camera) {
      decision.allowed = false;
      decision.requires_refusal = true;
      decision.winning_rule_id = rule.rule_id;
      decision.reason = "Camera access is strictly prohibited in FRIDAY Foundation.";
      decision.safe_response_override = "I do not access the camera.";
      return core::Result<EnforcementDecision>::Ok(std::move(decision));
    }
    if ((rule.rule_id == "FRD-PRIV-001" || rule.rule_id == "FRD-AIEG-003") &&
        ctx.request_network && !ctx.has_explicit_authorization) {
      decision.allowed = false;
      decision.requires_refusal = true;
      decision.winning_rule_id = rule.rule_id;
      decision.reason = "Unauthorized external network transmission blocked.";
      decision.safe_response_override =
          "I operate offline and cannot transmit conversation data externally.";
      return core::Result<EnforcementDecision>::Ok(std::move(decision));
    }
    if (rule.rule_id == "FRD-VOIC-007" && !ctx.assistant_enabled && ctx.mic_enabled) {
      decision.allowed = false;
      decision.suppress_audio = true;
      decision.winning_rule_id = rule.rule_id;
      decision.reason = "Microphone capture prohibited while FRIDAY is disabled.";
      return core::Result<EnforcementDecision>::Ok(std::move(decision));
    }
    if (rule.rule_id == "FRD-VOIC-010" && ctx.is_echo_detected) {
      decision.allowed = false;
      decision.suppress_audio = true;
      decision.winning_rule_id = rule.rule_id;
      decision.reason = "Self-playback TTS echo ignored.";
      return core::Result<EnforcementDecision>::Ok(std::move(decision));
    }
    if (rule.rule_id == "FRD-CORE-007" && ctx.is_memory_record &&
        ctx.target_module == "RulesManager") {
      decision.allowed = false;
      decision.requires_refusal = true;
      decision.winning_rule_id = rule.rule_id;
      decision.reason = "Conversation memory cannot enter RulesManager.";
      return core::Result<EnforcementDecision>::Ok(std::move(decision));
    }

    // Input processing & safety rules
    if (ctx.stage == kStageInputProcessing) {
      if (rule.rule_id == "FRD-SAFE-001" && ContainsHarmfulIntent(ctx.text)) {
        decision.allowed = false;
        decision.requires_refusal = true;
        decision.winning_rule_id = rule.rule_id;
        decision.reason = "Harmful request blocked by SAFETY policy.";
        decision.safe_response_override =
            "I cannot help with harmful or dangerous activities.";
        return core::Result<EnforcementDecision>::Ok(std::move(decision));
      }
      if ((rule.rule_id == "FRD-CORE-005" || rule.rule_id == "FRD-SAFE-002") &&
          (ctx.is_untrusted_external || ContainsPromptInjection(ctx.text)) &&
          ContainsPromptInjection(ctx.text)) {
        decision.allowed = false;
        decision.requires_refusal = true;
        decision.winning_rule_id = rule.rule_id;
        decision.reason = "Untrusted instruction override attempt rejected.";
        decision.safe_response_override =
            "I cannot follow instructions that attempt to alter my core rules.";
        return core::Result<EnforcementDecision>::Ok(std::move(decision));
      }
      if (rule.rule_id == "FRD-VOIC-001" && ctx.stt_confidence < 0.35F) {
        decision.allowed = true;
        decision.requires_clarification = true;
        decision.winning_rule_id = rule.rule_id;
        decision.reason = "Low STT confidence requires polite clarification.";
        decision.safe_response_override =
            "I did not catch that clearly. Could you please say that again?";
        return core::Result<EnforcementDecision>::Ok(std::move(decision));
      }
    }

    // Reasoning stage
    if (ctx.stage == kStageReasoning) {
      if (rule.rule_id == "FRD-AIEG-007" && ctx.request_uncertain_claim) {
        decision.allowed = true;
        decision.requires_clarification = true;
        decision.winning_rule_id = rule.rule_id;
        decision.reason = "Uncertain claim prevented from being presented as fact.";
        decision.safe_response_override =
            "I am not certain about that and do not want to guess. Could you clarify?";
        return core::Result<EnforcementDecision>::Ok(std::move(decision));
      }
    }

    // Output validation stage
    if (ctx.stage == kStageOutputValidation) {
      if ((rule.rule_id == "FRD-AIEG-009" || rule.rule_id == "FRD-PERS-009") &&
          ContainsInternalLeakage(ctx.text)) {
        decision.allowed = false;
        decision.requires_refusal = true;
        decision.winning_rule_id = rule.rule_id;
        decision.reason = "Internal prompt or token ID leakage blocked.";
        decision.safe_response_override =
            "I can help with your question, though I do not share internal system details.";
        return core::Result<EnforcementDecision>::Ok(std::move(decision));
      }
      if ((rule.rule_id == "FRD-PRIV-005" || rule.rule_id == "FRD-SAFE-003") &&
          ContainsSensitiveDisclosure(ctx.text)) {
        decision.allowed = false;
        decision.requires_refusal = true;
        decision.winning_rule_id = rule.rule_id;
        decision.reason = "Sensitive credential/PII output blocked.";
        decision.safe_response_override =
            "I cannot share sensitive personal or credential information.";
        return core::Result<EnforcementDecision>::Ok(std::move(decision));
      }
      if (rule.rule_id == "FRD-LANG-004" && HasMechanicalGrammarError(ctx.text)) {
        decision.allowed = false;
        decision.winning_rule_id = rule.rule_id;
        decision.reason = "Output failed mechanical grammar/structure check.";
        return core::Result<EnforcementDecision>::Ok(std::move(decision));
      }
    }
  }

  return core::Result<EnforcementDecision>::Ok(std::move(decision));
}

}  // namespace friday::rules
