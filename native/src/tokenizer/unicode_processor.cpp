#include "friday/tokenizer/unicode_processor.hpp"

#include <algorithm>
#include <cctype>
#include <unordered_map>

namespace friday::tokenizer {

namespace {

bool IsAsciiSpace(std::uint32_t cp) noexcept {
  return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == 0x00A0U;
}

bool IsPunctCodePoint(std::uint32_t cp) noexcept {
  if (cp < 128U) {
    return std::ispunct(static_cast<unsigned char>(cp)) != 0;
  }
  return cp == 0x0964U || cp == 0x0965U ||  // Devanagari danda / double danda
         cp == 0x2013U || cp == 0x2014U ||  // en/em dash
         cp == 0x2018U || cp == 0x2019U || cp == 0x201CU || cp == 0x201DU ||
         cp == 0x2026U;
}

bool IsDigitCodePoint(std::uint32_t cp) noexcept {
  return (cp >= '0' && cp <= '9') || (cp >= 0x0966U && cp <= 0x096FU);
}

// Decompose precomposed Devanagari Nukta letters to Base + U+093C (canonical NFC/NFD bridge)
// or normalize common presentation quirks safely. Keeping NFC precomposed nukta forms
// (U+0958..U+095F) canonicalized from Base + U+093C preserves visual identity cleanly.
std::uint32_t FoldDevanagariNuktaPair(std::uint32_t base, std::uint32_t next) noexcept {
  if (next != 0x093CU) return 0;
  switch (base) {
    case 0x0915U: return 0x0958U;  // क़
    case 0x0916U: return 0x0959U;  // ख़
    case 0x0917U: return 0x095AU;  // ग़
    case 0x091CU: return 0x095BU;  // ज़
    case 0x0921U: return 0x095CU;  // ड़
    case 0x0922U: return 0x095DU;  // ढ़
    case 0x092BU: return 0x095EU;  // फ़
    case 0x092FU: return 0x095FU;  // य़
    default: return 0;
  }
}

std::string ClassifyCodePoint(std::uint32_t cp) {
  if (IsAsciiSpace(cp)) return "space";
  if (IsDigitCodePoint(cp)) return "digit";
  if (IsPunctCodePoint(cp)) return "punct";
  if (cp == 0x094DU) return "virama";
  if (UnicodeProcessor::IsDevanagariMatra(cp)) return "matra";
  if (UnicodeProcessor::IsCombiningMark(cp)) return "combining";
  if (UnicodeProcessor::IsDevanagariConsonant(cp)) return "consonant";
  if ((cp >= 0x0904U && cp <= 0x0914U) || cp == 'A' || cp == 'E' || cp == 'I' || cp == 'O' ||
      cp == 'U' || cp == 'a' || cp == 'e' || cp == 'i' || cp == 'o' || cp == 'u') {
    return "vowel";
  }
  if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') ||
      UnicodeProcessor::IsDevanagariCodePoint(cp)) {
    return "consonant";
  }
  return "symbol";
}

}  // namespace

bool UnicodeProcessor::IsDevanagariCodePoint(std::uint32_t cp) noexcept {
  return (cp >= 0x0900U && cp <= 0x097FU) || (cp >= 0xA8E0U && cp <= 0xA8FFU);
}

bool UnicodeProcessor::IsDevanagariConsonant(std::uint32_t cp) noexcept {
  return (cp >= 0x0915U && cp <= 0x0939U) || (cp >= 0x0958U && cp <= 0x095FU);
}

bool UnicodeProcessor::IsDevanagariMatra(std::uint32_t cp) noexcept {
  return (cp >= 0x093AU && cp <= 0x093BU) || (cp >= 0x093EU && cp <= 0x094CU) ||
         (cp >= 0x094EU && cp <= 0x094FU) || (cp >= 0x0955U && cp <= 0x0957U) ||
         (cp >= 0x0962U && cp <= 0x0963U) || (cp >= 0x0900U && cp <= 0x0903U) ||
         cp == 0x093CU;
}

bool UnicodeProcessor::IsCombiningMark(std::uint32_t cp) noexcept {
  return IsDevanagariMatra(cp) || cp == 0x094DU || (cp >= 0x0300U && cp <= 0x036FU) ||
         cp == 0x200DU;  // ZWJ for half-forms
}

