#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "friday/core/status.hpp"
#include "friday/database/database_manager.hpp"
#include "friday/database/db_types.hpp"

namespace friday::vocabulary {

class AlphabetManager {
 public:
  explicit AlphabetManager(database::DatabaseManager& db) noexcept : db_(db) {}

  [[nodiscard]] core::Result<std::vector<database::CharacterRecord>> GetByScript(
      const std::string& script);
  [[nodiscard]] core::Result<database::CharacterRecord> LookupCharacter(
      const std::string& utf8_char);

 private:
  database::DatabaseManager& db_;
};

struct VocabularyLanguageCounts {
  std::uint32_t total{0};
  std::uint32_t english{0};
  std::uint32_t hindi{0};
  std::uint32_t hinglish{0};
};

class VocabularyManager {
 public:
  explicit VocabularyManager(database::DatabaseManager& db) noexcept : db_(db) {}

  [[nodiscard]] core::Result<database::LexicalRecord> LookupByWordId(const std::string& word_id);
  [[nodiscard]] core::Result<std::vector<database::LexicalRecord>> LookupWord(
      const std::string& surface_or_canonical, const std::string& language_hint = "");
  [[nodiscard]] core::Result<std::vector<database::LexicalRecord>> LookupByPronunciation(
      const std::string& pronunciation_query, const std::string& language_hint = "");
  [[nodiscard]] core::Result<std::vector<database::LexicalRecord>> SearchPrefix(
      const std::string& prefix,
      const std::string& language_hint = "",
      std::size_t max_results = 25);
  [[nodiscard]] core::Result<std::vector<database::LexicalRecord>> LookupByDomain(
      const std::string& domain,
      const std::string& language_hint = "",
      std::size_t max_results = 50);
  [[nodiscard]] core::Result<std::vector<database::LexicalRecord>> GetByLanguage(
      const std::string& language, std::size_t max_results = 0);
  [[nodiscard]] VocabularyLanguageCounts GetLanguageCounts() const;
  void InvalidateLookupCache() noexcept;

 private:
  void EnsureLookupIndexLoaded();

  database::DatabaseManager& db_;
  mutable std::mutex lookup_mutex_;
  bool lookup_loaded_{false};
  bool has_lookup_index_file_{false};
  std::unordered_map<std::string, std::vector<std::string>> lookup_map_;
  std::unordered_map<std::string, std::vector<std::string>> pron_map_;
};

}  // namespace friday::vocabulary

namespace friday::morphology {

struct MorphologyLanguageCounts {
  std::uint32_t total{0};
  std::uint32_t english{0};
  std::uint32_t hindi{0};
  std::uint32_t hinglish{0};
  std::uint32_t irregular{0};
};

struct MorphologyAnalysisResult {
  std::string query;
  std::string normalized_query;
  std::string language_hint;
  std::vector<database::MorphologyRecord> matches;
  std::vector<std::string> matched_lemmas;
  std::vector<std::string> linked_word_ids;
  bool used_fallback{false};
};

class MorphologyManager {
 public:
  explicit MorphologyManager(database::DatabaseManager& db) noexcept : db_(db) {}

  // Existing backward-compatible APIs (upgraded internally to use O(1) lookup index when available)
  [[nodiscard]] core::Result<std::vector<database::MorphologyRecord>> AnalyzeWord(
      const std::string& surface, const std::string& language);
  [[nodiscard]] core::Result<std::vector<database::MorphologyRecord>> GetByType(
      const std::string& morph_type);

  // Expanded Morphology Database APIs (Phase 2)
  [[nodiscard]] core::Result<database::MorphologyRecord> LookupByMorphId(
      const std::string& morph_id);
  [[nodiscard]] core::Result<std::vector<database::MorphologyRecord>> LookupByWordId(
      const std::string& word_id);
  [[nodiscard]] core::Result<std::vector<database::MorphologyRecord>> LookupByLemma(
      const std::string& lemma, const std::string& language_hint = "");
  [[nodiscard]] core::Result<std::vector<database::MorphologyRecord>> LookupInflectedForm(
      const std::string& inflected_form, const std::string& language_hint = "");
  [[nodiscard]] core::Result<std::vector<database::MorphologyRecord>> LookupRootWord(
      const std::string& root_word, const std::string& language_hint = "");
  [[nodiscard]] core::Result<std::vector<database::MorphologyRecord>> LookupByLanguage(
      const std::string& language, std::size_t max_results = 0);
  [[nodiscard]] core::Result<std::vector<database::MorphologyRecord>> LookupByPartOfSpeech(
      const std::string& pos, const std::string& language_hint = "", std::size_t max_results = 0);
  [[nodiscard]] core::Result<std::vector<database::MorphologyRecord>> GetWordForms(
      const std::string& word_or_id, const std::string& language_hint = "");
  [[nodiscard]] core::Result<MorphologyAnalysisResult> AnalyzeMorphology(
      const std::string& surface, const std::string& language_hint = "");
  [[nodiscard]] core::Result<std::vector<database::MorphologyRecord>> GetRelatedForms(
      const std::string& word_or_id, const std::string& language_hint = "");
  [[nodiscard]] MorphologyLanguageCounts GetLanguageCounts() const;
  void InvalidateLookupCache() noexcept;

