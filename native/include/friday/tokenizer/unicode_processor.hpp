#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace friday::tokenizer {

enum class ScriptType : std::uint8_t {
  Common = 0,
  Latin = 1,
  Devanagari = 2,
  Mixed = 3,
};

struct UnicodeCodePoint {
  std::uint32_t codepoint{0};
  std::size_t byte_offset{0};
  std::uint8_t byte_length{0};
  std::string utf8;
  ScriptType script{ScriptType::Common};
  std::string category;  // letter | vowel | consonant | matra | virama | digit | punct | space | symbol
  bool is_combining{false};
  bool is_matra{false};
  bool is_virama{false};
};

struct GraphemeCluster {
  std::string text;
  std::vector<std::uint32_t> codepoints;
  ScriptType script{ScriptType::Common};
  bool has_combining_or_virama{false};
};

struct WordSpan {
  std::string text;
  std::size_t start_byte{0};
  std::size_t end_byte{0};
  ScriptType script{ScriptType::Common};
  bool is_punctuation{false};
  bool is_number{false};
};

struct NormalizedTextResult {
  std::string original_text;
  std::string normalized_text;
  std::string normalization_version{"norm_v1.0.0"};
  bool modified{false};
  bool has_latin{false};
  bool has_devanagari{false};
  std::uint32_t codepoint_count{0};
  std::uint32_t grapheme_count{0};
};

class UnicodeProcessor {
 public:
  [[nodiscard]] static std::vector<UnicodeCodePoint> DecodeUtf8(std::string_view utf8_text);
  [[nodiscard]] static std::string EncodeUtf8(std::uint32_t codepoint);

  [[nodiscard]] static NormalizedTextResult Normalize(std::string_view utf8_text);
  [[nodiscard]] static std::vector<GraphemeCluster> SegmentGraphemes(std::string_view utf8_text);
  [[nodiscard]] static std::vector<WordSpan> SegmentWords(std::string_view utf8_text);
  [[nodiscard]] static std::vector<std::string> SegmentSentences(std::string_view utf8_text);

  [[nodiscard]] static bool IsValidUtf8(std::string_view utf8_text) noexcept;
  [[nodiscard]] static bool HasMalformedUnicode(std::string_view utf8_text) noexcept;
  [[nodiscard]] static std::string ToLowerAscii(std::string_view text);
  [[nodiscard]] static std::string NormalizeHinglishVariant(std::string_view roman_token);
  [[nodiscard]] static std::string NormalizePronunciationKey(std::string_view text);
  [[nodiscard]] static ScriptType DetectDominantScript(std::string_view utf8_text) noexcept;
  [[nodiscard]] static const char* ScriptName(ScriptType script) noexcept;

  [[nodiscard]] static bool IsDevanagariCodePoint(std::uint32_t cp) noexcept;
  [[nodiscard]] static bool IsDevanagariConsonant(std::uint32_t cp) noexcept;
  [[nodiscard]] static bool IsDevanagariMatra(std::uint32_t cp) noexcept;
  [[nodiscard]] static bool IsCombiningMark(std::uint32_t cp) noexcept;
};

}  // namespace friday::tokenizer
