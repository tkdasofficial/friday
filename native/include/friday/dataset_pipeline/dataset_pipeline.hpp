#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include "friday/core/status.hpp"
#include "friday/database/db_types.hpp"

namespace friday::dataset_pipeline {

struct SourceBundle {
  std::vector<database::ProvenanceRecord> provenance;
  std::vector<database::CharacterRecord> characters;
  std::vector<database::LexicalRecord> vocabulary;
  std::vector<database::MorphologyRecord> morphology;
  std::vector<database::GrammarRecord> grammar;
  std::vector<database::SentencePatternRecord> sentence_patterns;
  std::vector<database::SemanticRecord> semantics;
  std::vector<database::IntentRecord> intents;
  std::vector<database::DialogueTurnRecord> dialogue_turns;
  std::vector<database::ContextKnowledgeRecord> context_rules;
  std::vector<database::MultilingualRecord> multilingual;
  std::vector<database::PragmaticsRecord> pragmatics;
  std::vector<database::ResponseKnowledgeRecord> response_knowledge;
  std::vector<database::DatasetSampleRecord> corpus_samples;
};

struct RejectedRecord {
  std::string word_id;
  std::string original_word;
  std::string language;
  std::string reason;
};

struct VocabValidationReport {
  std::uint32_t total_input{0};
  std::uint32_t accepted{0};
  std::uint32_t rejected{0};
  std::uint32_t duplicates_removed{0};
  std::uint32_t senses_deduplicated{0};
  std::uint32_t normalized_count{0};
  std::vector<RejectedRecord> rejected_records;
};

struct RejectedMorphologyRecord {
  std::string morph_id;
  std::string base_form;
  std::string inflected_form;
  std::string language;
  std::string reason;
};

struct MorphologyValidationReport {
  std::uint32_t total_input{0};
  std::uint32_t accepted{0};
  std::uint32_t rejected{0};
  std::uint32_t duplicates_removed{0};
  std::uint32_t broken_references{0};
  std::uint32_t circular_references{0};
  std::uint32_t normalized_count{0};
  std::vector<RejectedMorphologyRecord> rejected_records;
};

struct RejectedGrammarRecord {
  std::string record_id;
  std::string title_or_template;
  std::string language;
  std::string reason;
};

struct GrammarValidationReport {
  std::uint32_t total_input{0};
  std::uint32_t accepted{0};
  std::uint32_t rejected{0};
  std::uint32_t duplicates_removed{0};
  std::uint32_t conflicting_rules{0};
  std::uint32_t broken_references{0};
  std::uint32_t circular_references{0};
  std::uint32_t normalized_count{0};
  std::vector<RejectedGrammarRecord> rejected_records;
};

struct PipelineReport {
  std::uint32_t raw_records{0};
  std::uint32_t cleaned_records{0};
  std::uint32_t duplicates_removed{0};
  std::uint32_t rejected_records{0};
  std::uint32_t train_samples{0};
  std::uint32_t validation_samples{0};
  std::uint32_t test_samples{0};
  std::uint32_t leakage_conflicts_detected{0};
  std::uint32_t hbin_files_written{0};
  std::uint32_t total_indexed_records{0};
  std::uint32_t verified_records{0};
  std::uint32_t synthetic_records{0};
  std::uint32_t vocab_english{0};
  std::uint32_t vocab_hindi{0};
  std::uint32_t vocab_hinglish{0};
  std::uint32_t vocab_senses{0};
  std::uint32_t vocab_lookup_keys{0};
  std::uint32_t morphology_english{0};
  std::uint32_t morphology_hindi{0};
  std::uint32_t morphology_hinglish{0};
  std::uint32_t morphology_irregulars{0};
  std::uint32_t morphology_lookup_keys{0};
  std::uint32_t grammar_english{0};
  std::uint32_t grammar_hindi{0};
  std::uint32_t grammar_hinglish{0};
  std::uint32_t sentence_patterns_total{0};
  std::uint32_t grammar_lookup_keys{0};
  std::vector<RejectedRecord> rejected_vocab_details;
  std::vector<RejectedMorphologyRecord> rejected_morphology_details;
  std::vector<RejectedGrammarRecord> rejected_grammar_details;
};

class DatasetImporter {
 public:
  [[nodiscard]] static core::Result<SourceBundle> ImportSourceDirectory(
      const std::filesystem::path& source_root);

