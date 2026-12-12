#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "friday/core/status.hpp"
#include "friday/database/db_types.hpp"
#include "friday/hbin/hbin_format.hpp"

namespace friday::database {

// Explicit little-endian HBIN v1.0 serialization/deserialization for all
// Conversational Knowledge Database records. Never dumps raw C++ structs.
class HbinDatabaseCodec {
 public:
  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeCharacter(const CharacterRecord& r);
  [[nodiscard]] static core::Result<CharacterRecord> DecodeCharacter(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeLexical(const LexicalRecord& r);
  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeLexicalV1(const LexicalRecord& r);
  [[nodiscard]] static core::Result<LexicalRecord> DecodeLexical(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeVocabLookupEntry(
      const VocabLookupEntry& e);
  [[nodiscard]] static core::Result<VocabLookupEntry> DecodeVocabLookupEntry(
      std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeMorphology(const MorphologyRecord& r);
  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeMorphologyV1(const MorphologyRecord& r);
  [[nodiscard]] static core::Result<MorphologyRecord> DecodeMorphology(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeMorphLookupEntry(
      const MorphLookupEntry& e);
  [[nodiscard]] static core::Result<MorphLookupEntry> DecodeMorphLookupEntry(
      std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeGrammar(const GrammarRecord& r);
  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeGrammarV1(const GrammarRecord& r);
  [[nodiscard]] static core::Result<GrammarRecord> DecodeGrammar(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeSentencePattern(const SentencePatternRecord& r);
  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeSentencePatternV1(const SentencePatternRecord& r);
  [[nodiscard]] static core::Result<SentencePatternRecord> DecodeSentencePattern(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeGrammarLookupEntry(
      const GrammarLookupEntry& e);
  [[nodiscard]] static core::Result<GrammarLookupEntry> DecodeGrammarLookupEntry(
      std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeSemantic(const SemanticRecord& r);
  [[nodiscard]] static core::Result<SemanticRecord> DecodeSemantic(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeIntent(const IntentRecord& r);
  [[nodiscard]] static core::Result<IntentRecord> DecodeIntent(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeDialogueTurn(const DialogueTurnRecord& r);
  [[nodiscard]] static core::Result<DialogueTurnRecord> DecodeDialogueTurn(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeContextKnowledge(const ContextKnowledgeRecord& r);
  [[nodiscard]] static core::Result<ContextKnowledgeRecord> DecodeContextKnowledge(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeMultilingual(const MultilingualRecord& r);
  [[nodiscard]] static core::Result<MultilingualRecord> DecodeMultilingual(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodePragmatics(const PragmaticsRecord& r);
  [[nodiscard]] static core::Result<PragmaticsRecord> DecodePragmatics(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeResponseKnowledge(const ResponseKnowledgeRecord& r);
  [[nodiscard]] static core::Result<ResponseKnowledgeRecord> DecodeResponseKnowledge(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeDatasetSample(const DatasetSampleRecord& r);
  [[nodiscard]] static core::Result<DatasetSampleRecord> DecodeDatasetSample(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeProvenance(const ProvenanceRecord& r);
  [[nodiscard]] static core::Result<ProvenanceRecord> DecodeProvenance(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeIndexEntry(const DbIndexEntry& e);
  [[nodiscard]] static core::Result<DbIndexEntry> DecodeIndexEntry(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeIntegrityEntry(const DbIntegrityEntry& e);
  [[nodiscard]] static core::Result<DbIntegrityEntry> DecodeIntegrityEntry(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeManifestEntry(const DbManifestEntry& e);
  [[nodiscard]] static core::Result<DbManifestEntry> DecodeManifestEntry(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeVersionInfo(const DbVersionInfo& v);
  [[nodiscard]] static core::Result<DbVersionInfo> DecodeVersionInfo(std::span<const std::uint8_t> blk);

  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeRuntimeConfig(const RuntimeConfig& c);
  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> EncodeRuntimeConfigV1(const RuntimeConfig& c);
  [[nodiscard]] static core::Result<RuntimeConfig> DecodeRuntimeConfig(std::span<const std::uint8_t> blk);
};

class HbinDatabaseReader {
 public:
  [[nodiscard]] static core::Result<std::vector<std::uint8_t>> ReadBlockAt(
      const std::filesystem::path& file_path, std::uint64_t offset, std::uint32_t total_size);

  [[nodiscard]] static core::Result<std::vector<std::vector<std::uint8_t>>> ReadAllBlocks(
      const std::filesystem::path& file_path, std::size_t max_bytes = 16 * 1024 * 1024);
};

class HbinDatabaseWriter {
 public:
  [[nodiscard]] static core::Status WriteHbinFileAtomic(
      const std::filesystem::path& file_path,
      DbFileType file_type,
      std::uint16_t flags,
      const std::vector<std::vector<std::uint8_t>>& blocks);
};

}  // namespace friday::database
