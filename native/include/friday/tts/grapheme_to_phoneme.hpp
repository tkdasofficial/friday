#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "friday/language/language_engine.hpp"
#include "friday/stt/phoneme_inventory.hpp"

namespace friday::tts {

struct PhonemeTokenItem {
  std::uint16_t phoneme_id{0};
  std::string symbol;
  bool stressed{false};
  bool sentence_final{false};
  bool comma_pause{false};
  bool question_boundary{false};
  language::LanguageCode source_lang{language::LanguageCode::English};
};

// Original multi-lingual Grapheme-to-Phoneme converter for English, Hindi (Devanagari),
// and Hinglish (Romanized Hindi + English code-switching).
class GraphemeToPhoneme {
 public:
  explicit GraphemeToPhoneme(const stt::PhonemeInventory& inventory);

  [[nodiscard]] std::vector<PhonemeTokenItem> Convert(std::string_view normalized_text,
                                                      language::LanguageCode lang_hint) const;

 private:
  void ConvertEnglishWord(std::string_view lower_word, bool stressed_word,
                          std::vector<PhonemeTokenItem>& out) const;
  void ConvertHinglishWord(std::string_view lower_word, bool stressed_word,
                           std::vector<PhonemeTokenItem>& out) const;
  void ConvertDevanagariWord(std::string_view utf8_word,
                             std::vector<PhonemeTokenItem>& out) const;
  void AppendSymbol(std::string_view sym, bool stressed, language::LanguageCode lang,
                    std::vector<PhonemeTokenItem>& out) const;

  const stt::PhonemeInventory& inventory_;
};

}  // namespace friday::tts