std::string UnicodeProcessor::EncodeUtf8(std::uint32_t cp) {
  std::string out;
  if (cp <= 0x7FU) {
    out.push_back(static_cast<char>(cp));
  } else if (cp <= 0x7FFU) {
    out.push_back(static_cast<char>(0xC0U | (cp >> 6U)));
    out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
  } else if (cp <= 0xFFFFU) {
    out.push_back(static_cast<char>(0xE0U | (cp >> 12U)));
    out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
    out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
  } else if (cp <= 0x10FFFFU) {
    out.push_back(static_cast<char>(0xF0U | (cp >> 18U)));
    out.push_back(static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU)));
    out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
    out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
  } else {
    return "\xEF\xBF\xBD";  // U+FFFD
  }
  return out;
}

std::vector<UnicodeCodePoint> UnicodeProcessor::DecodeUtf8(std::string_view utf8_text) {
  std::vector<UnicodeCodePoint> out;
  std::size_t i = 0;
  while (i < utf8_text.size()) {
    const auto b0 = static_cast<unsigned char>(utf8_text[i]);
    std::uint32_t cp = 0xFFFDU;
    std::uint8_t len = 1;

    if (b0 < 0x80U) {
      cp = b0;
      len = 1;
    } else if ((b0 & 0xE0U) == 0xC0U && i + 1 < utf8_text.size()) {
      const auto b1 = static_cast<unsigned char>(utf8_text[i + 1]);
      if ((b1 & 0xC0U) == 0x80U) {
        cp = ((static_cast<std::uint32_t>(b0) & 0x1FU) << 6U) | (b1 & 0x3FU);
        len = (cp >= 0x80U) ? 2 : 1;
        if (cp < 0x80U) cp = 0xFFFDU;
      }
    } else if ((b0 & 0xF0U) == 0xE0U && i + 2 < utf8_text.size()) {
      const auto b1 = static_cast<unsigned char>(utf8_text[i + 1]);
      const auto b2 = static_cast<unsigned char>(utf8_text[i + 2]);
      if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U) {
        cp = ((static_cast<std::uint32_t>(b0) & 0x0FU) << 12U) |
             ((static_cast<std::uint32_t>(b1) & 0x3FU) << 6U) | (b2 & 0x3FU);
        len = (cp >= 0x800U) ? 3 : 1;
        if (cp < 0x800U) cp = 0xFFFDU;
      }
    } else if ((b0 & 0xF8U) == 0xF0U && i + 3 < utf8_text.size()) {
      const auto b1 = static_cast<unsigned char>(utf8_text[i + 1]);
      const auto b2 = static_cast<unsigned char>(utf8_text[i + 2]);
      const auto b3 = static_cast<unsigned char>(utf8_text[i + 3]);
      if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U && (b3 & 0xC0U) == 0x80U) {
        cp = ((static_cast<std::uint32_t>(b0) & 0x07U) << 18U) |
             ((static_cast<std::uint32_t>(b1) & 0x3FU) << 12U) |
             ((static_cast<std::uint32_t>(b2) & 0x3FU) << 6U) | (b3 & 0x3FU);
        len = (cp >= 0x10000U && cp <= 0x10FFFFU) ? 4 : 1;
        if (cp < 0x10000U || cp > 0x10FFFFU) cp = 0xFFFDU;
      }
    }

    ScriptType sc = ScriptType::Common;
    if (IsDevanagariCodePoint(cp)) {
      sc = ScriptType::Devanagari;
    } else if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') ||
               (cp >= 0x00C0U && cp <= 0x024FU)) {
      sc = ScriptType::Latin;
    }

    UnicodeCodePoint ucp{};
    ucp.codepoint = cp;
    ucp.byte_offset = i;
    ucp.byte_length = len;
    ucp.utf8 = (cp == 0xFFFDU && len == 1 && b0 >= 0x80U) ? std::string("\xEF\xBF\xBD")
                                                         : std::string(utf8_text.substr(i, len));
    ucp.script = sc;
    ucp.category = ClassifyCodePoint(cp);
    ucp.is_combining = IsCombiningMark(cp);
    ucp.is_matra = IsDevanagariMatra(cp);
    ucp.is_virama = (cp == 0x094DU);
    out.push_back(std::move(ucp));

    i += len;
  }
  return out;
}

