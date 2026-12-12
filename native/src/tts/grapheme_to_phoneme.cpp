#include "friday/tts/grapheme_to_phoneme.hpp"

#include <algorithm>
#include <cctype>
#include <unordered_map>

#include "friday/tokenizer/unicode_processor.hpp"

namespace friday::tts {

namespace {

bool IsVowelChar(char c) noexcept {
  return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u';
}

bool IsDevanagariConsonant(char32_t cp) noexcept {
  return (cp >= 0x0915U && cp <= 0x0939U) || (cp >= 0x0958U && cp <= 0x095FU);
}

bool IsDevanagariIndepVowel(char32_t cp) noexcept {
  return cp >= 0x0905U && cp <= 0x0914U;
}

bool IsDevanagariMatra(char32_t cp) noexcept {
  return cp >= 0x093EU && cp <= 0x094CU;
}

const std::unordered_map<std::string_view, std::vector<std::string_view>>& EnglishLexicon() {
  static const std::unordered_map<std::string_view, std::vector<std::string_view>> kLex = {
      {"friday", {"F", "R", "AI", "D_R", "EE"}},
      {"hello", {"H", "EH", "L", "OO"}},
      {"hi", {"H", "AI"}},
      {"how", {"H", "AU"}},
      {"are", {"AA", "R"}},
      {"you", {"Y", "UU"}},
      {"i", {"AI"}},
      {"am", {"AE", "M"}},
      {"doing", {"D_R", "UU", "IH", "NG"}},
      {"well", {"W", "EH", "L"}},
      {"thank", {"TH_EN", "AE", "NG", "K"}},
      {"thanks", {"TH_EN", "AE", "NG", "K", "S"}},
      {"the", {"DH_EN", "AH"}},
      {"what", {"W", "AH", "T_R"}},
      {"why", {"W", "AI"}},
      {"when", {"W", "EH", "N"}},
      {"where", {"W", "EH", "R"}},
      {"who", {"H", "UU"}},
      {"ready", {"R", "EH", "D_R", "II"}},
      {"help", {"H", "EH", "L", "P"}},
      {"please", {"P", "L", "II", "Z"}},
      {"speak", {"S", "P", "II", "K"}},
      {"listening", {"L", "IH", "S", "N", "IH", "NG"}},
      {"offline", {"AW", "F", "L", "AI", "N"}},
      {"voice", {"V", "OY", "S"}},
      {"assistant", {"AH", "S", "IH", "S", "T_R", "AH", "N", "T_R"}},
      {"sorry", {"S", "AW", "R", "II"}},
      {"clarify", {"K", "L", "AE", "R", "IH", "F", "AI"}},
      {"water", {"W", "AW", "T_R", "AH", "R"}},
      {"light", {"L", "AI", "T_R"}},
      {"yes", {"Y", "EH", "S"}},
      {"no", {"N", "OO"}},
      {"good", {"G", "UH", "D_R"}},
      {"morning", {"M", "AW", "R", "N", "IH", "NG"}},
      {"today", {"T_R", "UH", "D_R", "EE"}},
      {"there", {"DH_EN", "EH", "R"}},
      {"here", {"H", "IH", "R"}},
      {"your", {"Y", "UH", "R"}},
      {"my", {"M", "AI"}},
      {"one", {"W", "AH", "N"}},
      {"two", {"T_R", "UU"}},
      {"three", {"TH_EN", "R", "II"}},
      {"four", {"F", "AW", "R"}},
      {"five", {"F", "AI", "V"}},
      {"six", {"S", "IH", "K", "S"}},
      {"seven", {"S", "EH", "V", "AH", "N"}},
      {"eight", {"EE", "T_R"}},
      {"nine", {"N", "AI", "N"}},
      {"ten", {"T_R", "EH", "N"}},
      {"camera", {"K", "AE", "M", "R", "AH"}},
      {"cannot", {"K", "AE", "N", "AA", "T_R"}},
  };
  return kLex;
}

const std::unordered_map<std::string_view, std::vector<std::string_view>>& HinglishLexicon() {
  static const std::unordered_map<std::string_view, std::vector<std::string_view>> kLex = {
      {"namaste", {"N", "AH", "M", "AH", "S", "T_D", "EE"}},
      {"main", {"M", "AI", "N"}},
      {"hoon", {"H", "UU", "N"}},
      {"hai", {"H", "AI"}},
      {"hain", {"H", "AI", "N"}},
      {"ho", {"H", "OO"}},
      {"aap", {"AA", "P"}},
      {"aapki", {"AA", "P", "K", "II"}},
      {"kya", {"K", "Y", "AA"}},
      {"kaise", {"K", "AI", "S", "EE"}},
      {"theek", {"TH_R", "II", "K"}},
      {"bilkul", {"B", "IH", "L", "K", "UH", "L"}},
      {"shukriya", {"SH", "UH", "K", "R", "IH", "Y", "AA"}},
      {"dhanyavaad", {"DH_D", "AH", "N", "Y", "AH", "V", "AA", "D_D"}},
      {"madad", {"M", "AH", "D_D", "AH", "D_D"}},
      {"chahiye", {"CH", "AA", "H", "IH", "Y", "EE"}},
      {"mujhe", {"M", "UH", "JH", "EE"}},
      {"bataiye", {"B", "AH", "T_D", "AA", "IH", "Y", "EE"}},
      {"aaj", {"AA", "JH"}},
      {"sab", {"S", "AH", "B"}},
      {"nahi", {"N", "AH", "H", "II"}},
      {"haan", {"H", "AA", "N"}},
      {"paani", {"P", "AA", "N", "II"}},
      {"pani", {"P", "AA", "N", "II"}},
      {"baare", {"B", "AA", "R", "EE"}},
      {"mein", {"M", "EE", "N"}},
      {"kar", {"K", "AH", "R"}},
      {"sakti", {"S", "AH", "K", "T_D", "II"}},
      {"baat", {"B", "AA", "T_D"}},
      {"karni", {"K", "AH", "R", "N", "II"}},
      {"samajh", {"S", "AH", "M", "AH", "JHH"}},
  };
  return kLex;
}

std::string_view MapDevanagariConsonant(char32_t cp) noexcept {
  switch (cp) {
    case 0x0915U: return "K";
    case 0x0916U: return "KH";
    case 0x0917U: return "G";
    case 0x0918U: return "GH";
    case 0x0919U: return "NG";
    case 0x091AU: return "CH";
    case 0x091BU: return "CHH";
    case 0x091CU: return "JH";
    case 0x091DU: return "JHH";
    case 0x091EU: return "N";
    case 0x091FU: return "T_R";
    case 0x0920U: return "TH_R";
    case 0x0921U: return "D_R";
    case 0x0922U: return "DH_R";
    case 0x0923U: return "NR";
    case 0x0924U: return "T_D";
    case 0x0925U: return "TH_D";
    case 0x0926U: return "D_D";
    case 0x0927U: return "DH_D";
    case 0x0928U: return "N";
    case 0x092AU: return "P";
    case 0x092BU: return "PH";
    case 0x092CU: return "B";
    case 0x092DU: return "BH";
    case 0x092EU: return "M";
    case 0x092FU: return "Y";
    case 0x0930U: return "R";
    case 0x0932U: return "L";
    case 0x0935U: return "V";
    case 0x0936U: return "SH";
    case 0x0937U: return "SH";
    case 0x0938U: return "S";
    case 0x0939U: return "H";
    // Nukta consonants (ज़, फ़, ख़, ग़, क़, ड़, ढ़)
    case 0x0958U: return "K";
    case 0x0959U: return "KH";
    case 0x095AU: return "G";
    case 0x095BU: return "Z";
    case 0x095CU: return "D_R";
    case 0x095DU: return "DH_R";
    case 0x095EU: return "F";
    case 0x095FU: return "Y";
    default: return "AH";
  }
}

std::string_view MapDevanagariVowel(char32_t cp) noexcept {
  switch (cp) {
    case 0x0905U: return "AH";  // अ
    case 0x0906U:
    case 0x093EU: return "AA";  // आ / ा
    case 0x0907U:
    case 0x093FU: return "IH";  // इ / ि
    case 0x0908U:
    case 0x0940U: return "II";  // ई / ी
    case 0x0909U:
    case 0x0941U: return "UH";  // उ / ु
    case 0x090AU:
    case 0x0942U: return "UU";  // ऊ / ू
    case 0x090FU:
    case 0x0947U: return "EE";  // ए / े
    case 0x0910U:
    case 0x0948U: return "AI";  // ऐ / ै
    case 0x0913U:
    case 0x094BU: return "OO";  // ओ / ो
    case 0x0914U:
    case 0x094CU: return "AU";  // औ / ौ
    case 0x090BU:
    case 0x0943U: return "R";   // ऋ / ृ
    default: return "AH";
  }
}

}  // namespace

GraphemeToPhoneme::GraphemeToPhoneme(const stt::PhonemeInventory& inventory)
    : inventory_(inventory) {}

void GraphemeToPhoneme::AppendSymbol(std::string_view sym,
                                     bool stressed,
                                     language::LanguageCode lang,
                                     std::vector<PhonemeTokenItem>& out) const {
  auto id_opt = inventory_.FindId(sym);
  if (!id_opt.has_value()) {
    return;
  }
  out.push_back(PhonemeTokenItem{
      .phoneme_id = *id_opt,
      .symbol = std::string(sym),
      .stressed = stressed,
      .sentence_final = false,
      .comma_pause = false,
      .question_boundary = false,
      .source_lang = lang,
  });
}

void GraphemeToPhoneme::ConvertEnglishWord(std::string_view lower_word,
                                           bool stressed_word,
                                           std::vector<PhonemeTokenItem>& out) const {
  const auto& lex = EnglishLexicon();
  if (auto it = lex.find(lower_word); it != lex.end()) {
    bool first_v = true;
    for (std::string_view p : it->second) {
      const auto pid = inventory_.FindId(p);
      const bool is_v = pid.has_value() &&
                        (inventory_.Get(*pid).kind == stt::PhonemeClass::Vowel ||
                         inventory_.Get(*pid).kind == stt::PhonemeClass::Diphthong);
      AppendSymbol(p, stressed_word && is_v && first_v, language::LanguageCode::English, out);
      if (is_v) first_v = false;
    }
    return;
  }

  // Fallback English letter-to-sound rules supporting digraphs & clusters
  bool first_vowel_stressed = false;
  const std::size_t n = lower_word.size();
  for (std::size_t i = 0; i < n;) {
    const std::string_view rem = lower_word.substr(i);
    if (rem.starts_with("tion")) {
      AppendSymbol("SH", false, language::LanguageCode::English, out);
      AppendSymbol("AH", false, language::LanguageCode::English, out);
      AppendSymbol("N", false, language::LanguageCode::English, out);
      i += 4U;
      continue;
    }
    if (rem.starts_with("ch")) {
      AppendSymbol("CH", false, language::LanguageCode::English, out);
      i += 2U;
      continue;
    }
    if (rem.starts_with("sh")) {
      AppendSymbol("SH", false, language::LanguageCode::English, out);
      i += 2U;
      continue;
    }
    if (rem.starts_with("th")) {
      AppendSymbol("TH_EN", false, language::LanguageCode::English, out);
      i += 2U;
      continue;
    }
    if (rem.starts_with("ph")) {
      AppendSymbol("F", false, language::LanguageCode::English, out);
      i += 2U;
      continue;
    }
    if (rem.starts_with("ng")) {
      AppendSymbol("NG", false, language::LanguageCode::English, out);
      i += 2U;
      continue;
    }
    if (rem.starts_with("qu")) {
      AppendSymbol("K", false, language::LanguageCode::English, out);
      AppendSymbol("W", false, language::LanguageCode::English, out);
      i += 2U;
      continue;
    }
    if (rem.starts_with("ee") || rem.starts_with("ea")) {
      AppendSymbol("II", stressed_word && !first_vowel_stressed, language::LanguageCode::English, out);
      first_vowel_stressed = true;
      i += 2U;
      continue;
    }
    if (rem.starts_with("oo")) {
      AppendSymbol("UU", stressed_word && !first_vowel_stressed, language::LanguageCode::English, out);
      first_vowel_stressed = true;
      i += 2U;
      continue;
    }
    if (rem.starts_with("ai") || rem.starts_with("ay")) {
      AppendSymbol("EE", stressed_word && !first_vowel_stressed, language::LanguageCode::English, out);
      first_vowel_stressed = true;
      i += 2U;
      continue;
    }
    if (rem.starts_with("ou") || rem.starts_with("ow")) {
      AppendSymbol("AU", stressed_word && !first_vowel_stressed, language::LanguageCode::English, out);
      first_vowel_stressed = true;
      i += 2U;
      continue;
    }

    const char c = lower_word[i];
    if (c == 'e' && i + 1U == n && n >= 3U) {
      ++i;  // Silent trailing -e in English
      continue;
    }

    // Deduplicate double letters (e.g. "tt", "ll", "ss")
    if (i + 1U < n && lower_word[i + 1U] == c && !IsVowelChar(c)) {
      ++i;
      continue;
    }

    if (IsVowelChar(c)) {
      const bool st = stressed_word && !first_vowel_stressed;
      first_vowel_stressed = true;
      switch (c) {
        case 'a': AppendSymbol("AE", st, language::LanguageCode::English, out); break;
        case 'e': AppendSymbol("EH", st, language::LanguageCode::English, out); break;
        case 'i': AppendSymbol("IH", st, language::LanguageCode::English, out); break;
        case 'o': AppendSymbol("AA", st, language::LanguageCode::English, out); break;
        case 'u': AppendSymbol("AH", st, language::LanguageCode::English, out); break;
      }
    } else {
      switch (c) {
        case 'b': AppendSymbol("B", false, language::LanguageCode::English, out); break;
        case 'c': AppendSymbol("K", false, language::LanguageCode::English, out); break;
        case 'd': AppendSymbol("D_R", false, language::LanguageCode::English, out); break;
        case 'f': AppendSymbol("F", false, language::LanguageCode::English, out); break;
        case 'g': AppendSymbol("G", false, language::LanguageCode::English, out); break;
        case 'h': AppendSymbol("H", false, language::LanguageCode::English, out); break;
        case 'j': AppendSymbol("JH", false, language::LanguageCode::English, out); break;
        case 'k': AppendSymbol("K", false, language::LanguageCode::English, out); break;
        case 'l': AppendSymbol("L", false, language::LanguageCode::English, out); break;
        case 'm': AppendSymbol("M", false, language::LanguageCode::English, out); break;
        case 'n': AppendSymbol("N", false, language::LanguageCode::English, out); break;
        case 'p': AppendSymbol("P", false, language::LanguageCode::English, out); break;
        case 'q': AppendSymbol("K", false, language::LanguageCode::English, out); break;
        case 'r': AppendSymbol("R", false, language::LanguageCode::English, out); break;
        case 's': AppendSymbol("S", false, language::LanguageCode::English, out); break;
        case 't': AppendSymbol("T_R", false, language::LanguageCode::English, out); break;
        case 'v': AppendSymbol("V", false, language::LanguageCode::English, out); break;
        case 'w': AppendSymbol("W", false, language::LanguageCode::English, out); break;
        case 'x':
          AppendSymbol("K", false, language::LanguageCode::English, out);
          AppendSymbol("S", false, language::LanguageCode::English, out);
          break;
        case 'y': AppendSymbol("Y", false, language::LanguageCode::English, out); break;
        case 'z': AppendSymbol("Z", false, language::LanguageCode::English, out); break;
        default: break;
      }
    }
    ++i;
  }
}

void GraphemeToPhoneme::ConvertHinglishWord(std::string_view lower_word,
                                            bool stressed_word,
                                            std::vector<PhonemeTokenItem>& out) const {
  const auto& hg = HinglishLexicon();
  if (auto it = hg.find(lower_word); it != hg.end()) {
    bool first_v = true;
    for (std::string_view p : it->second) {
      const auto pid = inventory_.FindId(p);
      const bool is_v = pid.has_value() &&
                        (inventory_.Get(*pid).kind == stt::PhonemeClass::Vowel ||
                         inventory_.Get(*pid).kind == stt::PhonemeClass::Diphthong);
      AppendSymbol(p, stressed_word && is_v && first_v, language::LanguageCode::Hinglish, out);
      if (is_v) first_v = false;
    }
    return;
  }

  // If word is an English word inside Hinglish sentence, keep English pronunciation.
  const auto& en = EnglishLexicon();
  if (en.find(lower_word) != en.end()) {
    ConvertEnglishWord(lower_word, stressed_word, out);
    return;
  }

  // Rule-based Romanized Hindi digraph conversion (kh, gh, chh, th, dh, ph, bh, aa, ii, uu)
  bool first_v = false;
  const std::size_t n = lower_word.size();
  for (std::size_t i = 0; i < n;) {
    const std::string_view rem = lower_word.substr(i);
    if (rem.starts_with("chh")) {
      AppendSymbol("CHH", false, language::LanguageCode::Hinglish, out);
      i += 3U;
      continue;
    }
    if (rem.starts_with("ch")) {
      AppendSymbol("CH", false, language::LanguageCode::Hinglish, out);
      i += 2U;
      continue;
    }
    if (rem.starts_with("sh")) {
      AppendSymbol("SH", false, language::LanguageCode::Hinglish, out);
      i += 2U;
      continue;
    }
    if (rem.starts_with("kh")) {
      AppendSymbol("KH", false, language::LanguageCode::Hinglish, out);
      i += 2U;
      continue;
    }
    if (rem.starts_with("gh")) {
      AppendSymbol("GH", false, language::LanguageCode::Hinglish, out);
      i += 2U;
      continue;
    }
    if (rem.starts_with("th")) {
      AppendSymbol("TH_D", false, language::LanguageCode::Hinglish, out);
      i += 2U;
      continue;
    }
    if (rem.starts_with("dh")) {
      AppendSymbol("DH_D", false, language::LanguageCode::Hinglish, out);
      i += 2U;
      continue;
    }
    if (rem.starts_with("ph")) {
      AppendSymbol("PH", false, language::LanguageCode::Hinglish, out);
      i += 2U;
      continue;
    }
    if (rem.starts_with("bh")) {
      AppendSymbol("BH", false, language::LanguageCode::Hinglish, out);
      i += 2U;
      continue;
    }
    if (rem.starts_with("jh")) {
      AppendSymbol("JHH", false, language::LanguageCode::Hinglish, out);
      i += 2U;
      continue;
    }
    if (rem.starts_with("aa")) {
      AppendSymbol("AA", stressed_word && !first_v, language::LanguageCode::Hinglish, out);
      first_v = true;
      i += 2U;
      continue;
    }
    if (rem.starts_with("ee") || rem.starts_with("ii")) {
      AppendSymbol("II", stressed_word && !first_v, language::LanguageCode::Hinglish, out);
      first_v = true;
      i += 2U;
      continue;
    }
    if (rem.starts_with("oo") || rem.starts_with("uu")) {
      AppendSymbol("UU", stressed_word && !first_v, language::LanguageCode::Hinglish, out);
      first_v = true;
      i += 2U;
      continue;
    }
    if (rem.starts_with("ai")) {
      AppendSymbol("AI", stressed_word && !first_v, language::LanguageCode::Hinglish, out);
      first_v = true;
      i += 2U;
      continue;
    }
    if (rem.starts_with("au")) {
      AppendSymbol("AU", stressed_word && !first_v, language::LanguageCode::Hinglish, out);
      first_v = true;
      i += 2U;
      continue;
    }
    const char c = lower_word[i];
    if (IsVowelChar(c)) {
      const bool st = stressed_word && !first_v;
      first_v = true;
      switch (c) {
        case 'a': AppendSymbol("AH", st, language::LanguageCode::Hinglish, out); break;
        case 'e': AppendSymbol("EE", st, language::LanguageCode::Hinglish, out); break;
        case 'i': AppendSymbol("IH", st, language::LanguageCode::Hinglish, out); break;
        case 'o': AppendSymbol("OO", st, language::LanguageCode::Hinglish, out); break;
        case 'u': AppendSymbol("UH", st, language::LanguageCode::Hinglish, out); break;
      }
    } else {
      switch (c) {
        case 'b': AppendSymbol("B", false, language::LanguageCode::Hinglish, out); break;
        case 'd': AppendSymbol("D_D", false, language::LanguageCode::Hinglish, out); break;
        case 'f': AppendSymbol("F", false, language::LanguageCode::Hinglish, out); break;
        case 'g': AppendSymbol("G", false, language::LanguageCode::Hinglish, out); break;
        case 'h': AppendSymbol("H", false, language::LanguageCode::Hinglish, out); break;
        case 'j': AppendSymbol("JH", false, language::LanguageCode::Hinglish, out); break;
        case 'k': AppendSymbol("K", false, language::LanguageCode::Hinglish, out); break;
        case 'l': AppendSymbol("L", false, language::LanguageCode::Hinglish, out); break;
        case 'm': AppendSymbol("M", false, language::LanguageCode::Hinglish, out); break;
        case 'n': AppendSymbol("N", false, language::LanguageCode::Hinglish, out); break;
        case 'p': AppendSymbol("P", false, language::LanguageCode::Hinglish, out); break;
        case 'r': AppendSymbol("R", false, language::LanguageCode::Hinglish, out); break;
        case 's': AppendSymbol("S", false, language::LanguageCode::Hinglish, out); break;
        case 't': AppendSymbol("T_D", false, language::LanguageCode::Hinglish, out); break;
        case 'v':
        case 'w': AppendSymbol("V", false, language::LanguageCode::Hinglish, out); break;
        case 'y': AppendSymbol("Y", false, language::LanguageCode::Hinglish, out); break;
        case 'z': AppendSymbol("Z", false, language::LanguageCode::Hinglish, out); break;
        default: break;
      }
    }
    ++i;
  }
}

void GraphemeToPhoneme::ConvertDevanagariWord(std::string_view utf8_word,
                                              std::vector<PhonemeTokenItem>& out) const {
  const auto cps = tokenizer::UnicodeProcessor::DecodeUtf8(utf8_word);
  bool first_vowel = false;
  for (std::size_t i = 0; i < cps.size(); ++i) {
    const char32_t cp = cps[i].codepoint;
    if (IsDevanagariIndepVowel(cp)) {
      AppendSymbol(MapDevanagariVowel(cp), !first_vowel, language::LanguageCode::Hindi, out);
      first_vowel = true;
      continue;
    }
    if (IsDevanagariConsonant(cp)) {
      AppendSymbol(MapDevanagariConsonant(cp), false, language::LanguageCode::Hindi, out);
      const char32_t next = (i + 1U < cps.size()) ? cps[i + 1U].codepoint : 0U;
      const char32_t after = (i + 2U < cps.size()) ? cps[i + 2U].codepoint : 0U;
      if (next == 0x094DU) {
        // Virama / Halant suppresses inherent schwa and binds conjunct cluster
        ++i;
      } else if (IsDevanagariMatra(next)) {
        AppendSymbol(MapDevanagariVowel(next), !first_vowel, language::LanguageCode::Hindi, out);
        first_vowel = true;
        ++i;
      } else if (next == 0U) {
        // Word-final Hindi schwa deletion unless single-consonant word
        if (cps.size() == 1U) {
          AppendSymbol("AH", true, language::LanguageCode::Hindi, out);
        }
      } else if (next == 0x0902U || next == 0x0901U) {
        // Consonant + anusvara (e.g. हैं / मैं) -> inherent vowel + nasal
        AppendSymbol("AH", !first_vowel, language::LanguageCode::Hindi, out);
        AppendSymbol("N", false, language::LanguageCode::Hindi, out);
        first_vowel = true;
        ++i;
      } else if (IsDevanagariConsonant(next) && after != 0x094DU &&
                 (i + 2U < cps.size()) && IsDevanagariMatra(after)) {
        // Word-medial VC.CV light schwa reduction stays short or omitted when appropriate
        AppendSymbol("AH", !first_vowel, language::LanguageCode::Hindi, out);
        first_vowel = true;
      } else {
        AppendSymbol("AH", !first_vowel, language::LanguageCode::Hindi, out);
        first_vowel = true;
      }
      continue;
    }
    if (cp == 0x0902U || cp == 0x0901U) {
      AppendSymbol("N", false, language::LanguageCode::Hindi, out);
    } else if (cp == 0x0903U) {
      AppendSymbol("H", false, language::LanguageCode::Hindi, out);
    }
  }
}

std::vector<PhonemeTokenItem> GraphemeToPhoneme::Convert(
    std::string_view normalized_text,
    language::LanguageCode lang_hint) const {
  std::vector<PhonemeTokenItem> out;
  AppendSymbol("SIL", false, lang_hint, out);

  // Split by spaces while preserving trailing punctuation on each token
  std::size_t i = 0U;
  std::size_t word_idx = 0U;
  while (i < normalized_text.size()) {
    while (i < normalized_text.size() &&
           std::isspace(static_cast<unsigned char>(normalized_text[i]))) {
      ++i;
    }
    if (i >= normalized_text.size()) break;

    std::size_t j = i;
    while (j < normalized_text.size() &&
           !std::isspace(static_cast<unsigned char>(normalized_text[j]))) {
      ++j;
    }
    std::string_view tok = normalized_text.substr(i, j - i);
    i = j;

    bool has_comma = false;
    bool has_period = false;
    bool has_question = false;
    while (!tok.empty() &&
           (tok.back() == ',' || tok.back() == '.' || tok.back() == '!' ||
            tok.back() == '?' || tok.back() == ';' || tok.back() == ':')) {
      if (tok.back() == ',' || tok.back() == ';') has_comma = true;
      if (tok.back() == '?') has_question = true;
      if (tok.back() == '.' || tok.back() == '!' || tok.back() == ':') has_period = true;
      tok.remove_suffix(1);
    }
    if (tok.empty()) continue;

    const auto script = tokenizer::UnicodeProcessor::DetectDominantScript(tok);
    const std::size_t before = out.size();
    const bool stress_word = (word_idx == 0U || (word_idx % 2U == 1U));

    if (script == tokenizer::ScriptType::Devanagari) {
      ConvertDevanagariWord(tok, out);
    } else {
      std::string lower(tok);
      std::transform(lower.begin(), lower.end(), lower.begin(),
                     [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
      if (lang_hint == language::LanguageCode::Hinglish ||
          HinglishLexicon().find(lower) != HinglishLexicon().end()) {
        ConvertHinglishWord(lower, stress_word, out);
      } else {
        ConvertEnglishWord(lower, stress_word, out);
      }
    }

    if (out.size() > before) {
      if (has_question) {
        out.back().question_boundary = true;
        out.back().sentence_final = true;
      } else if (has_period) {
        out.back().sentence_final = true;
      } else if (has_comma) {
        out.back().comma_pause = true;
      }
    }

    if (has_comma || has_period || has_question) {
      AppendSymbol(has_comma ? "SIL" : "PAU", false, lang_hint, out);
      out.back().question_boundary = has_question;
      out.back().sentence_final = has_period || has_question;
      out.back().comma_pause = has_comma;
    } else {
      // Subtle inter-word micro-boundary pause (short silence tagged later as ~18 ms)
      AppendSymbol("SIL", false, lang_hint, out);
    }
    ++word_idx;
  }

  return out;
}

}  // namespace friday::tts
