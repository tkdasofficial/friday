#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "friday/language/language_engine.hpp"

namespace friday::stt {

struct PhonemeAlignment {
  std::uint16_t phoneme_id{0};
  std::string symbol;
  std::uint32_t start_frame{0};
  std::uint32_t end_frame{0};
  float avg_log_likelihood{0.0F};
};

struct WordHypothesis {
  std::string word;
  language::LanguageCode language{language::LanguageCode::Unknown};
  std::uint32_t start_frame{0};
  std::uint32_t end_frame{0};
  float score{0.0F};
};

struct RecognitionResult {
  std::string transcript;
  float confidence{0.0F};
  language::LanguageCode detected_language{language::LanguageCode::Unknown};
  std::string language_tag{"unknown"};
  bool is_partial{false};
  bool is_final{false};
  bool used_unknown_word_fallback{false};
  bool used_corpus_trained_model{false};
  std::uint32_t speech_duration_ms{0};
  std::uint32_t frame_count{0};
  std::vector<PhonemeAlignment> phoneme_alignments;
  std::vector<WordHypothesis> word_hypotheses;
};

}  // namespace friday::stt
