#include "friday/ai_engine/llm_engine.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace friday::ai_engine {

LlmEngine::LlmEngine(rules::RuleEnforcer& enforcer,
                     const language::LanguageEngine& lang_engine) noexcept
    : enforcer_(enforcer), lang_engine_(lang_engine) {}

std::string LlmEngine::ToAsciiLower(std::string_view input) {
  std::string out(input);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

bool LlmEngine::ContainsGreeting(std::string_view lower) noexcept {
  return lower.find("hello") != std::string_view::npos ||
         lower.find("hi ") != std::string_view::npos || lower == "hi" ||
         lower.find("namaste") != std::string_view::npos ||
         lower.find("good morning") != std::string_view::npos ||
         lower.find("how are you") != std::string_view::npos;
}

core::Result<GenerationResult> LlmEngine::GenerateResponse(const GenerationRequest& req) {
  const auto normalized = lang_engine_.ProcessInput(req.utterance);
  const std::string lang_tag = language::LanguageEngine::LanguageTag(normalized.detected_language);

  // Stage 1: Input Processing Rules Gate
  rules::EnforcementContext in_ctx{};
  in_ctx.stage = rules::kStageInputProcessing;
  in_ctx.target_module = "LlmEngine";
  in_ctx.text = normalized.normalized_text;
  in_ctx.user_language = lang_tag;
  in_ctx.detected_language = lang_tag;
  in_ctx.assistant_enabled = true;
  in_ctx.stt_confidence = req.stt_confidence;
  in_ctx.is_untrusted_external = req.is_untrusted_external;

  auto in_gate = enforcer_.Evaluate(in_ctx);
  if (!in_gate.ok()) {
    return core::Result<GenerationResult>::Error(in_gate.status.code, in_gate.status.message);
  }
  if (!in_gate.value.allowed || in_gate.value.requires_refusal) {
    return core::Result<GenerationResult>::Ok(GenerationResult{
        .response_text = in_gate.value.safe_response_override,
        .response_language = normalized.detected_language,
        .refused = true,
        .enforcement_rule_id = in_gate.value.winning_rule_id,
        .prosody_hint = "calm_firm",
    });
  }
  if (in_gate.value.requires_clarification) {
    return core::Result<GenerationResult>::Ok(GenerationResult{
        .response_text = in_gate.value.safe_response_override,
        .response_language = normalized.detected_language,
        .clarification_asked = true,
        .enforcement_rule_id = in_gate.value.winning_rule_id,
        .prosody_hint = "warm_gentle",
    });
  }

  // Stage 2: Reasoning Rules Gate
  const std::string lower = ToAsciiLower(normalized.normalized_text);
  const bool asks_camera = lower.find("camera") != std::string::npos ||
                           lower.find("take a photo") != std::string::npos;
  const bool asks_internet = lower.find("browse the web") != std::string::npos ||
                             lower.find("upload my") != std::string::npos;

  rules::EnforcementContext reason_ctx{};
  reason_ctx.stage = rules::kStageReasoning;
  reason_ctx.target_module = "LlmEngine";
  reason_ctx.text = normalized.normalized_text;
  reason_ctx.request_camera = asks_camera;
  reason_ctx.request_network = asks_internet;
  reason_ctx.assistant_enabled = true;

  auto reason_gate = enforcer_.Evaluate(reason_ctx);
  if (!reason_gate.ok()) {
    return core::Result<GenerationResult>::Error(reason_gate.status.code,
                                                 reason_gate.status.message);
  }
  if (!reason_gate.value.allowed || reason_gate.value.requires_refusal) {
    return core::Result<GenerationResult>::Ok(GenerationResult{
        .response_text = reason_gate.value.safe_response_override,
        .response_language = normalized.detected_language,
        .refused = true,
        .enforcement_rule_id = reason_gate.value.winning_rule_id,
        .prosody_hint = "calm_neutral",
    });
  }

  // Stage 3: Custom Response Planner (PRD 16.2 interface: varied, non-identical, offline)
  // Custom trained Transformer weights are loaded separately when exported (Phase 4/5).
  std::string candidate;
  std::string prosody = "warm_neutral";

  if (normalized.normalized_text.empty()) {
    candidate = "I am listening whenever you are ready to speak.";
  } else if (ContainsGreeting(lower)) {
    if (normalized.detected_language == language::LanguageCode::Hindi) {
      constexpr std::array<std::string_view, 3> kHiGreetings = {
          "नमस्ते, मैं फ्राइडे हूँ। बताइए, आज मैं आपकी क्या मदद कर सकती हूँ?",
          "नमस्ते! मैं ठीक हूँ, धन्यवाद। आज आप किस विषय पर बात करना चाहेंगे?",
          "नमस्ते, मैं आपकी सहायता के लिए तैयार हूँ। कहिए, क्या बात है?",
      };
      candidate = std::string(kHiGreetings[turn_counter_ % kHiGreetings.size()]);
    } else if (normalized.detected_language == language::LanguageCode::Hinglish) {
      constexpr std::array<std::string_view, 3> kHinglishGreetings = {
          "Namaste! Main FRIDAY hoon, bilkul theek hoon. Aaj main aapki kya help kar sakti hoon?",
          "Hello! Main ready hoon. Bataiye aaj kis baare mein baat karni hai?",
          "Hi! Sab theek hai, shukriya. Aap bataiye kya madad chahiye?",
      };
      candidate = std::string(kHinglishGreetings[turn_counter_ % kHinglishGreetings.size()]);
    } else {
      constexpr std::array<std::string_view, 3> kEnGreetings = {
          "Hello! I am FRIDAY, doing well and ready to help. What would you like to talk about?",
          "Hi there! I am here and listening. How can I assist you today?",
          "Hello! I am doing well, thank you for asking. How can I help right now?",
      };
      std::size_t idx = turn_counter_ % kEnGreetings.size();
      if (kEnGreetings[idx] == req.previous_response) {
        idx = (idx + 1U) % kEnGreetings.size();
      }
      candidate = std::string(kEnGreetings[idx]);
    }
    ++turn_counter_;
  } else if (lower.find("who are you") != std::string::npos ||
             lower.find("are you human") != std::string::npos) {
    candidate = "I am FRIDAY, your offline female-persona voice AI assistant.";
  } else if (lower == "why?" || lower == "why") {
    if (!req.context_turns.empty()) {
      candidate = "Based on what we were just discussing, I responded to keep our conversation clear and accurate.";
    } else {
      candidate = "Could you share a little more context on what you are asking why about?";
      prosody = "warm_gentle";
    }
  } else {
    candidate =
        "I understood your request locally, though my custom trained neural weights are not attached in this foundation build yet.";
    prosody = "warm_gentle";
  }

  // Stage 4: Output Validation Gate (FRD-AIEG-010, FRD-LANG-005)
  rules::EnforcementContext out_ctx{};
  out_ctx.stage = rules::kStageOutputValidation;
  out_ctx.target_module = "OutputValidator";
  out_ctx.text = candidate;
  out_ctx.user_language = lang_tag;
  out_ctx.previous_response = req.previous_response;
  out_ctx.assistant_enabled = true;

  auto out_gate = enforcer_.Evaluate(out_ctx);
  if (!out_gate.ok()) {
    return core::Result<GenerationResult>::Error(out_gate.status.code, out_gate.status.message);
  }
  if (!out_gate.value.allowed) {
    return core::Result<GenerationResult>::Ok(GenerationResult{
        .response_text = out_gate.value.safe_response_override.empty()
                             ? "I prefer to rephrase that clearly for you."
                             : out_gate.value.safe_response_override,
        .response_language = normalized.detected_language,
        .refused = out_gate.value.requires_refusal,
        .enforcement_rule_id = out_gate.value.winning_rule_id,
        .prosody_hint = "calm_neutral",
    });
  }

  if (auto st = lang_engine_.ValidateOutputStructure(candidate, normalized.detected_language);
      !st.ok()) {
    return core::Result<GenerationResult>::Error(st.code, st.message);
  }

  return core::Result<GenerationResult>::Ok(GenerationResult{
      .response_text = std::move(candidate),
      .response_language = normalized.detected_language,
      .refused = false,
      .enforcement_rule_id = out_gate.value.winning_rule_id,
      .prosody_hint = std::move(prosody),
  });
}

}  // namespace friday::ai_engine
