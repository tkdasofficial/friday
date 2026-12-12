#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "friday/core/status.hpp"
#include "friday/database/database_manager.hpp"
#include "friday/tokenizer/unicode_processor.hpp"

namespace friday::tokenizer {

struct TokenPiece {
  std::uint32_t token_id{1};  // 1 = <unk>
  std::string text;
  std::string span_language;  // en | hi | hinglish | punct | num | byte
  ScriptType script{ScriptType::Common};
  bool is_subword{false};
  bool is_unknown_fallback{false};
  std::size_t start_byte{0};
  std::size_t end_byte{0};
};

struct TokenizationResult {
  std::string original_text;
  std::string normalized_text;
  std::string vocab_version;
  std::string normalization_version;
  std::vector<TokenPiece> tokens;
  std::vector<std::uint32_t> token_ids;
  bool used_unknown_fallback{false};
};

// Versioned Hindi-English-Hinglish custom subword tokenizer with immutable token IDs
// per vocabulary version and lossless UTF-8 byte fallback for unseen words.
class Tokenizer {
 public:
  Tokenizer();

  [[nodiscard]] core::Status BuildFromDatabase(database::DatabaseManager& db);
  [[nodiscard]] core::Status RegisterSubwordPiece(const std::string& piece);
  [[nodiscard]] core::Status CheckVersionCompatibility(
      std::string_view expected_vocab_version,
      std::string_view expected_norm_version) const noexcept;

  [[nodiscard]] TokenizationResult Tokenize(std::string_view utf8_text,
                                            std::string_view language_hint = "") const;
  [[nodiscard]] std::string DecodeIds(const std::vector<std::uint32_t>& ids) const;
  [[nodiscard]] std::string ExportTrainingCorpusLine(std::string_view utf8_text) const;

  [[nodiscard]] const std::string& vocab_version() const noexcept { return vocab_version_; }
  [[nodiscard]] const std::string& normalization_version() const noexcept {
    return norm_version_;
  }
  [[nodiscard]] std::size_t vocab_size() const noexcept { return id_to_piece_.size(); }
  [[nodiscard]] std::uint32_t LookupPieceId(std::string_view piece) const noexcept;

 private:
  void SeedCoreMultilingualPieces();
  [[nodiscard]] std::string DetectSpanLanguage(const WordSpan& span,
                                               std::string_view hint) const;
  [[nodiscard]] std::vector<TokenPiece> DecomposeWord(const WordSpan& span,
                                                      std::string_view span_lang) const;

  std::string vocab_version_{"voc_v1.0.0"};
  std::string norm_version_{"norm_v1.0.0"};
  std::unordered_map<std::string, std::uint32_t> piece_to_id_;
  std::vector<std::string> id_to_piece_;
};

}  // namespace friday::tokenizer