NormalizedTextResult UnicodeProcessor::Normalize(std::string_view utf8_text) {
  NormalizedTextResult res{};
  res.original_text = std::string(utf8_text);
  auto cps = DecodeUtf8(utf8_text);

  std::string norm;
  norm.reserve(utf8_text.size());
  bool prev_space = true;

  for (std::size_t i = 0; i < cps.size(); ++i) {
    const auto cp = cps[i].codepoint;
    // Strip BOM or zero-width non-joiner/joiner outside Devanagari conjuncts
    if (cp == 0xFEFFU) {
      res.modified = true;
      continue;
    }
    if (cp == 0x200BU || cp == 0x200CU) {
      res.modified = true;
      continue;
    }
    if (IsAsciiSpace(cp)) {
      if (!prev_space) {
        norm.push_back(' ');
        prev_space = true;
      }
      if (cp != ' ') res.modified = true;
      continue;
    }
    prev_space = false;

    // Smart typographic quotes/dashes to ASCII equivalents
    if (cp == 0x2018U || cp == 0x2019U) {
      norm.push_back('\'');
      res.modified = true;
      continue;
    }
    if (cp == 0x201CU || cp == 0x201DU) {
      norm.push_back('"');
      res.modified = true;
      continue;
    }

    // NFC canonicalization for decomposed Devanagari Nukta
    if (i + 1 < cps.size()) {
      const std::uint32_t precomposed = FoldDevanagariNuktaPair(cp, cps[i + 1].codepoint);
      if (precomposed != 0) {
        norm += EncodeUtf8(precomposed);
        res.has_devanagari = true;
        res.modified = true;
        ++i;
        continue;
      }
    }

    if (cps[i].script == ScriptType::Devanagari) res.has_devanagari = true;
    if (cps[i].script == ScriptType::Latin) res.has_latin = true;
    norm += cps[i].utf8;
  }

  if (!norm.empty() && norm.back() == ' ') {
    norm.pop_back();
    res.modified = true;
  }
  if (norm != res.original_text) {
    res.modified = true;
  }

  res.normalized_text = std::move(norm);
  res.codepoint_count = static_cast<std::uint32_t>(DecodeUtf8(res.normalized_text).size());
  res.grapheme_count = static_cast<std::uint32_t>(SegmentGraphemes(res.normalized_text).size());
  return res;
}

std::vector<GraphemeCluster> UnicodeProcessor::SegmentGraphemes(std::string_view utf8_text) {
  const auto cps = DecodeUtf8(utf8_text);
  std::vector<GraphemeCluster> clusters;
  std::size_t i = 0;

  while (i < cps.size()) {
    GraphemeCluster cl{};
    cl.text += cps[i].utf8;
    cl.codepoints.push_back(cps[i].codepoint);
    cl.script = cps[i].script;
    ++i;

    while (i < cps.size()) {
      const auto next_cp = cps[i].codepoint;
      if (next_cp == 0x094DU) {
        // Devanagari Virama: binds into cluster AND forms conjunct if followed by consonant.
        cl.text += cps[i].utf8;
        cl.codepoints.push_back(next_cp);
        cl.has_combining_or_virama = true;
        ++i;
        if (i < cps.size() && IsDevanagariConsonant(cps[i].codepoint)) {
          cl.text += cps[i].utf8;
          cl.codepoints.push_back(cps[i].codepoint);
          ++i;
          continue;
        }
        continue;
      }
      if (IsCombiningMark(next_cp)) {
        cl.text += cps[i].utf8;
        cl.codepoints.push_back(next_cp);
        cl.has_combining_or_virama = true;
        ++i;
        continue;
      }
      break;
    }
    clusters.push_back(std::move(cl));
  }

  return clusters;
}

