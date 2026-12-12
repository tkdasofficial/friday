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
};

class DatasetImporter {
 public:
  [[nodiscard]] static core::Result<SourceBundle> ImportSourceDirectory(
      const std::filesystem::path& source_root);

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
};

class DatasetPipeline {
 public:
  [[nodiscard]] static core::Result<PipelineReport> RunFullPipeline(
      const std::filesystem::path& source_root,
      const std::filesystem::path& output_conversational_root);
};

}  // namespace friday::dataset_pipeline