  [[nodiscard]] static core::Result<std::vector<database::LexicalRecord>>
  ImportVocabularyJsonlFile(const std::filesystem::path& jsonl_path);

  [[nodiscard]] static core::Result<std::vector<database::LexicalRecord>>
  ImportVocabularyTsvFile(const std::filesystem::path& tsv_path);

  [[nodiscard]] static core::Result<std::vector<database::MorphologyRecord>>
  ImportMorphologyJsonlFile(const std::filesystem::path& jsonl_path);

  [[nodiscard]] static core::Result<std::vector<database::GrammarRecord>>
  ImportGrammarJsonlFile(const std::filesystem::path& jsonl_path);

  [[nodiscard]] static core::Result<std::vector<database::SentencePatternRecord>>
  ImportSentencePatternsJsonlFile(const std::filesystem::path& jsonl_path);

  [[nodiscard]] static core::Result<std::vector<database::CharacterRecord>>
  GenerateUnicodeBaselineCharacters();
};

class DatasetValidator {
 public:
  [[nodiscard]] static core::Status ValidateProvenance(const SourceBundle& bundle);
  [[nodiscard]] static std::uint32_t CleanAndNormalize(SourceBundle& bundle);
  [[nodiscard]] static std::uint32_t DeduplicateCorpusAndVocab(SourceBundle& bundle);
  [[nodiscard]] static core::Result<std::uint32_t> CheckAndFixTrainValTestLeakage(
      std::vector<database::DatasetSampleRecord>& samples);
  [[nodiscard]] static core::Status ValidateGrammarAndSemantics(const SourceBundle& bundle);
  [[nodiscard]] static VocabValidationReport ValidateAndCleanVocabulary(
      std::vector<database::LexicalRecord>& records,
      const std::vector<database::ProvenanceRecord>& provenance);
  [[nodiscard]] static MorphologyValidationReport ValidateAndCleanMorphology(
      std::vector<database::MorphologyRecord>& records,
      const std::vector<database::LexicalRecord>& vocabulary,
      const std::vector<database::ProvenanceRecord>& provenance);
  [[nodiscard]] static GrammarValidationReport ValidateAndCleanGrammar(
      std::vector<database::GrammarRecord>& records,
      const std::vector<database::LexicalRecord>& vocabulary,
      const std::vector<database::MorphologyRecord>& morphology,
      const std::vector<database::ProvenanceRecord>& provenance);
  [[nodiscard]] static GrammarValidationReport ValidateAndCleanSentencePatterns(
      std::vector<database::SentencePatternRecord>& patterns,
      const std::vector<database::GrammarRecord>& grammar,
      const std::vector<database::ProvenanceRecord>& provenance);
};

class DatasetPipeline {
 public:
  [[nodiscard]] static core::Result<PipelineReport> RunFullPipeline(
      const std::filesystem::path& source_root,
      const std::filesystem::path& output_conversational_root);

  [[nodiscard]] static core::Result<VocabValidationReport> IncrementalImportVocabulary(
      const std::filesystem::path& source_root,
      const std::filesystem::path& conversational_root,
      const std::vector<database::LexicalRecord>& new_records,
      const std::string& tx_id = "TX-VOCAB-INC");

  [[nodiscard]] static core::Result<VocabValidationReport> ImportVocabularyBatch(
      const std::filesystem::path& jsonl_path,
      const std::filesystem::path& source_root,
      const std::filesystem::path& conversational_root,
      const std::string& tx_id = "TX-VOCAB-BATCH");

  [[nodiscard]] static core::Result<MorphologyValidationReport> IncrementalImportMorphology(
      const std::filesystem::path& source_root,
      const std::filesystem::path& conversational_root,
      const std::vector<database::MorphologyRecord>& new_records,
      const std::string& tx_id = "TX-MORPH-INC");

  [[nodiscard]] static core::Result<MorphologyValidationReport> ImportMorphologyBatch(
      const std::filesystem::path& jsonl_path,
      const std::filesystem::path& source_root,
      const std::filesystem::path& conversational_root,
      const std::string& tx_id = "TX-MORPH-BATCH");

  [[nodiscard]] static core::Result<GrammarValidationReport> IncrementalImportGrammar(
      const std::filesystem::path& source_root,
      const std::filesystem::path& conversational_root,
      const std::vector<database::GrammarRecord>& new_rules,
      const std::vector<database::SentencePatternRecord>& new_patterns = {},
      const std::string& tx_id = "TX-GRAMMAR-INC");