 private:
  void EnsureLookupIndexLoaded() const;
  [[nodiscard]] core::Result<std::vector<database::MorphologyRecord>> FetchMorphIds(
      const std::vector<std::string>& morph_ids,
      const std::string& language_hint,
      std::size_t max_results = 0);

  database::DatabaseManager& db_;
  mutable std::mutex lookup_mutex_;
  mutable bool lookup_loaded_{false};
  mutable bool has_lookup_index_file_{false};
  mutable std::unordered_map<std::string, std::vector<std::string>> inflected_map_;
  mutable std::unordered_map<std::string, std::vector<std::string>> lemma_map_;
  mutable std::unordered_map<std::string, std::vector<std::string>> root_map_;
  mutable std::unordered_map<std::string, std::vector<std::string>> word_id_map_;
  mutable std::unordered_map<std::string, std::vector<std::string>> pos_map_;
  mutable std::vector<std::string> irregular_ids_;
};

using MorphologyDatabaseManager = MorphologyManager;

}  // namespace friday::morphology

namespace friday::grammar {

struct GrammaticalRelation {
  std::string relation_type;
  std::string token;
  std::string head_token;
  std::string pos;
  std::string features;
};

struct GrammarLanguageCounts {
  std::uint32_t total_rules{0};
  std::uint32_t english_rules{0};
  std::uint32_t hindi_rules{0};
  std::uint32_t hinglish_rules{0};
  std::uint32_t total_patterns{0};
};

struct GrammarAnalysisResult {
  std::string sentence;
  std::string normalized_sentence;
  std::string detected_language;
  std::string detected_script;
  std::string detected_sentence_type;
  std::string detected_word_order;
  bool valid_structure{false};
  bool agreement_passed{false};
  bool word_order_valid{true};
  bool used_fallback{false};
  std::vector<GrammaticalRelation> relations;
  std::vector<std::string> structural_issues;
  std::vector<std::string> linked_word_ids;
  std::vector<std::string> linked_morph_ids;
  std::vector<database::GrammarRecord> applicable_rules;
  std::vector<database::SentencePatternRecord> matched_patterns;
  float confidence{1.0F};
};

class GrammarManager {
 public:
  explicit GrammarManager(database::DatabaseManager& db) noexcept
      : db_(db), vocab_mgr_(db), morph_mgr_(db) {}

  // Existing backward-compatible APIs
  [[nodiscard]] core::Result<std::vector<database::GrammarRecord>> GetRulesForLanguage(
      const std::string& language, const std::string& category = "");
  [[nodiscard]] core::Result<std::vector<database::SentencePatternRecord>> GetSentencePatterns(
      const std::string& language, const std::string& sentence_type = "");

  // Expanded Grammar Database APIs (Phase 3)
  [[nodiscard]] core::Result<database::GrammarRecord> LookupGrammarRule(
      const std::string& grammar_id);
  [[nodiscard]] core::Result<database::SentencePatternRecord> LookupSentencePattern(
      const std::string& pattern_id);
  [[nodiscard]] core::Result<std::vector<database::GrammarRecord>> LookupByLanguage(
      const std::string& language, std::size_t max_results = 0);
  [[nodiscard]] core::Result<std::vector<database::GrammarRecord>> LookupByCategory(
      const std::string& category_or_subcategory,
      const std::string& language_hint = "",
      std::size_t max_results = 0);
  [[nodiscard]] core::Result<std::vector<database::GrammarRecord>> LookupByPattern(
      const std::string& pattern_token,
      const std::string& language_hint = "",
      std::size_t max_results = 0);
  [[nodiscard]] core::Result<std::vector<database::GrammarRecord>> GetRelatedRules(
      const std::string& rule_or_pattern_id);

  [[nodiscard]] core::Result<GrammarAnalysisResult> ValidateSentenceStructure(
      const std::string& sentence, const std::string& language_hint = "");
  [[nodiscard]] core::Result<GrammarAnalysisResult> AnalyzeGrammaticalRelations(
      const std::string& sentence, const std::string& language_hint = "");
  [[nodiscard]] core::Result<GrammarAnalysisResult> CheckAgreement(
      const std::string& sentence, const std::string& language_hint = "");
  [[nodiscard]] core::Result<std::vector<database::GrammarRecord>> GetApplicableRules(
      const std::string& sentence, const std::string& language_hint = "");

