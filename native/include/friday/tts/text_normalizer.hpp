#pragma once

#include <string>
#include <string_view>

#include "friday/language/language_engine.hpp"
#include "friday/tokenizer/unicode_processor.hpp"

namespace friday::tts {

// Normalizes English, Hindi (Devanagari), and Hinglish internal response text into
// speakable normalized tokens with expanded numbers, abbreviations, and sentence-pause tags.
class TextNormalizer {
 public:
  TextNormalizer() = default;

  [[nodiscard]] std::string NormalizeForSpeech(std::string_view text,
                                               language::LanguageCode lang) const;

 private:
  [[nodiscard]] static std::string ExpandAsciiDigits(std::string_view digits,
                                                     language::LanguageCode lang);
  [[nodiscard]] static std::string ConvertDevanagariDigitsToAscii(std::string_view text);
};

}  // namespace friday::tts
