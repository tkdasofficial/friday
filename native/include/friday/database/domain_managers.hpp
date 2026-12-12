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

class MorphologyManager {
 public:
  explicit MorphologyManager(database::DatabaseManager& db) noexcept : db_(db) {}

  [[nodiscard]] core::Result<std::vector<database::MorphologyRecord>> AnalyzeWord(
      const std::string& surface, const std::string& language);
  [[nodiscard]] core::Result<std::vector<database::MorphologyRecord>> GetByType(
      const std::string& morph_type);

 private:
  database::DatabaseManager& db_;
};

}  // namespace friday::morphology

namespace friday::grammar {

class GrammarManager {
 public:
  explicit GrammarManager(database::DatabaseManager& db) noexcept : db_(db) {}

  [[nodiscard]] core::Result<std::vector<database::GrammarRecord>> GetRulesForLanguage(
      const std::string& language, const std::string& category = "");
  [[nodiscard]] core::Result<std::vector<database::SentencePatternRecord>> GetSentencePatterns(
      const std::string& language, const std::string& sentence_type = "");

 private:
  database::DatabaseManager& db_;
};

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