  [[nodiscard]] GrammarLanguageCounts GetLanguageCounts() const;
  void InvalidateLookupCache() noexcept;

 private:
  void EnsureLookupIndexLoaded() const;
  [[nodiscard]] core::Result<std::vector<database::GrammarRecord>> FetchGrammarIds(
      const std::vector<std::string>& grammar_ids,
      const std::string& language_hint,
      std::size_t max_results = 0);
  [[nodiscard]] core::Result<GrammarAnalysisResult> AnalyzeInternal(
      const std::string& sentence,
      const std::string& language_hint,
      bool include_rules_and_patterns);

  database::DatabaseManager& db_;
  vocabulary::VocabularyManager vocab_mgr_;
  morphology::MorphologyManager morph_mgr_;
  mutable std::mutex lookup_mutex_;
  mutable bool lookup_loaded_{false};
  mutable bool has_lookup_index_file_{false};
  mutable std::unordered_map<std::string, std::vector<std::string>> category_map_;
  mutable std::unordered_map<std::string, std::vector<std::string>> subcategory_map_;
  mutable std::unordered_map<std::string, std::vector<std::string>> pos_map_;
  mutable std::unordered_map<std::string, std::vector<std::string>> pattern_token_map_;
  mutable std::unordered_map<std::string, std::vector<std::string>> sentence_type_map_;
  mutable std::unordered_map<std::string, std::vector<std::string>> word_order_map_;
};

using GrammarDatabaseManager = GrammarManager;

}  // namespace friday::grammar

namespace friday::semantic {

class SemanticManager {
 public:
  explicit SemanticManager(database::DatabaseManager& db) noexcept : db_(db) {}

  [[nodiscard]] core::Result<std::vector<database::SemanticRecord>> LookupTerm(
      const std::string& term);
  [[nodiscard]] core::Result<std::vector<database::SemanticRecord>> GetByRelationType(
      const std::string& relation_type);

 private:
  database::DatabaseManager& db_;
};

}  // namespace friday::semantic

namespace friday::intent {

class IntentManager {
 public:
  explicit IntentManager(database::DatabaseManager& db) noexcept : db_(db) {}

  [[nodiscard]] core::Result<std::vector<database::IntentRecord>> GetAllIntents();
  [[nodiscard]] core::Result<database::IntentRecord> ClassifyText(
      const std::string& normalized_text, const std::string& language);

 private:
  database::DatabaseManager& db_;
};

}  // namespace friday::intent

namespace friday::dialogue {

class DialogueManager {
 public:
  explicit DialogueManager(database::DatabaseManager& db) noexcept : db_(db) {}

  [[nodiscard]] core::Result<std::vector<database::DialogueTurnRecord>> GetConversation(
      const std::string& conversation_id);
  [[nodiscard]] core::Result<std::vector<database::DialogueTurnRecord>> GetByLanguage(
      const std::string& language);

 private:
  database::DatabaseManager& db_;
};

}  // namespace friday::dialogue

namespace friday::context {

class ContextKnowledgeManager {
 public:
  explicit ContextKnowledgeManager(database::DatabaseManager& db) noexcept : db_(db) {}

  [[nodiscard]] core::Result<std::vector<database::ContextKnowledgeRecord>> GetAllContextRules();
  [[nodiscard]] core::Result<database::ContextKnowledgeRecord> ResolveReferenceHint(
      const std::string& prior_turn, const std::string& current_turn);

 private:
  database::DatabaseManager& db_;
};

}  // namespace friday::context

namespace friday::multilingual {

class MultilingualManager {
 public:
  explicit MultilingualManager(database::DatabaseManager& db) noexcept : db_(db) {}

  [[nodiscard]] core::Result<std::vector<database::MultilingualRecord>> FindConceptEquivalents(
      const std::string& text_or_concept);
  [[nodiscard]] core::Result<std::vector<database::MultilingualRecord>> GetAllMappings();

 private:
  database::DatabaseManager& db_;
};

}  // namespace friday::multilingual

namespace friday::response {

class ResponseKnowledgeManager {
 public:
  explicit ResponseKnowledgeManager(database::DatabaseManager& db) noexcept : db_(db) {}

  [[nodiscard]] core::Result<std::vector<database::PragmaticsRecord>> GetPragmatics(
      const std::string& language);
  [[nodiscard]] core::Result<std::vector<database::ResponseKnowledgeRecord>> GetResponseKnowledge(
      const std::string& language);

 private:
  database::DatabaseManager& db_;
};

}  // namespace friday::response
