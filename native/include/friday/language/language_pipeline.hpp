#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "friday/core/status.hpp"
#include "friday/database/database_manager.hpp"
#include "friday/database/db_types.hpp"
#include "friday/database/domain_managers.hpp"
#include "friday/language/language_engine.hpp"
#include "friday/tokenizer/tokenizer.hpp"
#include "friday/tokenizer/unicode_processor.hpp"

namespace friday::language {

// Output of the Section 19 input understanding pipeline fed to the future LLM interface.
struct StructuredLanguageRepresentation {
  std::string original_text;
  std::string normalized_text;
  LanguageCode detected_language{LanguageCode::Unknown};
  std::string language_tag;
  tokenizer::ScriptType script_type{tokenizer::ScriptType::Common};
  std::vector<tokenizer::GraphemeCluster> graphemes;
  tokenizer::TokenizationResult tokenization;

  std::vector<database::LexicalRecord> lexical_matches;
  std::vector<database::MorphologyRecord> morphology_analyses;
  std::vector<database::GrammarRecord> applicable_grammar;
  std::vector<database::SentencePatternRecord> sentence_patterns;
  std::vector<database::SemanticRecord> semantic_relations;
  std::optional<database::IntentRecord> detected_intent;
  std::optional<database::ContextKnowledgeRecord> resolved_context;
  std::vector<database::MultilingualRecord> multilingual_equivalents;
  std::vector<database::PragmaticsRecord> pragmatic_cues;

  bool is_ambiguous{false};
  std::string clarification_question;
  bool used_unknown_word_fallback{false};
};

// Future custom LLM interface contract (consumes StructuredLanguageRepresentation).
// Does NOT pretend that database lookup is a full conversational LLM.
struct FutureLlmInput {
  StructuredLanguageRepresentation language_state;
  std::vector<std::string> context_turns;
  std::uint32_t max_context_tokens{256};
};

// End-to-end Language Understanding & Validation Pipeline (Section 19):
// Input -> UnicodeProcessor -> LanguageDetection -> Tokenizer -> MorphologyAnalysis ->
// GrammarAnalysis -> SemanticAnalysis -> IntentUnderstanding -> ContextResolution ->
// StructuredLanguageRepresentation -> Future LLM Interface ->
// ResponseValidation -> GrammarAndLanguageValidation -> FinalTextResponse.
class LanguageUnderstandingPipeline {
 public:
  explicit LanguageUnderstandingPipeline(database::DatabaseManager& db);

  [[nodiscard]] core::Status SyncTokenizerWithDatabase();

  [[nodiscard]] core::Result<StructuredLanguageRepresentation> Understand(
      std::string_view input_text, const std::vector<std::string>& prior_turns = {});

  [[nodiscard]] core::Status ValidateCandidateResponse(
      const StructuredLanguageRepresentation& input_repr, std::string_view candidate_text,
      std::string_view previous_response = "");

  [[nodiscard]] tokenizer::Tokenizer& tokenizer() noexcept { return tokenizer_; }
  [[nodiscard]] vocabulary::AlphabetManager& alphabet_manager() noexcept { return alphabet_mgr_; }
  [[nodiscard]] vocabulary::VocabularyManager& vocabulary_manager() noexcept { return vocab_mgr_; }
  [[nodiscard]] morphology::MorphologyManager& morphology_manager() noexcept { return morph_mgr_; }
  [[nodiscard]] grammar::GrammarManager& grammar_manager() noexcept { return grammar_mgr_; }
  [[nodiscard]] semantic::SemanticManager& semantic_manager() noexcept { return semantic_mgr_; }
  [[nodiscard]] intent::IntentManager& intent_manager() noexcept { return intent_mgr_; }
  [[nodiscard]] dialogue::DialogueManager& dialogue_manager() noexcept { return dialogue_mgr_; }
  [[nodiscard]] context::ContextKnowledgeManager& context_manager() noexcept {
    return context_mgr_;
  }
  [[nodiscard]] multilingual::MultilingualManager& multilingual_manager() noexcept {
    return multilingual_mgr_;
  }
  [[nodiscard]] response::ResponseKnowledgeManager& response_manager() noexcept {
    return response_mgr_;
  }

 private:
  [[nodiscard]] LanguageCode DetectLanguageSpanAware(
      std::string_view normalized_text,
      const tokenizer::TokenizationResult& tok_res) const noexcept;

  database::DatabaseManager& db_;
  tokenizer::Tokenizer tokenizer_;
  LanguageEngine base_engine_;
  vocabulary::AlphabetManager alphabet_mgr_;
  vocabulary::VocabularyManager vocab_mgr_;
  morphology::MorphologyManager morph_mgr_;
  grammar::GrammarManager grammar_mgr_;
  semantic::SemanticManager semantic_mgr_;
  intent::IntentManager intent_mgr_;
  dialogue::DialogueManager dialogue_mgr_;
  context::ContextKnowledgeManager context_mgr_;
  multilingual::MultilingualManager multilingual_mgr_;
  response::ResponseKnowledgeManager response_mgr_;
};

}  // namespace friday::language
