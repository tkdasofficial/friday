#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "friday/language/language_engine.hpp"
#include "friday/stt/acoustic_model.hpp"
#include "friday/stt/mfcc_extractor.hpp"
#include "friday/stt/phoneme_inventory.hpp"
#include "friday/stt/recognition_result.hpp"

namespace friday::stt {

struct LexiconEntry {
  std::string word;
  language::LanguageCode language{language::LanguageCode::English};
  std::vector<std::uint16_t> phonemes;
  float lm_log_prior{-1.0F};
};

struct HmmDecodeConfig {
  std::size_t beam_width{24U};
  float word_insertion_penalty{-4.5F};
  float phoneme_loop_penalty{-7.5F};
  float acoustic_scale{0.18F};
};

// Custom time-synchronous Viterbi & Beam-Search HMM Decoder.
// Supports both lexicon-constrained decoding and open phoneme-loop decoding for unknown words.
class HmmDecoder {
 public:
  HmmDecoder(const PhonemeInventory& inventory, const AcousticModel& acoustic_model);

  void SetLexicon(std::vector<LexiconEntry> entries);
  void AddLexiconEntry(LexiconEntry entry);
  [[nodiscard]] std::size_t LexiconSize() const noexcept { return lexicon_.size(); }

  // Viterbi forced alignment of a known phoneme sequence against extracted MFCC frames.
  [[nodiscard]] std::vector<PhonemeAlignment> ForcedAlign(
      const std::vector<MfccExtractor::StaticVector>& mfccs,
      const std::vector<std::uint16_t>& phoneme_seq,
      float* total_log_likelihood_out = nullptr) const;

  // Scores every candidate lexicon entry & open phoneme sequence with Viterbi / beam pruning
  // and returns full RecognitionResult (word + phoneme alignments + confidence).
  [[nodiscard]] RecognitionResult Decode(const std::vector<MfccExtractor::StaticVector>& mfccs,
                                         const HmmDecodeConfig& cfg = {}) const;

  // Open phoneme-sequence Viterbi beam decoder (for OOV / unknown words).
  [[nodiscard]] std::vector<PhonemeAlignment> DecodePhonemeLoop(
      const std::vector<MfccExtractor::StaticVector>& mfccs,
      float* total_score_out = nullptr) const;

 private:
  struct TrieNode {
    std::uint16_t phoneme_id{0U};
    std::int32_t terminal_word_idx{-1};
    float best_lm_prior{-1e9F};
    std::vector<std::pair<std::uint16_t, std::uint32_t>> children;
  };

  void RebuildTrie();

  [[nodiscard]] float ScoreLexiconWord(const std::vector<MfccExtractor::StaticVector>& mfccs,
                                       const LexiconEntry& entry) const;

  const PhonemeInventory& inventory_;
  const AcousticModel& model_;
  std::vector<LexiconEntry> lexicon_;
  std::vector<TrieNode> trie_;
};

}  // namespace friday::stt