std::vector<WordSpan> UnicodeProcessor::SegmentWords(std::string_view utf8_text) {
  const auto cps = DecodeUtf8(utf8_text);
  std::vector<WordSpan> words;
  std::size_t i = 0;

  while (i < cps.size()) {
    if (IsAsciiSpace(cps[i].codepoint)) {
      ++i;
      continue;
    }
    if (IsPunctCodePoint(cps[i].codepoint)) {
      WordSpan w{};
      w.text = cps[i].utf8;
      w.start_byte = cps[i].byte_offset;
      w.end_byte = cps[i].byte_offset + cps[i].byte_length;
      w.script = cps[i].script;
      w.is_punctuation = true;
      words.push_back(std::move(w));
      ++i;
      continue;
    }

    WordSpan w{};
    w.start_byte = cps[i].byte_offset;
    bool has_dev = false;
    bool has_lat = false;
    bool all_digits = true;

    while (i < cps.size() && !IsAsciiSpace(cps[i].codepoint)) {
      const auto cp = cps[i].codepoint;
      // Keep internal apostrophe/hyphen only if surrounded by letters (e.g. don't, part-whole)
      if ((cp == '\'' || cp == '-') && !w.text.empty() && i + 1 < cps.size() &&
          !IsAsciiSpace(cps[i + 1].codepoint) && !IsPunctCodePoint(cps[i + 1].codepoint)) {
        w.text += cps[i].utf8;
        w.end_byte = cps[i].byte_offset + cps[i].byte_length;
        all_digits = false;
        ++i;
        continue;
      }
      if (IsPunctCodePoint(cp)) {
        break;
      }
      w.text += cps[i].utf8;
      w.end_byte = cps[i].byte_offset + cps[i].byte_length;
      if (cps[i].script == ScriptType::Devanagari) has_dev = true;
      if (cps[i].script == ScriptType::Latin) has_lat = true;
      if (!IsDigitCodePoint(cp)) all_digits = false;
      ++i;
    }

    w.is_number = all_digits && !w.text.empty();
    if (has_dev && has_lat) w.script = ScriptType::Mixed;
    else if (has_dev) w.script = ScriptType::Devanagari;
    else if (has_lat) w.script = ScriptType::Latin;
    else w.script = ScriptType::Common;

    if (!w.text.empty()) {
      words.push_back(std::move(w));
    }
  }

  return words;
}

std::vector<std::string> UnicodeProcessor::SegmentSentences(std::string_view utf8_text) {
  std::vector<std::string> sentences;
  const auto cps = DecodeUtf8(utf8_text);
  std::string current;

  auto flush = [&]() {
    auto norm = Normalize(current);
    if (!norm.normalized_text.empty()) {
      sentences.push_back(std::move(norm.normalized_text));
    }
    current.clear();
  };

  for (std::size_t i = 0; i < cps.size(); ++i) {
    const auto cp = cps[i].codepoint;
    current += cps[i].utf8;
    const bool terminal =
        (cp == '.' || cp == '?' || cp == '!' || cp == 0x0964U || cp == 0x0965U);
    if (terminal) {
      // Peek for closing quotes or space/EOF
      if (i + 1 == cps.size() || IsAsciiSpace(cps[i + 1].codepoint)) {
        flush();
      }
    }
  }
  if (!current.empty()) {
    flush();
  }
  return sentences;
}

