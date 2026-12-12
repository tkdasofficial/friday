#include "friday/language/language_engine.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace friday::language {

namespace {

[[nodiscard]] bool ContainsDevanagariUtf8(std::string_view text) noexcept {
  // Devanagari Unicode block U+0900..U+097F encodes in UTF-8 starting with 0xE0 0xA4..0xA5
  for (std::size_t i = 0; i + 2 < text.size(); ++i) {
    const auto b0 = static_cast<unsigned char>(text[i]);
    const auto b1 = static_cast<unsigned char>(text[i + 1]);
    if (b0 == 0xE0U && (b1 == 0xA4U || b1 == 0xA5U)) {
      return true;
    }
  }
  return false;
}

[[nodiscard]] bool ContainsLatinAscii(std::string_view text) noexcept {
  return std::any_of(text.begin(), text.end(), [](unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
  });
}

[[nodiscard]] bool ContainsHinglishLexicon(std::string_view text) noexcept {
  std::string lower(text);
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  constexpr std::array<std::string_view, 10> kWords = {
      "namaste", "kaise", "kya", "haan", "nahi", "theek", "aap", "tum", "samajh", "baat",
  };
  for (const auto w : kWords) {
    if (lower.find(w) != std::string::npos) {
      return true;
    }
  }
  return false;
}

}  // namespace

LanguageCode LanguageEngine::IdentifyLanguage(std::string_view utf8_text) const noexcept {
  if (utf8_text.empty()) {
    return LanguageCode::Unknown;
  }
  const bool dev = ContainsDevanagariUtf8(utf8_text);
  const bool lat = ContainsLatinAscii(utf8_text);
  if (dev && lat) {
    return LanguageCode::Hinglish;
  }
  if (dev) {
    return LanguageCode::Hindi;
  }
  if (lat) {
    return ContainsHinglishLexicon(utf8_text) ? LanguageCode::Hinglish : LanguageCode::English;
  }
  return LanguageCode::Unknown;
}

std::vector<std::uint32_t> LanguageEngine::Tokenize(std::string_view utf8_text) const {
  // Deterministic UTF-8 byte-level baseline IDs [256 + byte] so IDs remain stable (FRD-LANG-014)
  std::vector<std::uint32_t> tokens;
  tokens.reserve(utf8_text.size());
  for (unsigned char c : utf8_text) {
    tokens.push_back(256U + static_cast<std::uint32_t>(c));
  }
  return tokens;
}

NormalizedUtterance LanguageEngine::ProcessInput(std::string_view utf8_text) const {
  NormalizedUtterance out{};
  out.normalized_text.reserve(utf8_text.size());

  bool prev_space = true;
  for (unsigned char c : utf8_text) {
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      if (!prev_space) {
        out.normalized_text.push_back(' ');
        prev_space = true;
      }
    } else {
      out.normalized_text.push_back(static_cast<char>(c));
      prev_space = false;
    }
  }
  if (!out.normalized_text.empty() && out.normalized_text.back() == ' ') {
    out.normalized_text.pop_back();
  }

  out.has_devanagari = ContainsDevanagariUtf8(out.normalized_text);
  out.has_latin = ContainsLatinAscii(out.normalized_text);
  out.detected_language = IdentifyLanguage(out.normalized_text);
  out.token_ids = Tokenize(out.normalized_text);
  return out;
}

core::Status LanguageEngine::ValidateOutputStructure(std::string_view candidate,
                                                     LanguageCode /*expected_lang*/) const {
  if (candidate.empty()) {
    return core::Status::Error(core::ErrorCode::RuleViolation, "Candidate output is empty");
  }
  if (candidate.find("  ") != std::string_view::npos) {
    return core::Status::Error(core::ErrorCode::RuleViolation, "Double space in output");
  }
  return core::Status::Ok();
}

std::string LanguageEngine::LanguageTag(LanguageCode code) noexcept {
  switch (code) {
    case LanguageCode::English:
      return "en";
    case LanguageCode::Hindi:
      return "hi";
    case LanguageCode::Hinglish:
      return "hinglish";
    case LanguageCode::Unknown:
      return "unknown";
  }
  return "unknown";
}

}  // namespace friday::language
