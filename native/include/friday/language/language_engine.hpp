#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "friday/core/status.hpp"

namespace friday::language {

enum class LanguageCode : std::uint8_t {
  English = 0,
  Hindi = 1,
  Hinglish = 2,
  Unknown = 3,
};

struct NormalizedUtterance {
  std::string normalized_text;
  LanguageCode detected_language{LanguageCode::English};
  bool has_devanagari{false};
  bool has_latin{false};
  std::vector<std::uint32_t> token_ids;
};

// Lightweight custom text normalizer, Hindi/English/Hinglish identifier, deterministic
// byte-level/subword vocabulary tokenizer baseline, and mechanical output grammar validator.
class LanguageEngine {
 public:
  [[nodiscard]] NormalizedUtterance ProcessInput(std::string_view utf8_text) const;
  [[nodiscard]] LanguageCode IdentifyLanguage(std::string_view utf8_text) const noexcept;
  [[nodiscard]] std::vector<std::uint32_t> Tokenize(std::string_view utf8_text) const;
  [[nodiscard]] core::Status ValidateOutputStructure(std::string_view candidate,
                                                     LanguageCode expected_lang) const;

  [[nodiscard]] static std::string LanguageTag(LanguageCode code) noexcept;
};

}  // namespace friday::language