  [[nodiscard]] static core::Result<GrammarValidationReport> ImportGrammarBatch(
      const std::filesystem::path& jsonl_path,
      const std::filesystem::path& source_root,
      const std::filesystem::path& conversational_root,
      const std::string& tx_id = "TX-GRAMMAR-BATCH");
};

class MorphologyImporter {
 public:
  [[nodiscard]] static core::Result<std::vector<database::MorphologyRecord>> ImportJsonl(
      const std::filesystem::path& jsonl_path) {
    return DatasetImporter::ImportMorphologyJsonlFile(jsonl_path);
  }
};

class MorphologyValidator {
 public:
  [[nodiscard]] static MorphologyValidationReport Validate(
      std::vector<database::MorphologyRecord>& records,
      const std::vector<database::LexicalRecord>& vocabulary,
      const std::vector<database::ProvenanceRecord>& provenance) {
    return DatasetValidator::ValidateAndCleanMorphology(records, vocabulary, provenance);
  }
};

class MorphologyPipeline {
 public:
  [[nodiscard]] static core::Result<MorphologyValidationReport> IncrementalImport(
      const std::filesystem::path& source_root,
      const std::filesystem::path& conversational_root,
      const std::vector<database::MorphologyRecord>& new_records,
      const std::string& tx_id = "TX-MORPH-INC") {
    return DatasetPipeline::IncrementalImportMorphology(
        source_root, conversational_root, new_records, tx_id);
  }

  [[nodiscard]] static core::Result<MorphologyValidationReport> ImportBatch(
      const std::filesystem::path& jsonl_path,
      const std::filesystem::path& source_root,
      const std::filesystem::path& conversational_root,
      const std::string& tx_id = "TX-MORPH-BATCH") {
    return DatasetPipeline::ImportMorphologyBatch(
        jsonl_path, source_root, conversational_root, tx_id);
  }
};

class GrammarImporter {
 public:
  [[nodiscard]] static core::Result<std::vector<database::GrammarRecord>> ImportRulesJsonl(
      const std::filesystem::path& jsonl_path) {
    return DatasetImporter::ImportGrammarJsonlFile(jsonl_path);
  }

  [[nodiscard]] static core::Result<std::vector<database::SentencePatternRecord>> ImportPatternsJsonl(
      const std::filesystem::path& jsonl_path) {
    return DatasetImporter::ImportSentencePatternsJsonlFile(jsonl_path);
  }
};

class GrammarValidator {
 public:
  [[nodiscard]] static GrammarValidationReport ValidateRules(
      std::vector<database::GrammarRecord>& records,
      const std::vector<database::LexicalRecord>& vocabulary,
      const std::vector<database::MorphologyRecord>& morphology,
      const std::vector<database::ProvenanceRecord>& provenance) {
    return DatasetValidator::ValidateAndCleanGrammar(
        records, vocabulary, morphology, provenance);
  }

  [[nodiscard]] static GrammarValidationReport ValidatePatterns(
      std::vector<database::SentencePatternRecord>& patterns,
      const std::vector<database::GrammarRecord>& grammar,
      const std::vector<database::ProvenanceRecord>& provenance) {
    return DatasetValidator::ValidateAndCleanSentencePatterns(patterns, grammar, provenance);
  }
};

class GrammarPipeline {
 public:
  [[nodiscard]] static core::Result<GrammarValidationReport> IncrementalImport(
      const std::filesystem::path& source_root,
      const std::filesystem::path& conversational_root,
      const std::vector<database::GrammarRecord>& new_rules,
      const std::vector<database::SentencePatternRecord>& new_patterns = {},
      const std::string& tx_id = "TX-GRAMMAR-INC") {
    return DatasetPipeline::IncrementalImportGrammar(
        source_root, conversational_root, new_rules, new_patterns, tx_id);
  }

  [[nodiscard]] static core::Result<GrammarValidationReport> ImportBatch(
      const std::filesystem::path& jsonl_path,
      const std::filesystem::path& source_root,
      const std::filesystem::path& conversational_root,
      const std::string& tx_id = "TX-GRAMMAR-BATCH") {
    return DatasetPipeline::ImportGrammarBatch(
        jsonl_path, source_root, conversational_root, tx_id);
  }
};

}  // namespace friday::dataset_pipeline