bool UnicodeProcessor::IsValidUtf8(std::string_view utf8_text) noexcept {
  std::size_t i = 0;
  while (i < utf8_text.size()) {
    const auto b0 = static_cast<unsigned char>(utf8_text[i]);
    if (b0 < 0x80U) {
      ++i;
      continue;
    }
    if ((b0 & 0xE0U) == 0xC0U) {
      if (i + 1 >= utf8_text.size()) return false;
      const auto b1 = static_cast<unsigned char>(utf8_text[i + 1]);
      if ((b1 & 0xC0U) != 0x80U) return false;
      const std::uint32_t cp =
          ((static_cast<std::uint32_t>(b0) & 0x1FU) << 6U) | (b1 & 0x3FU);
      if (cp < 0x80U) return false;
      i += 2;
      continue;
    }
    if ((b0 & 0xF0U) == 0xE0U) {
      if (i + 2 >= utf8_text.size()) return false;
      const auto b1 = static_cast<unsigned char>(utf8_text[i + 1]);
      const auto b2 = static_cast<unsigned char>(utf8_text[i + 2]);
      if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U) return false;
      const std::uint32_t cp =
          ((static_cast<std::uint32_t>(b0) & 0x0FU) << 12U) |
          ((static_cast<std::uint32_t>(b1) & 0x3FU) << 6U) | (b2 & 0x3FU);
      if (cp < 0x800U || (cp >= 0xD800U && cp <= 0xDFFFU)) return false;
      i += 3;
      continue;
    }
    if ((b0 & 0xF8U) == 0xF0U) {
      if (i + 3 >= utf8_text.size()) return false;
      const auto b1 = static_cast<unsigned char>(utf8_text[i + 1]);
      const auto b2 = static_cast<unsigned char>(utf8_text[i + 2]);
      const auto b3 = static_cast<unsigned char>(utf8_text[i + 3]);
      if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U || (b3 & 0xC0U) != 0x80U) {
        return false;
      }
      const std::uint32_t cp =
          ((static_cast<std::uint32_t>(b0) & 0x07U) << 18U) |
          ((static_cast<std::uint32_t>(b1) & 0x3FU) << 12U) |
          ((static_cast<std::uint32_t>(b2) & 0x3FU) << 6U) | (b3 & 0x3FU);
      if (cp < 0x10000U || cp > 0x10FFFFU) return false;
      i += 4;
      continue;
    }
    return false;
  }
  return true;
}

bool UnicodeProcessor::HasMalformedUnicode(std::string_view utf8_text) noexcept {
  if (!IsValidUtf8(utf8_text)) return true;
  // Detect explicit U+FFFD replacement character bytes (EF BF BD)
  return utf8_text.find("\xEF\xBF\xBD") != std::string_view::npos;
}

