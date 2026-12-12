#pragma once

#include <string>
#include <vector>

#include "friday/language/language_pipeline.hpp"
#include "friday/stt/acoustic_model.hpp"
#include "friday/stt/hmm_decoder.hpp"
#include "friday/stt/phoneme_inventory.hpp"
#include "friday/stt/recognition_result.hpp"

namespace friday::stt {

// High-level STT decoder coupling HmmDecoder acoustic/phoneme decoding with
// FRIDAY Conversational Database vocabulary, multilingual profiles, and OOV phoneme fallback.
class SpeechDecoder {
 public:
  SpeechDecoder(const PhonemeInventory& inventory, AcousticModel& acoustic_model);

  // Synchronizes lexicon pronunciations with verified English, Hindi, and Hinglish entries
  // from the Conversational Knowledge Database plus core conversational phrases.
  void BuildLexiconFromDatabase(language::LanguageUnderstandingPipeline* lang_pipeline);

  [[nodiscard]] RecognitionResult DecodeUtterance(
      const std::vector<MfccExtractor::StaticVector>& mfccs,
      bool is_final) const;

  [[nodiscard]] HmmDecoder& hmm_decoder() noexcept { return hmm_; }
  [[nodiscard]] const HmmDecoder& hmm_decoder() const noexcept { return hmm_; }

 private:
  const PhonemeInventory& inventory_;
  HmmDecoder hmm_;
};

}  // namespace friday::stt
