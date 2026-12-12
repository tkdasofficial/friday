#include "friday/stt/speech_decoder.hpp"

#include <algorithm>
#include <unordered_set>

#include "friday/tts/grapheme_to_phoneme.hpp"

namespace friday::stt {

SpeechDecoder::SpeechDecoder(const PhonemeInventory& inventory, AcousticModel& acoustic_model)
    : inventory_(inventory), hmm_(inventory, acoustic_model) {}

void SpeechDecoder::BuildLexiconFromDatabase(
    language::LanguageUnderstandingPipeline* lang_pipeline) {
  tts::GraphemeToPhoneme g2p(inventory_);
  std::vector<LexiconEntry> entries;
  std::unordered_set<std::string> seen;

  auto add_word = [&](const std::string& word, language::LanguageCode lang, float prior) {
    if (word.empty() || !seen.insert(word).second) {
      return;
    }
    const auto ph_toks = g2p.Convert(word, lang);
    std::vector<std::uint16_t> pids;
    pids.reserve(ph_toks.size());
    for (const auto& t : ph_toks) {
      if (inventory_.Get(t.phoneme_id).kind != PhonemeClass::Silence) {
        pids.push_back(t.phoneme_id);
      }
    }
    if (!pids.empty()) {
      entries.push_back(LexiconEntry{
          .word = word,
          .language = lang,
          .phonemes = std::move(pids),
          .lm_log_prior = prior,
      });
    }
  };

  // Pull verified vocabulary directly from FRIDAY Conversational Knowledge Database if initialized.
  if (lang_pipeline) {
    for (const char* lg_str : {"en", "hi", "hinglish"}) {
      const auto lang_code =
          std::string_view(lg_str) == "hi"
              ? language::LanguageCode::Hindi
              : (std::string_view(lg_str) == "hinglish" ? language::LanguageCode::Hinglish
                                                        : language::LanguageCode::English);
      auto res = lang_pipeline->vocabulary_manager().GetByLanguage(lg_str);
      if (res.ok()) {
        for (const auto& v : res.value) {
          add_word(v.canonical, lang_code, v.verified ? -0.4F : -1.2F);
        }
      }
    }
  }

  // Core conversational vocabulary baseline (guaranteed even without external corpus)
  const std::vector<std::pair<std::string, language::LanguageCode>> core_words = {
      {"hello", language::LanguageCode::English},
      {"hi", language::LanguageCode::English},
      {"friday", language::LanguageCode::English},
      {"how", language::LanguageCode::English},
      {"are", language::LanguageCode::English},
      {"you", language::LanguageCode::English},
      {"help", language::LanguageCode::English},
      {"yes", language::LanguageCode::English},
      {"no", language::LanguageCode::English},
      {"why", language::LanguageCode::English},
      {"what", language::LanguageCode::English},
      {"water", language::LanguageCode::English},
      {"light", language::LanguageCode::English},
      {"stop", language::LanguageCode::English},
      {"namaste", language::LanguageCode::Hinglish},
      {"kaise", language::LanguageCode::Hinglish},
      {"theek", language::LanguageCode::Hinglish},
      {"kya", language::LanguageCode::Hinglish},
      {"mujhe", language::LanguageCode::Hinglish},
      {"chahiye", language::LanguageCode::Hinglish},
      {"madad", language::LanguageCode::Hinglish},
      {"paani", language::LanguageCode::Hinglish},
      {"haan", language::LanguageCode::Hinglish},
      {"nahi", language::LanguageCode::Hinglish},
      {"नमस्ते", language::LanguageCode::Hindi},
      {"पानी", language::LanguageCode::Hindi},
      {"मदद", language::LanguageCode::Hindi},
      {"कैसे", language::LanguageCode::Hindi},
      {"ठीक", language::LanguageCode::Hindi},
  };
  for (const auto& [w, l] : core_words) {
    add_word(w, l, -0.5F);
  }

  hmm_.SetLexicon(std::move(entries));
}

RecognitionResult SpeechDecoder::DecodeUtterance(
    const std::vector<MfccExtractor::StaticVector>& mfccs,
    bool is_final) const {
  auto res = hmm_.Decode(mfccs);
  res.is_final = is_final;
  res.is_partial = !is_final;
  return res;
}

}  // namespace friday::stt