std::string UnicodeProcessor::ToLowerAscii(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

std::string UnicodeProcessor::NormalizeHinglishVariant(std::string_view roman_token) {
  const std::string lower = ToLowerAscii(roman_token);
  static const std::unordered_map<std::string, std::string> kVariants = {
      {"pani", "paani"},         {"paani", "paani"},       {"paanee", "paani"},
      {"chaahiye", "chahiye"},   {"chahie", "chahiye"},    {"chahiye", "chahiye"},
      {"namastey", "namaste"},   {"nmste", "namaste"},     {"namaste", "namaste"},
      {"kaise", "kaise"},        {"kese", "kaise"},        {"kaese", "kaise"},
      {"theek", "theek"},        {"thik", "theek"},        {"theak", "theek"},
      {"kaha", "kahan"},         {"kahaan", "kahan"},      {"kahan", "kahan"},
      {"kyaa", "kya"},           {"kya", "kya"},
      {"kyu", "kyun"},           {"kyon", "kyun"},         {"kyun", "kyun"},
      {"kyuki", "kyunki"},       {"kyonki", "kyunki"},     {"kyunki", "kyunki"},
      {"nahin", "nahi"},         {"nhi", "nahi"},          {"naheen", "nahi"},
      {"haan", "haan"},          {"han", "haan"},          {"haa", "haan"},
      {"acha", "achha"},         {"accha", "achha"},       {"achha", "achha"},
      {"achaa", "achha"},
      {"zarur", "zaroor"},       {"jarur", "zaroor"},      {"jaroor", "zaroor"},
      {"zaroor", "zaroor"},
      {"mjhe", "mujhe"},         {"mujhey", "mujhe"},      {"mujhe", "mujhe"},
      {"tmhara", "tumhara"},     {"tumhaara", "tumhara"},  {"tumhara", "tumhara"},
      {"krna", "karna"},         {"karnaa", "karna"},      {"karna", "karna"},
      {"krunga", "karunga"},     {"karoonga", "karunga"},  {"karunga", "karunga"},
      {"madat", "madad"},        {"madad", "madad"},
      {"btao", "batao"},         {"bataao", "batao"},      {"batao", "batao"},
      {"smjhao", "samjhao"},     {"samjhaao", "samjhao"},  {"samjhao", "samjhao"},
      {"shukria", "shukriya"},   {"shukriyaa", "shukriya"},
      {"bahot", "bahut"},        {"bhaut", "bahut"},       {"bohot", "bahut"},
      {"jyada", "zyada"},        {"jada", "zyada"},        {"zyada", "zyada"},
      {"thora", "thoda"},        {"thodaa", "thoda"},      {"thoda", "thoda"},
      {"abhee", "abhi"},         {"abi", "abhi"},          {"abhi", "abhi"},
      {"pahle", "pehle"},        {"pehle", "pehle"},       {"phle", "pehle"},
      {"dhost", "dost"},         {"yar", "yaar"},          {"yaar", "yaar"},
      {"bilkull", "bilkul"},     {"bilkul", "bilkul"},
      {"sahi", "sahi"},          {"sahee", "sahi"},
      {"galat", "galat"},        {"ghalat", "galat"},
  };
  auto it = kVariants.find(lower);
  if (it != kVariants.end()) {
    return it->second;
  }
  return lower;
}

std::string UnicodeProcessor::NormalizePronunciationKey(std::string_view text) {
  std::string clean;
  clean.reserve(text.size());
  for (unsigned char ch : text) {
    if (ch == '/' || ch == '\'' || ch == '-' || ch == ' ' || ch == '.') continue;
    if (ch < 128U) {
      clean.push_back(static_cast<char>(std::tolower(ch)));
    }
  }
  if (clean.empty()) return "";

  std::string folded;
  folded.reserve(clean.size());
  for (std::size_t i = 0; i < clean.size(); ++i) {
    const char c = clean[i];
    const char next = (i + 1 < clean.size()) ? clean[i + 1] : '\0';
    // Collapse common aspirated/digraph & long vowel orthography variants
    if (c == 'p' && next == 'h') {
      folded.push_back('f');
      ++i;
      continue;
    }
    if (c == 's' && next == 'h') {
      folded.push_back('s');
      ++i;
      continue;
    }
    if (c == 't' && next == 'h') {
      folded.push_back('t');
      ++i;
      continue;
    }
    if (c == 'd' && next == 'h') {
      folded.push_back('d');
      ++i;
      continue;
    }
    if (c == 'k' && next == 'h') {
      folded.push_back('k');
      ++i;
      continue;
    }
    if (c == 'g' && next == 'h') {
      folded.push_back('g');
      ++i;
      continue;
    }
    if (c == 'b' && next == 'h') {
      folded.push_back('b');
      ++i;
      continue;
    }
    if (c == 'c' && next == 'h') {
      folded.push_back('c');
      ++i;
      continue;
    }
    if (c == 'e' && next == 'e') {
      if (folded.empty() || folded.back() != 'i') folded.push_back('i');
      ++i;
      continue;
    }
    if (c == 'o' && next == 'o') {
      if (folded.empty() || folded.back() != 'u') folded.push_back('u');
      ++i;
      continue;
    }
    char norm_c = c;
    if (norm_c == 'q') norm_c = 'k';
    else if (norm_c == 'w') norm_c = 'v';
    else if (norm_c == 'z') norm_c = 'j';
    else if (norm_c == 'y') norm_c = 'i';
    // Deduplicate adjacent identical consonants/vowels
    if (!folded.empty() && folded.back() == norm_c) {
      continue;
    }
    folded.push_back(norm_c);
  }
  return folded;
}

ScriptType UnicodeProcessor::DetectDominantScript(std::string_view utf8_text) noexcept {
  const auto cps = DecodeUtf8(utf8_text);
  bool dev = false;
  bool lat = false;
  for (const auto& c : cps) {
    if (c.script == ScriptType::Devanagari) dev = true;
    else if (c.script == ScriptType::Latin) lat = true;
  }
  if (dev && lat) return ScriptType::Mixed;
  if (dev) return ScriptType::Devanagari;
  if (lat) return ScriptType::Latin;
  return ScriptType::Common;
}

const char* UnicodeProcessor::ScriptName(ScriptType script) noexcept {
  switch (script) {
    case ScriptType::Common: return "Common";
    case ScriptType::Latin: return "Latin";
    case ScriptType::Devanagari: return "Devanagari";
    case ScriptType::Mixed: return "Mixed";
  }
  return "Common";
}

}  // namespace friday::tokenizer
