#include "friday/tts/text_normalizer.hpp"

#include <array>
#include <cctype>
#include <string>
#include <vector>

namespace friday::tts {

namespace {

std::string NumberToWordsEn(int n) {
  static constexpr std::array<const char*, 20> kOnes = {
      "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine",
      "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen",
      "seventeen", "eighteen", "nineteen"};
  static constexpr std::array<const char*, 10> kTens = {
      "", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"};
  if (n < 0) return "minus " + NumberToWordsEn(-n);
  if (n < 20) return kOnes[static_cast<std::size_t>(n)];
  if (n < 100) {
    const int t = n / 10;
    const int r = n % 10;
    return r == 0 ? std::string(kTens[static_cast<std::size_t>(t)])
                  : std::string(kTens[static_cast<std::size_t>(t)]) + " " +
                        kOnes[static_cast<std::size_t>(r)];
  }
  if (n < 1000) {
    const int h = n / 100;
    const int r = n % 100;
    return r == 0 ? std::string(kOnes[static_cast<std::size_t>(h)]) + " hundred"
                  : std::string(kOnes[static_cast<std::size_t>(h)]) + " hundred " +
                        NumberToWordsEn(r);
  }
  return std::to_string(n);
}

std::string DigitToHindiRoman(char d) {
  switch (d) {
    case '0': return "shunya";
    case '1': return "ek";
    case '2': return "do";
    case '3': return "teen";
    case '4': return "chaar";
    case '5': return "paanch";
    case '6': return "chhah";
    case '7': return "saat";
    case '8': return "aath";
    case '9': return "nau";
    default: return "";
  }
}

void ReplaceAll(std::string& s, std::string_view from, std::string_view to) {
  std::size_t pos = 0U;
  while ((pos = s.find(from, pos)) != std::string::npos) {
    s.replace(pos, from.size(), to);
    pos += to.size();
  }
}

}  // namespace

std::string TextNormalizer::ConvertDevanagariDigitsToAscii(std::string_view text) {
  const auto cps = tokenizer::UnicodeProcessor::DecodeUtf8(text);
  std::string out;
  out.reserve(text.size());
  for (const auto& uc : cps) {
    const std::uint32_t cp = uc.codepoint;
    if (cp >= 0x0966U && cp <= 0x096FU) {
      out.push_back(static_cast<char>('0' + static_cast<int>(cp - 0x0966U)));
    } else {
      out += tokenizer::UnicodeProcessor::EncodeUtf8(cp);
    }
  }
  return out;
}

std::string TextNormalizer::ExpandAsciiDigits(std::string_view digits,
                                              language::LanguageCode lang) {
  if (digits.empty()) return {};
  if (digits.size() <= 3U && lang == language::LanguageCode::English) {
    int val = 0;
    for (char c : digits) {
      val = val * 10 + (c - '0');
    }
    return NumberToWordsEn(val);
  }
  std::string out;
  for (std::size_t i = 0; i < digits.size(); ++i) {
    if (i > 0U) out.push_back(' ');
    if (lang == language::LanguageCode::Hindi || lang == language::LanguageCode::Hinglish) {
      out += DigitToHindiRoman(digits[i]);
    } else {
      out += NumberToWordsEn(digits[i] - '0');
    }
  }
  return out;
}

std::string TextNormalizer::NormalizeForSpeech(std::string_view text,
                                                 language::LanguageCode lang) const {
  std::string work = tokenizer::UnicodeProcessor::Normalize(text).normalized_text;
  work = ConvertDevanagariDigitsToAscii(work);

  // Common spoken expansions
  ReplaceAll(work, "FRIDAY", "Friday");
  ReplaceAll(work, "AI", "A I");
  ReplaceAll(work, "STT", "S T T");
  ReplaceAll(work, "TTS", "T T S");
  ReplaceAll(work, "Dr.", "Doctor");
  ReplaceAll(work, "Mr.", "Mister");
  ReplaceAll(work, "Mrs.", "Missus");
  ReplaceAll(work, "Ms.", "Miss");
  ReplaceAll(work, "%", " percent");
  ReplaceAll(work, "&", " and ");
  // Devanagari danda (।) and double danda (॥) -> sentence pause marker
  ReplaceAll(work, "॥", ".");
  ReplaceAll(work, "।", ".");

  // Expand numeric runs
  std::string expanded;
  expanded.reserve(work.size() + 16U);
  for (std::size_t i = 0; i < work.size();) {
    const auto c = static_cast<unsigned char>(work[i]);
    if (std::isdigit(c)) {
      std::size_t j = i;
      while (j < work.size() && std::isdigit(static_cast<unsigned char>(work[j]))) {
        ++j;
      }
      if (!expanded.empty() && expanded.back() != ' ') expanded.push_back(' ');
      expanded += ExpandAsciiDigits(std::string_view(work).substr(i, j - i), lang);
      if (j < work.size() && work[j] != ' ') expanded.push_back(' ');
      i = j;
    } else {
      expanded.push_back(work[i]);
      ++i;
    }
  }

  // Collapse consecutive spaces cleanly
  std::string final_out;
  final_out.reserve(expanded.size());
  bool prev_space = true;
  for (char ch : expanded) {
    if (std::isspace(static_cast<unsigned char>(ch))) {
      if (!prev_space) {
        final_out.push_back(' ');
        prev_space = true;
      }
    } else {
      final_out.push_back(ch);
      prev_space = false;
    }
  }
  while (!final_out.empty() && final_out.back() == ' ') {
    final_out.pop_back();
  }
  return final_out;
}

}  // namespace friday::tts
