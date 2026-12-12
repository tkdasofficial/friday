#include "friday/database/domain_managers.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "friday/database/hbin_database_io.hpp"
#include "friday/tokenizer/unicode_processor.hpp"

namespace friday::grammar {

namespace {

std::string LowerAscii(std::string_view sv) {
  std::string out(sv);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

bool EqualsInsensitive(std::string_view a, std::string_view b) {
  return LowerAscii(a) == LowerAscii(b);
}

bool EndsWith(std::string_view s, std::string_view suffix) {
  return s.size() >= suffix.size() &&
         s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool InSet(std::string_view key, const std::unordered_set<std::string_view>& s) {
  return s.find(key) != s.end();
}

// --- English closed-class & agreement sets ---
const std::unordered_set<std::string_view>& EnSubjPronSg3() {
  static const std::unordered_set<std::string_view> s = {"he", "she", "it", "this", "that",
                                                          "everyone", "someone", "anyone",
                                                          "everybody", "nobody"};
  return s;
}

const std::unordered_set<std::string_view>& EnSubjPronPl() {
  static const std::unordered_set<std::string_view> s = {"we", "you", "they", "these", "those"};
  return s;
}

const std::unordered_set<std::string_view>& EnObjPronouns() {
  static const std::unordered_set<std::string_view> s = {"me", "him", "her", "us", "them", "whom"};
  return s;
}

const std::unordered_set<std::string_view>& EnDeterminers() {
  static const std::unordered_set<std::string_view> s = {
      "a", "an", "the", "this", "that", "these", "those", "my", "your", "his", "her", "its",
      "our", "their", "some", "any", "each", "every", "no", "many", "few", "several", "all"};
  return s;
}

const std::unordered_set<std::string_view>& EnPrepositions() {
  static const std::unordered_set<std::string_view> s = {
      "in", "on", "at", "to", "from", "by", "with", "for", "of", "about", "into", "onto",
      "over", "under", "before", "after", "between", "among", "through", "during", "without",
      "near", "across"};
  return s;
}

const std::unordered_set<std::string_view>& EnConjunctions() {
  static const std::unordered_set<std::string_view> s = {
      "and", "but", "or", "so", "yet", "nor", "for", "because", "although", "though", "if",
      "unless", "when", "while", "since", "until", "before", "after", "that", "which", "who"};
  return s;
}

const std::unordered_set<std::string_view>& EnModals() {
  static const std::unordered_set<std::string_view> s = {
      "can", "could", "may", "might", "must", "shall", "should", "will", "would"};
  return s;
}

const std::unordered_set<std::string_view>& EnAuxiliaries() {
  static const std::unordered_set<std::string_view> s = {
      "am", "is", "are", "was", "were", "be", "been", "being", "do", "does", "did", "have",
      "has", "had"};
  return s;
}

const std::unordered_set<std::string_view>& EnWhWords() {
  static const std::unordered_set<std::string_view> s = {
      "who", "whom", "whose", "what", "which", "where", "when", "why", "how"};
  return s;
}

const std::unordered_set<std::string_view>& EnNegations() {
  static const std::unordered_set<std::string_view> s = {
      "not", "never", "no", "don't", "doesn't", "didn't", "won't", "can't", "cannot",
      "isn't", "aren't", "wasn't", "weren't", "haven't", "hasn't", "hadn't", "shouldn't",
      "wouldn't", "couldn't"};
  return s;
}

const std::unordered_set<std::string_view>& EnIrregularPastOnly() {
  static const std::unordered_set<std::string_view> s = {
      "went", "wrote", "gave", "took", "saw", "came", "made", "spoke", "ran", "ate", "broke",
      "bought", "brought", "caught", "chose", "drank", "drove", "fell", "felt", "found", "flew",
      "forgot", "got", "grew", "held", "heard", "kept", "knew", "left", "lost", "met", "paid",
      "rode", "rose", "said", "sent", "sang", "sat", "slept", "stood", "swam", "taught", "told",
      "thought", "threw", "understood", "woke", "wore", "won", "had", "did", "was", "were"};
  return s;
}

const std::unordered_set<std::string_view>& EnIrregularParticiples() {
  static const std::unordered_set<std::string_view> s = {
      "written", "given", "taken", "seen", "spoken", "broken", "chosen", "driven", "fallen",
      "forgotten", "grown", "known", "ridden", "risen", "sung", "swum", "thrown", "woken",
      "worn", "verified", "fixed", "made", "done", "sent", "built", "saved", "checked",
      "attended", "opened", "closed", "explained", "understood", "heard", "kept", "left",
      "lost", "met", "paid", "said", "sold", "taught", "told", "thought", "won"};
  return s;
}

const std::unordered_set<std::string_view>& EnBasePresentVerbs() {
  static const std::unordered_set<std::string_view> s = {
      "go", "come", "write", "play", "speak", "run", "walk", "talk", "make", "take", "give",
      "eat", "drink", "sleep", "work", "see", "know", "think", "want", "need", "like", "love",
      "help", "say", "tell", "ask", "seem", "feel", "try", "leave", "call", "look", "use",
      "find", "show", "keep", "hold", "stand", "sit", "bring", "buy", "pay", "meet", "send",
      "understand", "listen", "answer", "explain", "learn", "teach", "start", "stop", "open",
      "close", "verify", "check", "attend", "save", "gleam", "fail", "fix"};
  return s;
}

const std::unordered_set<std::string_view>& En3SgVerbs() {
  static const std::unordered_set<std::string_view> s = {
      "goes", "comes", "writes", "plays", "speaks", "runs", "walks", "talks", "makes", "takes",
      "gives", "eats", "drinks", "sleeps", "works", "sees", "knows", "thinks", "wants", "needs",
      "likes", "loves", "helps", "says", "tells", "asks", "seems", "feels", "tries", "leaves",
      "calls", "looks", "uses", "finds", "shows", "keeps", "holds", "stands", "sits", "brings",
      "buys", "pays", "meets", "sends", "understands", "listens", "answers", "explains",
      "learns", "teaches", "starts", "stops", "opens", "closes", "verifies", "checks",
      "attends", "saves", "gleams", "fails", "fixes"};
  return s;
}

const std::unordered_set<std::string_view>& EnCommonAdjectives() {
  static const std::unordered_set<std::string_view> s = {
      "clear", "good", "bad", "new", "old", "big", "small", "large", "short", "long", "fast",
      "slow", "light", "heavy", "easy", "hard", "honest", "simple", "complex", "clean", "ready",
      "important", "offline", "online", "true", "false"};
  return s;
}

const std::unordered_set<std::string_view>& EnCommonAdverbs() {
  static const std::unordered_set<std::string_view> s = {
      "clearly", "quickly", "slowly", "honestly", "always", "never", "often", "sometimes",
      "yesterday", "today", "tomorrow", "now", "here", "there", "very", "well", "smoothly",
      "immediately", "really", "actually"};
  return s;
}

// --- Hindi Devanagari closed-class & agreement sets ---
const std::unordered_set<std::string_view>& HiPostpositions() {
  static const std::unordered_set<std::string_view> s = {
      "ने", "को", "से", "में", "पर", "तक", "का", "की", "के", "लिए", "द्वारा", "साथ", "बाद", "पहले",
      "बारे"};
  return s;
}

const std::unordered_set<std::string_view>& HiErgativeForms() {
  static const std::unordered_set<std::string_view> s = {
      "ने", "मैंने", "हमने", "तूने", "तुमने", "आपने", "उसने", "उन्होंने", "इसने", "इन्होंने",
      "किसने", "किन्होंने", "जिसने", "जिन्होंने"};
  return s;
}

const std::unordered_set<std::string_view>& HiObjectKoForms() {
  static const std::unordered_set<std::string_view> s = {
      "को", "मुझे", "हमें", "तुझे", "तुम्हें", "आपको", "उसे", "उन्हें", "इसे", "इन्हें", "किसे",
      "जिसे"};
  return s;
}

const std::unordered_set<std::string_view>& HiWhWords() {
  static const std::unordered_set<std::string_view> s = {
      "क्या", "कहाँ", "कहां", "कब", "क्यों", "कैसे", "कौन", "किस", "किसने", "किसे", "किसको",
      "कितना", "कितनी", "कितने"};
  return s;
}

const std::unordered_set<std::string_view>& HiFemNouns() {
  static const std::unordered_set<std::string_view> s = {
      "सीता", "गीता", "राधा", "मीरा", "ल\u095Cकी", "ल\u095Cकियाँ", "ल\u095Cकियों", "किताब", "किताबें",
      "किताबों", "कहानी", "कहानियाँ", "गा\u095Cी", "बात", "बातें", "मे\u095B", "कुर्सी", "महिला", "माँ",
      "बहन", "बेटी", "भाषा", "आवा\u095B", "सुबह", "शाम", "रात", "बारिश", "धूप", "हवा", "चाय", "रोटी",
      "ची\u095B", "दुनिया", "\u095Bिंदगी", "छुट्टी", "परीक्षा", "मदद", "सहायता", "समस्या", "फाइल", "\u095Eाइल",
      "उत्तरपुस्तिका"};
  return s;
}

const std::unordered_set<std::string_view>& HiMascNouns() {
  static const std::unordered_set<std::string_view> s = {
      "राम", "मोहन", "श्याम", "ल\u095Cका", "ल\u095Cके", "ल\u095Cकों", "कमरा", "कमरे", "कमरों", "बच्चा",
      "बच्चे", "बच्चों", "पानी", "फोन", "\u095Eोन", "घर", "काम", "दिन", "समय", "उत्तर", "प्रश्न", "नाम",
      "शहर", "स्कूल", "बा\u095Bार", "पत्र", "आदमी", "भाई", "पिता", "दोस्त", "मित्र", "राजा", "नेता",
      "चाचा", "मामा", "दादा", "पापा", "फ्राइडे"};
  return s;
}

const std::unordered_set<std::string_view>& HiObliqueRequiredAaMasc() {
  static const std::unordered_set<std::string_view> s = {
      "ल\u095Cका", "कमरा", "बच्चा", "घो\u095Cा", "रास्ता", "दरवा\u095Bा", "कप\u095Cा", "जूता", "डिब्बा", "ताला",
      "थैला", "पैसा", "महीना", "सपना", "अच्छा", "ब\u095Cा", "छोटा", "पुराना", "नया", "मेरा", "तेरा",
      "हमारा", "तुम्हारा", "अपना"};
  return s;
}

const std::unordered_set<std::string_view>& HiNegations() {
  static const std::unordered_set<std::string_view> s = {"नहीं", "मत", "न"};
  return s;
}

const std::unordered_set<std::string_view>& HiConjunctions() {
  static const std::unordered_set<std::string_view> s = {
      "और", "तथा", "लेकिन", "पर", "मगर", "किंतु", "क्योंकि", "अगर", "यदि", "तो", "या", "जो",
      "कि", "हालांकि", "जबकि"};
  return s;
}

const std::unordered_set<std::string_view>& HiAuxWords() {
  static const std::unordered_set<std::string_view> s = {
      "है", "हैं", "हूँ", "हूं", "हो", "था", "थी", "थे", "थीं", "रहा", "रही", "रहे", "रहीं",
      "सकता", "सकती", "सकते", "सकतीं", "चुका", "चुकी", "चुके", "चाहिए", "होगा", "होगी", "होंगे"};
  return s;
}

// --- Hinglish closed-class & agreement sets ---
const std::unordered_set<std::string_view>& HgMarkers() {
  static const std::unordered_set<std::string_view> s = {
      "main", "maine", "mujhe", "mera", "meri", "mere", "hum", "ham", "humne", "hamne", "humein",
      "tum", "tumne", "tumhe", "tumhara", "tumhari", "aap", "aapne", "aapko", "aapka", "aapki",
      "woh", "wo", "usne", "unhone", "yeh", "ye", "isne", "kal", "aaj", "abhi", "kya", "kyun",
      "kyon", "kab", "kaise", "kahan", "kaun", "kaunsa", "kaunsi", "nahi", "nahin", "mat", "na",
      "kar", "karo", "karna", "karta", "karti", "karte", "karunga", "karungi", "karega",
      "karegi", "karenge", "kiya", "ki", "kiye", "raha", "rahi", "rahe", "hoon", "hun", "hai",
      "hain", "ho", "tha", "thi", "the", "mein", "me", "par", "pe", "se", "ko", "ka", "ke",
      "liye", "saath", "baare", "tak", "wala", "wali", "wale", "chahiye", "pasand", "bahut",
      "bhi", "sab", "ek", "achha", "accha", "achhi", "acchi", "di", "diya", "diye", "li", "liya",
      "liye", "gaya", "gayi", "gaye", "hua", "hui", "hue", "sakta", "sakti", "sakte", "batao",
      "samjhao", "ja", "aa"};
  return s;
}

const std::unordered_set<std::string_view>& HgPostpositions() {
  static const std::unordered_set<std::string_view> s = {
      "mein", "me", "par", "pe", "ko", "se", "ka", "ki", "ke", "liye", "saath", "baare", "tak",
      "ne"};
  return s;
}

const std::unordered_set<std::string_view>& HgLightVerbs() {
  static const std::unordered_set<std::string_view> s = {
      "kar", "karo", "karna", "karta", "karti", "karte", "karunga", "karungi", "karega",
      "karegi", "karenge", "karu", "karun", "karna", "kiya", "ki", "kiye", "di", "diya", "diye",
      "li", "liya", "liye", "hua", "hui", "hue", "hoga", "hogi", "honge", "raha", "rahi", "rahe",
      "sakta", "sakti", "sakte"};
  return s;
}

const std::unordered_set<std::string_view>& HgErgatives() {
  static const std::unordered_set<std::string_view> s = {
      "maine", "tumne", "aapne", "humne", "hamne", "usne", "unhone", "isne", "ne"};
  return s;
}

const std::unordered_set<std::string_view>& HgFemLoanNouns() {
  static const std::unordered_set<std::string_view> s = {
      "file", "meeting", "call", "help", "report", "list", "copy", "book", "battery", "screen",
      "car", "bus", "train", "flight", "photo", "movie", "bottle", "coffee", "tea", "complaint",
      "request", "app", "light", "story", "kitab", "kahani", "gaadi", "baat", "chai", "roti"};
  return s;
}

const std::unordered_set<std::string_view>& HgMascLoanNouns() {
  static const std::unordered_set<std::string_view> s = {
      "message", "phone", "computer", "laptop", "system", "code", "feature", "project", "work",
      "kaam", "paani", "ghar", "time", "video", "song", "email", "mail", "plan", "number",
      "answer", "question"};
  return s;
}

// Hindi feminine verb endings helper
bool IsHiFemVerb(std::string_view tok) {
  static const std::unordered_set<std::string_view> exact = {
      "रही", "रहीं", "थी", "थीं", "गई", "गयी", "गईं", "की", "कीं", "ली", "लीं", "दी", "दीं", "हुई",
      "हुईं", "सकती", "सकतीं", "प\u095Dी", "प\u095Dीं", "लिखी", "लिखीं", "रखी", "रखीं", "देखी", "देखीं",
      "बनाई", "सुनी", "बोली", "समझी", "आयी", "आई", "खाई", "पी", "चली"};
  if (InSet(tok, exact)) return true;
  // Ends with ई (U+0940) or ीं (U+0940 + U+0902) or ती (U+0924 U+0940)
  return EndsWith(tok, "\xE0\xA5\x80") ||            // ी
         EndsWith(tok, "\xE0\xA5\x80\xE0\xA4\x82") || // ीं
         EndsWith(tok, "\xE0\xA4\x88") ||             // ई
         EndsWith(tok, "\xE0\xA4\x88\xE0\xA4\x82");   // ईं
}

bool IsHiMascSgVerb(std::string_view tok) {
  static const std::unordered_set<std::string_view> exact = {
      "रहा", "था", "गया", "किया", "लिया", "दिया", "हुआ", "सकता", "प\u095Dा", "लिखा", "रखा", "देखा",
      "बनाया", "सुना", "बोला", "समझा", "आया", "आएगा", "जाएगा", "करेगा", "होगा", "चला", "करता",
      "प\u095Dता", "बोलता"};
  if (InSet(tok, exact)) return true;
  return EndsWith(tok, "\xE0\xA4\xA4\xE0\xA4\xBE") ||     // ता
         EndsWith(tok, "\xE0\xA4\xAF\xE0\xA4\xBE") ||     // या
         EndsWith(tok, "\xE0\xA4\x8F\xE0\xA4\x97\xE0\xA4\xBE");  // एगा
}

bool IsHiPluralVerb(std::string_view tok) {
  static const std::unordered_set<std::string_view> exact = {
      "हैं", "थे", "थीं", "रहे", "रहीं", "गए", "गये", "किए", "लिए", "दिए", "हुए", "सकते", "सकतीं",
      "प\u095Dे", "प\u095Dीं", "आएंगे", "आएँगे", "जाएंगे", "जाएँगे", "करेंगे", "होंगे", "करते", "बताइए",
      "सुनिए", "कीजिए"};
  if (InSet(tok, exact)) return true;
  return EndsWith(tok, "\xE0\xA5\x80\xE0\xA4\x82") ||  // ीं
         EndsWith(tok, "\xE0\xA4\x88\xE0\xA4\x82") ||  // ईं
         EndsWith(tok, "\xE0\xA5\x87\xE0\xA4\x82\xE0\xA4\x97\xE0\xA5\x87");  // ेंगे
}

struct TokenInfo {
  std::string raw;
  std::string lower;
  tokenizer::ScriptType script{tokenizer::ScriptType::Common};
  std::string pos;
  std::string morph_tag;
  bool is_known_vocab{false};
};

}  // namespace

void GrammarManager::InvalidateLookupCache() noexcept {
  {
    std::lock_guard lock(lookup_mutex_);
    lookup_loaded_ = false;
    has_lookup_index_file_ = false;
    category_map_.clear();
    subcategory_map_.clear();
    pos_map_.clear();
    pattern_token_map_.clear();
    sentence_type_map_.clear();
    word_order_map_.clear();
  }
  vocab_mgr_.InvalidateLookupCache();
  morph_mgr_.InvalidateLookupCache();
}

void GrammarManager::EnsureLookupIndexLoaded() const {
  std::lock_guard lock(lookup_mutex_);
  if (lookup_loaded_) return;
  lookup_loaded_ = true;

  const auto lookup_path = db_.root() / "INDEX" / "grammar_lookup_index.hbin";
  std::error_code ec;
  if (!std::filesystem::exists(lookup_path, ec)) {
    has_lookup_index_file_ = false;
    return;
  }

  auto blocks = database::HbinDatabaseReader::ReadAllBlocks(lookup_path, 32U * 1024U * 1024U);
  if (!blocks.ok()) {
    has_lookup_index_file_ = false;
    return;
  }
  has_lookup_index_file_ = true;

  auto append_to = [](auto& map, const std::string& key, const std::vector<std::string>& ids) {
    auto& dst = map[key];
    for (const auto& id : ids) {
      if (std::find(dst.begin(), dst.end(), id) == dst.end()) {
        dst.push_back(id);
      }
    }
  };

  for (const auto& blk : blocks.value) {
    auto dec = database::HbinDatabaseCodec::DecodeGrammarLookupEntry(blk);
    if (!dec.ok() || dec.value.lookup_key.empty() || dec.value.record_ids.empty()) {
      continue;
    }
    const std::string key = LowerAscii(dec.value.lookup_key);
    const std::string& kind = dec.value.match_kind;
    if (kind == "category") {
      append_to(category_map_, key, dec.value.record_ids);
    } else if (kind == "subcategory") {
      append_to(subcategory_map_, key, dec.value.record_ids);
    } else if (kind == "pos") {
      append_to(pos_map_, key, dec.value.record_ids);
    } else if (kind == "sentence_type") {
      append_to(sentence_type_map_, key, dec.value.record_ids);
    } else if (kind == "word_order") {
      append_to(word_order_map_, key, dec.value.record_ids);
    } else {
      append_to(pattern_token_map_, key, dec.value.record_ids);
    }
  }
}

core::Result<std::vector<database::GrammarRecord>> GrammarManager::FetchGrammarIds(
    const std::vector<std::string>& grammar_ids,
    const std::string& language_hint,
    std::size_t max_results) {
  std::vector<database::GrammarRecord> out;
  std::unordered_set<std::string> seen;
  for (const auto& gid : grammar_ids) {
    if (!seen.insert(gid).second) continue;
    if (!language_hint.empty()) {
      if (auto idx = db_.index_manager().FindById(gid); idx.has_value()) {
        if (!EqualsInsensitive(idx->language, language_hint)) {
          continue;
        }
      }
    }
    auto blk = db_.LoadRecordBlock(gid);
    if (!blk.ok()) {
      continue;
    }
    auto dec = database::HbinDatabaseCodec::DecodeGrammar(blk.value);
    if (!dec.ok()) {
      continue;
    }
    if (language_hint.empty() || EqualsInsensitive(dec.value.language, language_hint)) {
      out.push_back(std::move(dec.value));
      if (max_results > 0 && out.size() >= max_results) break;
    }
  }
  return core::Result<std::vector<database::GrammarRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::GrammarRecord>> GrammarManager::GetRulesForLanguage(
    const std::string& language, const std::string& category) {
  std::vector<database::GrammarRecord> out;
  const auto entries = category.empty() ? db_.QueryDomain("GRAMMAR")
                                        : db_.QuerySubKey("GRAMMAR", category);
  const std::string target_lang = LowerAscii(language);
  for (const auto& idx : entries) {
    if (!target_lang.empty() && LowerAscii(idx.language) != target_lang) {
      continue;
    }
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) {
      return core::Result<std::vector<database::GrammarRecord>>::Error(blk.status.code,
                                                                       blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodeGrammar(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::GrammarRecord>>::Error(dec.status.code,
                                                                       dec.status.message);
    }
    out.push_back(std::move(dec.value));
  }
  return core::Result<std::vector<database::GrammarRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::SentencePatternRecord>> GrammarManager::GetSentencePatterns(
    const std::string& language, const std::string& sentence_type) {
  std::vector<database::SentencePatternRecord> out;
  const auto entries = sentence_type.empty() ? db_.QueryDomain("SENTENCE")
                                             : db_.QuerySubKey("SENTENCE", sentence_type);
  const std::string target_lang = LowerAscii(language);
  for (const auto& idx : entries) {
    if (!target_lang.empty() && LowerAscii(idx.language) != target_lang) {
      continue;
    }
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) {
      return core::Result<std::vector<database::SentencePatternRecord>>::Error(
          blk.status.code, blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodeSentencePattern(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::SentencePatternRecord>>::Error(
          dec.status.code, dec.status.message);
    }
    out.push_back(std::move(dec.value));
  }
  return core::Result<std::vector<database::SentencePatternRecord>>::Ok(std::move(out));
}

core::Result<database::GrammarRecord> GrammarManager::LookupGrammarRule(
    const std::string& grammar_id) {
  auto blk = db_.LoadRecordBlock(grammar_id);
  if (!blk.ok()) {
    return core::Result<database::GrammarRecord>::Error(blk.status.code, blk.status.message);
  }
  return database::HbinDatabaseCodec::DecodeGrammar(blk.value);
}

core::Result<database::SentencePatternRecord> GrammarManager::LookupSentencePattern(
    const std::string& pattern_id) {
  auto blk = db_.LoadRecordBlock(pattern_id);
  if (!blk.ok()) {
    return core::Result<database::SentencePatternRecord>::Error(blk.status.code,
                                                                blk.status.message);
  }
  return database::HbinDatabaseCodec::DecodeSentencePattern(blk.value);
}

core::Result<std::vector<database::GrammarRecord>> GrammarManager::LookupByLanguage(
    const std::string& language, std::size_t max_results) {
  std::vector<database::GrammarRecord> out;
  const auto entries = db_.QueryDomain("GRAMMAR");
  const std::string target_lang = LowerAscii(language);
  for (const auto& idx : entries) {
    if (!target_lang.empty() && LowerAscii(idx.language) != target_lang) continue;
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) continue;
    auto dec = database::HbinDatabaseCodec::DecodeGrammar(blk.value);
    if (dec.ok()) {
      out.push_back(std::move(dec.value));
      if (max_results > 0 && out.size() >= max_results) break;
    }
  }
  return core::Result<std::vector<database::GrammarRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::GrammarRecord>> GrammarManager::LookupByCategory(
    const std::string& category_or_subcategory,
    const std::string& language_hint,
    std::size_t max_results) {
  std::vector<database::GrammarRecord> out;
  if (category_or_subcategory.empty()) {
    return core::Result<std::vector<database::GrammarRecord>>::Ok(std::move(out));
  }
  const std::string key = LowerAscii(
      tokenizer::UnicodeProcessor::Normalize(category_or_subcategory).normalized_text);
  EnsureLookupIndexLoaded();
  bool has_idx = false;
  std::vector<std::string> ids;
  {
    std::lock_guard lock(lookup_mutex_);
    has_idx = has_lookup_index_file_;
    if (auto it = category_map_.find(key); it != category_map_.end()) {
      ids.insert(ids.end(), it->second.begin(), it->second.end());
    }
    if (auto it = subcategory_map_.find(key); it != subcategory_map_.end()) {
      ids.insert(ids.end(), it->second.begin(), it->second.end());
    }
  }
  if (has_idx) {
    return FetchGrammarIds(ids, language_hint, max_results);
  }

  // Fallback scan when lookup index is absent
  const auto entries = db_.QueryDomain("GRAMMAR");
  for (const auto& idx : entries) {
    if (!language_hint.empty() && !EqualsInsensitive(idx.language, language_hint)) continue;
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) continue;
    auto dec = database::HbinDatabaseCodec::DecodeGrammar(blk.value);
    if (!dec.ok()) continue;
    if (EqualsInsensitive(dec.value.category, key) ||
        EqualsInsensitive(dec.value.subcategory, key)) {
      out.push_back(std::move(dec.value));
      if (max_results > 0 && out.size() >= max_results) break;
    }
  }
  return core::Result<std::vector<database::GrammarRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::GrammarRecord>> GrammarManager::LookupByPattern(
    const std::string& pattern_token,
    const std::string& language_hint,
    std::size_t max_results) {
  std::vector<database::GrammarRecord> out;
  if (pattern_token.empty()) {
    return core::Result<std::vector<database::GrammarRecord>>::Ok(std::move(out));
  }
  const std::string norm = tokenizer::UnicodeProcessor::Normalize(pattern_token).normalized_text;
  const std::string key = LowerAscii(norm);
  std::vector<std::string> query_keys{key};
  for (const auto& sp : tokenizer::UnicodeProcessor::SegmentWords(norm)) {
    if (!sp.is_punctuation) {
      const std::string lk = LowerAscii(sp.text);
      if (std::find(query_keys.begin(), query_keys.end(), lk) == query_keys.end()) {
        query_keys.push_back(lk);
      }
    }
  }

  EnsureLookupIndexLoaded();
  bool has_idx = false;
  std::vector<std::string> ids;
  {
    std::lock_guard lock(lookup_mutex_);
    has_idx = has_lookup_index_file_;
    for (const auto& qk : query_keys) {
      if (auto it = pattern_token_map_.find(qk); it != pattern_token_map_.end()) {
        ids.insert(ids.end(), it->second.begin(), it->second.end());
      }
      if (auto it = subcategory_map_.find(qk); it != subcategory_map_.end()) {
        ids.insert(ids.end(), it->second.begin(), it->second.end());
      }
      if (auto it = category_map_.find(qk); it != category_map_.end()) {
        ids.insert(ids.end(), it->second.begin(), it->second.end());
      }
      if (auto it = pos_map_.find(qk); it != pos_map_.end()) {
        ids.insert(ids.end(), it->second.begin(), it->second.end());
      }
    }
  }
  if (has_idx) {
    return FetchGrammarIds(ids, language_hint, max_results);
  }

  const auto entries = db_.QueryDomain("GRAMMAR");
  for (const auto& idx : entries) {
    if (!language_hint.empty() && !EqualsInsensitive(idx.language, language_hint)) continue;
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) continue;
    auto dec = database::HbinDatabaseCodec::DecodeGrammar(blk.value);
    if (!dec.ok()) continue;
    if (LowerAscii(dec.value.structure_pattern).find(key) != std::string::npos ||
        LowerAscii(dec.value.title).find(key) != std::string::npos) {
      out.push_back(std::move(dec.value));
      if (max_results > 0 && out.size() >= max_results) break;
    }
  }
  return core::Result<std::vector<database::GrammarRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::GrammarRecord>> GrammarManager::GetRelatedRules(
    const std::string& rule_or_pattern_id) {
  std::vector<std::string> related_ids;
  if (rule_or_pattern_id.rfind("SNT-", 0) == 0) {
    auto pat = LookupSentencePattern(rule_or_pattern_id);
    if (!pat.ok()) {
      return core::Result<std::vector<database::GrammarRecord>>::Error(pat.status.code,
                                                                       pat.status.message);
    }
    related_ids = pat.value.related_grammar_ids;
  } else {
    auto grm = LookupGrammarRule(rule_or_pattern_id);
    if (!grm.ok()) {
      return core::Result<std::vector<database::GrammarRecord>>::Error(grm.status.code,
                                                                       grm.status.message);
    }
    related_ids = grm.value.related_rule_ids;
  }
  return FetchGrammarIds(related_ids, "", 0);
}

GrammarLanguageCounts GrammarManager::GetLanguageCounts() const {
  GrammarLanguageCounts counts{};
  const auto gram_entries = db_.QueryDomain("GRAMMAR");
  counts.total_rules = static_cast<std::uint32_t>(gram_entries.size());
  for (const auto& idx : gram_entries) {
    const std::string lang = LowerAscii(idx.language);
    if (lang == "en") ++counts.english_rules;
    else if (lang == "hi") ++counts.hindi_rules;
    else if (lang == "hinglish") ++counts.hinglish_rules;
  }
  counts.total_patterns = static_cast<std::uint32_t>(db_.QueryDomain("SENTENCE").size());
  return counts;
}

core::Result<GrammarAnalysisResult> GrammarManager::AnalyzeInternal(
    const std::string& sentence,
    const std::string& language_hint,
    bool include_rules_and_patterns) {
  GrammarAnalysisResult res{};
  res.sentence = sentence;

  if (tokenizer::UnicodeProcessor::HasMalformedUnicode(sentence)) {
    res.valid_structure = false;
    res.agreement_passed = false;
    res.word_order_valid = false;
    res.used_fallback = true;
    res.confidence = 0.0F;
    res.structural_issues.push_back("INVALID_UTF8_OR_MALFORMED_UNICODE");
    return core::Result<GrammarAnalysisResult>::Ok(std::move(res));
  }

  const auto norm_res = tokenizer::UnicodeProcessor::Normalize(sentence);
  res.normalized_sentence = norm_res.normalized_text;

  const auto dom_script = tokenizer::UnicodeProcessor::DetectDominantScript(res.normalized_sentence);
  res.detected_script =
      (dom_script == tokenizer::ScriptType::Common) ? "Latin"
                                                    : tokenizer::UnicodeProcessor::ScriptName(dom_script);

  const auto spans = tokenizer::UnicodeProcessor::SegmentWords(res.normalized_sentence);
  std::vector<TokenInfo> tokens;
  bool has_question_mark = false;
  bool has_exclamation = false;

  for (const auto& sp : spans) {
    if (sp.is_punctuation) {
      if (sp.text == "?") has_question_mark = true;
      if (sp.text == "!") has_exclamation = true;
      continue;
    }
    if (sp.is_number) {
      TokenInfo ti{};
      ti.raw = sp.text;
      ti.lower = sp.text;
      ti.script = sp.script;
      ti.pos = "numeral";
      tokens.push_back(std::move(ti));
      continue;
    }
    TokenInfo ti{};
    ti.raw = sp.text;
    ti.lower = LowerAscii(sp.text);
    ti.script = sp.script;
    tokens.push_back(std::move(ti));
  }

  if (tokens.empty()) {
    res.detected_language = language_hint.empty() ? "en" : LowerAscii(language_hint);
    res.detected_sentence_type = has_question_mark ? "question" : "empty";
    res.valid_structure = false;
    res.agreement_passed = false;
    res.word_order_valid = false;
    res.used_fallback = true;
    res.confidence = 0.0F;
    res.structural_issues.push_back("NO_LEXICAL_TOKENS");
    return core::Result<GrammarAnalysisResult>::Ok(std::move(res));
  }

  // Language detection (span + marker aware)
  bool has_dev = false;
  bool has_lat = false;
  bool has_hg_marker = false;
  for (const auto& t : tokens) {
    if (t.script == tokenizer::ScriptType::Devanagari) has_dev = true;
    if (t.script == tokenizer::ScriptType::Latin) has_lat = true;
    if (InSet(t.lower, HgMarkers())) has_hg_marker = true;
  }

  if (!language_hint.empty()) {
    res.detected_language = LowerAscii(language_hint);
  } else if (has_dev && has_lat) {
    res.detected_language = "hinglish";
  } else if (has_dev) {
    res.detected_language = "hi";
  } else if (has_hg_marker) {
    res.detected_language = "hinglish";
  } else {
    res.detected_language = "en";
  }

  // Cross-layer lexical & morphological lookup per token
  std::unordered_set<std::string> seen_word_ids;
  std::unordered_set<std::string> seen_morph_ids;
  std::unordered_map<std::string, std::string> token_cache_pos;

  const std::string lookup_lang =
      (res.detected_language == "hinglish") ? "" : res.detected_language;

  for (auto& ti : tokens) {
    auto lex = vocab_mgr_.LookupWord(ti.raw, lookup_lang);
    if (lex.ok() && lex.value.empty() && !lookup_lang.empty()) {
      lex = vocab_mgr_.LookupWord(ti.raw, "");
    }
    if (lex.ok()) {
      for (const auto& lr : lex.value) {
        if (seen_word_ids.insert(lr.word_id).second) {
          res.linked_word_ids.push_back(lr.word_id);
        }
        if (ti.pos.empty() && !lr.pos.empty()) {
          ti.pos = LowerAscii(lr.pos);
        }
        ti.is_known_vocab = true;
      }
    }

    auto mrp = morph_mgr_.AnalyzeMorphology(ti.raw, lookup_lang);
    if (mrp.ok() && mrp.value.matches.empty() && !lookup_lang.empty()) {
      mrp = morph_mgr_.AnalyzeMorphology(ti.raw, "");
    }
    if (mrp.ok()) {
      for (const auto& wid : mrp.value.linked_word_ids) {
        if (seen_word_ids.insert(wid).second) {
          res.linked_word_ids.push_back(wid);
        }
      }
      for (const auto& mr : mrp.value.matches) {
        if (seen_morph_ids.insert(mr.morph_id).second) {
          res.linked_morph_ids.push_back(mr.morph_id);
        }
        if (!mr.base_word_id.empty() && seen_word_ids.insert(mr.base_word_id).second) {
          res.linked_word_ids.push_back(mr.base_word_id);
        }
        const bool surface_match =
            EqualsInsensitive(mr.inflected_form, ti.raw) ||
            EqualsInsensitive(mr.transformed_form, ti.raw);
        if (surface_match && ti.morph_tag.empty() && !mr.morph_category.empty()) {
          ti.morph_tag = LowerAscii(mr.morph_category);
        }
        if (surface_match && ti.pos.empty() && !mr.pos.empty()) {
          ti.pos = LowerAscii(mr.pos);
        }
      }
    }
  }

  // Classify closed-class / structural POS tags for every token
  const std::string& lang = res.detected_language;
  res.valid_structure = true;
  res.agreement_passed = true;
  res.word_order_valid = true;

  if (lang == "en") {
    for (std::size_t i = 0; i < tokens.size(); ++i) {
      auto& t = tokens[i];
      if (InSet(t.lower, EnWhWords())) {
        t.pos = "wh_word";
      } else if (InSet(t.lower, EnModals())) {
        t.pos = "modal";
      } else if (InSet(t.lower, EnAuxiliaries())) {
        t.pos = "auxiliary";
      } else if (InSet(t.lower, EnNegations())) {
        t.pos = "negation";
      } else if (InSet(t.lower, EnDeterminers())) {
        t.pos = "determiner";
      } else if (InSet(t.lower, EnPrepositions())) {
        t.pos = "preposition";
      } else if (InSet(t.lower, EnConjunctions())) {
        t.pos = "conjunction";
      } else if (t.lower == "i" || t.lower == "you" || t.lower == "he" || t.lower == "she" ||
                 t.lower == "it" || t.lower == "we" || t.lower == "they" ||
                 InSet(t.lower, EnObjPronouns())) {
        t.pos = "pronoun";
      } else if (InSet(t.lower, EnCommonAdverbs()) || EndsWith(t.lower, "ly")) {
        t.pos = "adverb";
      } else if (InSet(t.lower, EnCommonAdjectives())) {
        t.pos = "adjective";
      } else if (i > 0 &&
                 (tokens[i - 1].pos == "determiner" || tokens[i - 1].pos == "adjective") &&
                 t.lower != "is" && t.lower != "was") {
        // Syntactic NP slot after a determiner/adjective disambiguates N/V homonyms (e.g. "a clear book")
        t.pos = "noun";
      } else if (InSet(t.lower, EnBasePresentVerbs()) || InSet(t.lower, En3SgVerbs()) ||
                 InSet(t.lower, EnIrregularPastOnly()) ||
                 InSet(t.lower, EnIrregularParticiples())) {
        t.pos = "verb";
      } else if (t.pos.empty()) {
        // Positional fallback for unseen tokens (e.g. "Blorptastic widgets gleam.")
        if (i + 1 == tokens.size() && tokens.size() >= 2U) {
          t.pos = "verb";
        } else if (i == 0 && tokens.size() >= 3U) {
          t.pos = "adjective";
        } else {
          t.pos = "noun";
        }
        res.used_fallback = true;
      }
    }

    // Detect sentence type & word order
    const bool first_wh = (tokens[0].pos == "wh_word");
    const bool inverted_aux =
        (tokens[0].pos == "auxiliary" || tokens[0].pos == "modal") && tokens.size() >= 2U;
    const bool has_if_unless = std::any_of(tokens.begin(), tokens.end(), [](const TokenInfo& x) {
      return x.lower == "if" || x.lower == "unless";
    });
    const bool has_sub_conj = std::any_of(tokens.begin(), tokens.end(), [](const TokenInfo& x) {
      return x.lower == "although" || x.lower == "though" || x.lower == "because" ||
             x.lower == "since" || x.lower == "while" || x.lower == "which" ||
             (x.lower == "who" && x.pos != "wh_word");
    });
    const bool has_neg = std::any_of(tokens.begin(), tokens.end(), [](const TokenInfo& x) {
      return x.pos == "negation";
    });

    // Check passive: be_aux + past participle
    bool is_passive = false;
    for (std::size_t i = 0; i + 1 < tokens.size(); ++i) {
      if ((tokens[i].lower == "am" || tokens[i].lower == "is" || tokens[i].lower == "are" ||
           tokens[i].lower == "was" || tokens[i].lower == "were" || tokens[i].lower == "be" ||
           tokens[i].lower == "been") &&
          (InSet(tokens[i + 1].lower, EnIrregularParticiples()) ||
           EndsWith(tokens[i + 1].lower, "ed") || EndsWith(tokens[i + 1].lower, "en"))) {
        is_passive = true;
        tokens[i + 1].pos = "verb";
        break;
      }
    }

    if (has_question_mark || first_wh || inverted_aux) {
      res.detected_sentence_type = "question";
      res.detected_word_order = (inverted_aux || first_wh) ? "SVO_Inverted" : "SVO";
    } else if (has_if_unless) {
      res.detected_sentence_type = "conditional";
      res.detected_word_order = "Subordinate_Main";
    } else if (has_sub_conj) {
      res.detected_sentence_type = "complex";
      res.detected_word_order = "SVO";
    } else if ((tokens[0].pos == "verb" && !InSet(tokens[0].lower, EnIrregularPastOnly())) ||
               tokens[0].lower == "please") {
      res.detected_sentence_type = "command";
      res.detected_word_order = "VO_Imperative";
    } else if (is_passive) {
      res.detected_sentence_type = "statement";
      res.detected_word_order = "SVO_Passive";
    } else if (has_neg) {
      res.detected_sentence_type = "negative";
      res.detected_word_order = "SVO_Negated";
    } else {
      res.detected_sentence_type = has_exclamation ? "exclamation" : "statement";
      res.detected_word_order = "SVO";
    }

    // Find finite verb/auxiliary position & build grammatical relations
    std::size_t aux_idx = tokens.size();
    std::size_t main_verb_idx = tokens.size();
    std::size_t subj_idx = tokens.size();

    if (res.detected_word_order == "SVO_Inverted" && inverted_aux) {
      aux_idx = 0;
      if (tokens.size() >= 2U) subj_idx = 1;
      for (std::size_t i = 2; i < tokens.size(); ++i) {
        if (tokens[i].pos == "verb") {
          main_verb_idx = i;
          break;
        }
      }
    } else {
      for (std::size_t i = 0; i < tokens.size(); ++i) {
        if (tokens[i].pos == "auxiliary" || tokens[i].pos == "modal") {
          if (aux_idx == tokens.size()) aux_idx = i;
        } else if (tokens[i].pos == "verb") {
          main_verb_idx = i;
          break;
        }
      }
      const std::size_t pivot = std::min(aux_idx, main_verb_idx);
      // Subject head is the noun/pronoun before pivot (stopping before any prepositional 'of' modifier)
      std::size_t limit = pivot;
      for (std::size_t i = 0; i < pivot; ++i) {
        if (tokens[i].pos == "preposition") {
          limit = i;
          break;
        }
      }
      for (std::size_t i = limit; i > 0; --i) {
        if (tokens[i - 1].pos == "noun" || tokens[i - 1].pos == "pronoun") {
          subj_idx = i - 1;
          break;
        }
      }
    }

    const std::string verb_head =
        (main_verb_idx < tokens.size()) ? tokens[main_verb_idx].raw
                                        : ((aux_idx < tokens.size()) ? tokens[aux_idx].raw : "");

    // Collect post-verb NP heads for direct_object / indirect_object classification
    std::vector<std::size_t> post_verb_np_heads;
    const std::size_t obj_start =
        (main_verb_idx < tokens.size()) ? main_verb_idx + 1
                                        : ((aux_idx < tokens.size()) ? aux_idx + 1 : tokens.size());
    bool after_prep = false;
    for (std::size_t i = obj_start; i < tokens.size(); ++i) {
      if (tokens[i].pos == "preposition") {
        after_prep = true;
        continue;
      }
      if (tokens[i].pos == "conjunction") {
        after_prep = false;
        continue;
      }
      if (!after_prep && (tokens[i].pos == "noun" || tokens[i].pos == "pronoun")) {
        // Check if followed immediately by another noun (noun adjunct)
        if (i + 1 < tokens.size() && tokens[i + 1].pos == "noun") {
          continue;
        }
        post_verb_np_heads.push_back(i);
      }
    }

    for (std::size_t i = 0; i < tokens.size(); ++i) {
      GrammaticalRelation rel{};
      rel.token = tokens[i].raw;
      rel.pos = tokens[i].pos;
      rel.features = tokens[i].morph_tag;
      if (i == subj_idx) {
        rel.relation_type = "subject";
        rel.head_token = verb_head;
      } else if (i == main_verb_idx) {
        rel.relation_type = "verb";
        rel.head_token = (subj_idx < tokens.size()) ? tokens[subj_idx].raw : "";
      } else if (i == aux_idx) {
        rel.relation_type = (tokens[i].pos == "modal") ? "modal" : "auxiliary";
        rel.head_token = verb_head;
      } else if (post_verb_np_heads.size() >= 2U && i == post_verb_np_heads[0]) {
        rel.relation_type = "indirect_object";
        rel.head_token = verb_head;
      } else if (!post_verb_np_heads.empty() && i == post_verb_np_heads.back()) {
        rel.relation_type = "direct_object";
        rel.head_token = verb_head;
      } else {
        rel.relation_type = tokens[i].pos;
        rel.head_token = verb_head;
      }
      res.relations.push_back(std::move(rel));
    }

    // --- English Grammar Error & Agreement Checks ---
    // 1. Paired 'although/though ... but' clause error
    bool has_although = false;
    bool has_but = false;
    for (const auto& t : tokens) {
      if (t.lower == "although" || t.lower == "though") has_although = true;
      if (t.lower == "but") has_but = true;
    }
    if (has_although && has_but) {
      res.valid_structure = false;
      res.structural_issues.push_back("EN_PAIRED_ALTHOUGH_BUT_CLAUSE_ERROR");
    }

    // 2. Do-support / Modal double inflection check ("Did she wrote", "She cans answers")
    if (aux_idx < tokens.size() && main_verb_idx < tokens.size() && aux_idx < main_verb_idx) {
      const std::string& aux_tok = tokens[aux_idx].lower;
      const std::string& mv_tok = tokens[main_verb_idx].lower;
      if (aux_tok == "do" || aux_tok == "does" || aux_tok == "did" ||
          InSet(aux_tok, EnModals())) {
        const bool is_past_or_3sg =
            InSet(mv_tok, EnIrregularPastOnly()) || InSet(mv_tok, En3SgVerbs()) ||
            EndsWith(mv_tok, "ed") || tokens[main_verb_idx].morph_tag == "past" ||
            tokens[main_verb_idx].morph_tag == "past_tense" ||
            tokens[main_verb_idx].morph_tag == "3sg_present";
        if (is_past_or_3sg) {
          res.valid_structure = false;
          res.agreement_passed = false;
          res.structural_issues.push_back("EN_AUX_DOUBLE_INFLECTION");
        }
      }
    }

    // 3. Finite Subject-Verb Agreement check
    if (subj_idx < tokens.size() &&
        res.detected_word_order != "SVO_Inverted" &&
        res.detected_sentence_type != "command") {
      const auto& subj = tokens[subj_idx];
      bool subj_sg3 = InSet(subj.lower, EnSubjPronSg3());
      bool subj_pl = InSet(subj.lower, EnSubjPronPl());
      if (!subj_sg3 && !subj_pl && subj.lower != "i") {
        // Lexical noun number check (check morphology or plural -s ending)
        if (subj.morph_tag == "plural" ||
            (EndsWith(subj.lower, "s") && !EndsWith(subj.lower, "ss") &&
             !EndsWith(subj.lower, "is") && subj.lower.size() > 3U)) {
          subj_pl = true;
        } else {
          subj_sg3 = true;
        }
      }
      // Check coordinated subjects ("A and B") before verb
      const std::size_t finite_idx =
          (aux_idx < main_verb_idx) ? aux_idx : main_verb_idx;
      for (std::size_t i = 0; i < finite_idx && i < tokens.size(); ++i) {
        if (tokens[i].lower == "and") {
          subj_sg3 = false;
          subj_pl = true;
          break;
        }
      }

      if (finite_idx < tokens.size()) {
        const auto& fv = tokens[finite_idx];
        const bool fv_is_modal = (fv.pos == "modal");
        const bool fv_is_past_only =
            InSet(fv.lower, EnIrregularPastOnly()) ||
            (EndsWith(fv.lower, "ed") && !InSet(fv.lower, EnBasePresentVerbs())) ||
            fv.morph_tag == "past";
        if (!fv_is_modal && !fv_is_past_only) {
          if (subj_sg3) {
            if (fv.lower == "are" || fv.lower == "were" || fv.lower == "have" ||
                fv.lower == "do" || InSet(fv.lower, EnBasePresentVerbs())) {
              res.valid_structure = false;
              res.agreement_passed = false;
              res.structural_issues.push_back("EN_SV_AGREEMENT_3SG_MISMATCH");
            }
          } else if (subj_pl) {
            if (fv.lower == "is" || fv.lower == "was" || fv.lower == "has" ||
                fv.lower == "does" || InSet(fv.lower, En3SgVerbs()) ||
                fv.morph_tag == "3sg_present") {
              res.valid_structure = false;
              res.agreement_passed = false;
              res.structural_issues.push_back("EN_SV_AGREEMENT_PLURAL_MISMATCH");
            }
          } else if (subj.lower == "i") {
            if (fv.lower == "is" || fv.lower == "are" || fv.lower == "has" ||
                fv.lower == "does" || InSet(fv.lower, En3SgVerbs())) {
              res.valid_structure = false;
              res.agreement_passed = false;
              res.structural_issues.push_back("EN_SV_AGREEMENT_1SG_MISMATCH");
            }
          }
        }
      }
    }
  } else if (lang == "hi") {
    // Classify Hindi Devanagari tokens
    bool has_ergative = false;
    bool has_obj_ko = false;
    bool has_aap = false;
    std::size_t erg_idx = tokens.size();

    for (std::size_t i = 0; i < tokens.size(); ++i) {
      auto& t = tokens[i];
      if (InSet(t.raw, HiErgativeForms())) {
        has_ergative = true;
        if (erg_idx == tokens.size()) erg_idx = i;
      }
      if (InSet(t.raw, HiObjectKoForms())) {
        has_obj_ko = true;
      }
      if (t.raw == "आप" || t.raw == "आपने" || t.raw == "आपको") {
        has_aap = true;
      }

      if (InSet(t.raw, HiPostpositions()) || InSet(t.raw, HiErgativeForms()) ||
          InSet(t.raw, HiObjectKoForms())) {
        if (t.raw == "मैंने" || t.raw == "उसने" || t.raw == "उन्होंने" || t.raw == "हमने" ||
            t.raw == "तुमने" || t.raw == "आपने" || t.raw == "किसने") {
          t.pos = "pronoun";
        } else {
          t.pos = "postposition";
        }
      } else if (InSet(t.raw, HiWhWords())) {
        t.pos = "wh_word";
      } else if (InSet(t.raw, HiNegations())) {
        t.pos = "negation";
      } else if (InSet(t.raw, HiConjunctions())) {
        t.pos = "conjunction";
      } else if (InSet(t.raw, HiAuxWords())) {
        t.pos = "auxiliary";
      } else if (t.raw == "मैं" || t.raw == "हम" || t.raw == "तू" || t.raw == "तुम" ||
                 t.raw == "आप" || t.raw == "वह" || t.raw == "वे" || t.raw == "यह" ||
                 t.raw == "ये" || t.raw == "मुझे" || t.raw == "हमें" || t.raw == "उसे") {
        t.pos = "pronoun";
      } else if (InSet(t.raw, HiFemNouns()) || InSet(t.raw, HiMascNouns()) ||
                 t.pos == "noun") {
        t.pos = "noun";
      } else if (IsHiFemVerb(t.raw) || IsHiMascSgVerb(t.raw) || IsHiPluralVerb(t.raw) ||
                 t.raw == "प\u095D" || t.raw == "लिख" || t.raw == "कर" || t.raw == "जा" ||
                 t.raw == "आ" || t.raw == "देख" || t.raw == "सुन" || t.raw == "बोल" ||
                 t.raw == "खा" || t.raw == "पी" || t.raw == "रख" || t.raw == "चल") {
        t.pos = "verb";
      } else if (t.pos.empty()) {
        t.pos = (i + 1 == tokens.size() && tokens.size() >= 2U) ? "verb" : "noun";
      }
    }

    res.detected_sentence_type =
        (has_question_mark ||
         std::any_of(tokens.begin(), tokens.end(),
                     [](const TokenInfo& x) { return x.pos == "wh_word"; }))
            ? "question"
            : (std::any_of(tokens.begin(), tokens.end(),
                           [](const TokenInfo& x) { return x.pos == "negation"; })
                   ? "negative"
                   : "statement");
    res.detected_word_order = has_ergative ? "SOV_Ergative" : "SOV";

    // Identify subject, object, main verb, auxiliaries
    const std::size_t subj_idx = 0;
    std::size_t verb_idx = tokens.size();
    for (std::size_t i = tokens.size(); i > 0; --i) {
      if (tokens[i - 1].pos == "verb") {
        verb_idx = i - 1;
        break;
      }
    }
    if (verb_idx == tokens.size() && tokens.size() >= 2U) {
      for (std::size_t i = tokens.size(); i > 0; --i) {
        if (tokens[i - 1].pos == "auxiliary") {
          verb_idx = i - 1;
          break;
        }
      }
    }
    std::size_t obj_idx = tokens.size();
    for (std::size_t i = (has_ergative ? erg_idx + 1 : 1); i < verb_idx; ++i) {
      if (tokens[i].pos == "noun" && obj_idx == tokens.size()) {
        obj_idx = i;
      }
    }

    const std::string verb_head = (verb_idx < tokens.size()) ? tokens[verb_idx].raw : "";
    for (std::size_t i = 0; i < tokens.size(); ++i) {
      GrammaticalRelation rel{};
      rel.token = tokens[i].raw;
      rel.pos = tokens[i].pos;
      rel.features = tokens[i].morph_tag;
      if (i == subj_idx) {
        rel.relation_type = "subject";
        rel.head_token = verb_head;
      } else if (i == obj_idx) {
        rel.relation_type = "direct_object";
        rel.head_token = verb_head;
      } else if (i == verb_idx) {
        rel.relation_type = "verb";
        rel.head_token = tokens[subj_idx].raw;
      } else {
        rel.relation_type = tokens[i].pos;
        rel.head_token = verb_head;
      }
      res.relations.push_back(std::move(rel));
    }

    // --- Hindi Grammatical Checks ---
    // 1. Oblique case violation (-आ masc noun before postposition, e.g., "लड़का ने", "कमरा में")
    for (std::size_t i = 0; i + 1 < tokens.size(); ++i) {
      if (tokens[i + 1].pos == "postposition" && InSet(tokens[i].raw, HiObliqueRequiredAaMasc())) {
        res.valid_structure = false;
        res.agreement_passed = false;
        res.structural_issues.push_back("HI_OBLIQUE_SINGULAR_CASE_VIOLATION");
      }
    }

    // Determine verb cluster features across all verb & auxiliary tokens
    bool verb_fem = false;
    bool verb_masc_sg = false;
    bool verb_pl = false;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
      if (tokens[i].pos == "verb" || tokens[i].pos == "auxiliary" || i + 1 == tokens.size()) {
        if (IsHiFemVerb(tokens[i].raw)) verb_fem = true;
        if (IsHiMascSgVerb(tokens[i].raw)) verb_masc_sg = true;
        if (IsHiPluralVerb(tokens[i].raw)) verb_pl = true;
      }
    }

    // 2. Honorific 'आप' agreement
    if (has_aap && !has_ergative && verb_masc_sg && !verb_pl) {
      res.valid_structure = false;
      res.agreement_passed = false;
      res.structural_issues.push_back("HI_HONORIFIC_AAP_AGREEMENT_MISMATCH");
    }

    // 3. Split-Ergative 'ने' & blocked 'ने + को'
    if (has_ergative) {
      if (has_obj_ko) {
        // Both 'ने' and 'को' block agreement -> neutral masculine singular required
        if (verb_fem || verb_pl) {
          res.valid_structure = false;
          res.agreement_passed = false;
          res.structural_issues.push_back("HI_ERGATIVE_KO_DEFAULT_MASC_SG_VIOLATION");
        }
      } else if (obj_idx < tokens.size()) {
        const std::string& obj_tok = tokens[obj_idx].raw;
        const bool obj_fem = InSet(obj_tok, HiFemNouns()) ||
                             (EndsWith(obj_tok, "\xE0\xA5\x80") && !InSet(obj_tok, HiMascNouns()));
        const bool obj_masc = InSet(obj_tok, HiMascNouns());
        if (obj_fem && verb_masc_sg && !verb_fem) {
          res.valid_structure = false;
          res.agreement_passed = false;
          res.structural_issues.push_back("HI_ERGATIVE_OBJECT_GENDER_MISMATCH");
        } else if (obj_masc && verb_fem) {
          res.valid_structure = false;
          res.agreement_passed = false;
          res.structural_issues.push_back("HI_ERGATIVE_OBJECT_GENDER_MISMATCH");
        }
      }
    } else {
      // Nominative agreement with subject
      const std::string& subj_tok = tokens[subj_idx].raw;
      const bool subj_fem = InSet(subj_tok, HiFemNouns()) ||
                            (EndsWith(subj_tok, "\xE0\xA5\x80") && !InSet(subj_tok, HiMascNouns()));
      const bool subj_masc = InSet(subj_tok, HiMascNouns());
      if (subj_fem && verb_masc_sg && !verb_fem) {
        res.valid_structure = false;
        res.agreement_passed = false;
        res.structural_issues.push_back("HI_NOMINATIVE_SUBJECT_FEM_MISMATCH");
      } else if (subj_masc && verb_fem && subj_tok != "मैं") {
        res.valid_structure = false;
        res.agreement_passed = false;
        res.structural_issues.push_back("HI_NOMINATIVE_SUBJECT_MASC_MISMATCH");
      }
    }
  } else {
    // Hinglish grammar analysis & code-switching validation
    res.detected_word_order = "SOV_Mixed";
    bool has_wh = false;
    bool has_en_neg = false;
    bool has_hi_neg = false;
    bool has_ergative = false;
    std::size_t erg_idx = tokens.size();

    for (std::size_t i = 0; i < tokens.size(); ++i) {
      auto& t = tokens[i];
      if (InSet(t.lower, HgErgatives())) {
        has_ergative = true;
        if (erg_idx == tokens.size()) erg_idx = i;
      }
      if (InSet(t.lower, EnNegations())) has_en_neg = true;
      if (t.lower == "nahi" || t.lower == "nahin" || t.lower == "mat" || t.lower == "na") {
        has_hi_neg = true;
      }
      if (t.lower == "kya" || t.lower == "kyun" || t.lower == "kyon" || t.lower == "kab" ||
          t.lower == "kaise" || t.lower == "kahan" || t.lower == "kaun" ||
          InSet(t.lower, EnWhWords())) {
        has_wh = true;
        t.pos = "wh_word";
      } else if (InSet(t.lower, HgPostpositions())) {
        t.pos = "postposition";
      } else if (InSet(t.lower, EnPrepositions())) {
        t.pos = "preposition";
      } else if (InSet(t.lower, HgLightVerbs())) {
        t.pos = "auxiliary";
      } else if (InSet(t.lower, EnNegations()) || t.lower == "nahi" || t.lower == "nahin" ||
                 t.lower == "mat") {
        t.pos = "negation";
      } else if (t.lower == "main" || t.lower == "maine" || t.lower == "mujhe" ||
                 t.lower == "tum" || t.lower == "tumne" || t.lower == "aap" ||
                 t.lower == "aapne" || t.lower == "you" || t.lower == "i") {
        t.pos = "pronoun";
      } else if (t.pos.empty()) {
        t.pos = (i == tokens.size() - 1U) ? "verb" : "noun";
      }
    }

    res.detected_sentence_type =
        (has_question_mark || has_wh) ? "question"
                                      : ((has_en_neg || has_hi_neg) ? "negative" : "statement");

    const std::string verb_head = tokens.back().raw;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
      GrammaticalRelation rel{};
      rel.token = tokens[i].raw;
      rel.pos = tokens[i].pos;
      rel.features = tokens[i].morph_tag;
      rel.relation_type = (i == 0) ? "subject" : ((i + 1 == tokens.size()) ? "verb" : tokens[i].pos);
      rel.head_token = verb_head;
      res.relations.push_back(std::move(rel));
    }

    // 1. Doubled negation ("Don't ... mat karo")
    if (has_en_neg && has_hi_neg) {
      res.valid_structure = false;
      res.agreement_passed = false;
      res.structural_issues.push_back("HG_DOUBLED_NEGATION");
    }

    // 2. Doubled adposition ("In phone mein", "On table par", "For you ke liye")
    for (std::size_t i = 0; i + 2 < tokens.size(); ++i) {
      if (tokens[i].pos == "preposition") {
        for (std::size_t j = i + 1; j < std::min(tokens.size(), i + 4U); ++j) {
          if (tokens[j].lower == "mein" || tokens[j].lower == "me" || tokens[j].lower == "par" ||
              tokens[j].lower == "pe" || tokens[j].lower == "liye" || tokens[j].lower == "saath" ||
              tokens[j].lower == "tak") {
            res.valid_structure = false;
            res.word_order_valid = false;
            res.agreement_passed = false;
            res.structural_issues.push_back("HG_DOUBLED_ADPOSITION");
            break;
          }
        }
      }
    }

    // 3. Inflected English verb immediately before Hindi light verb ("attended karunga")
    for (std::size_t i = 1; i < tokens.size(); ++i) {
      if (InSet(tokens[i].lower, HgLightVerbs())) {
        const std::string& prev = tokens[i - 1].lower;
        const bool is_ing_noun =
            (prev == "meeting" || prev == "gaming" || prev == "training" || prev == "testing" ||
             prev == "shopping" || prev == "booking" || prev == "coding" || prev == "setting");
        const bool inflected_en =
            EndsWith(prev, "ed") || InSet(prev, En3SgVerbs()) ||
            (EndsWith(prev, "ing") && !is_ing_noun) || InSet(prev, EnIrregularPastOnly());
        if (inflected_en) {
          res.valid_structure = false;
          res.agreement_passed = false;
          res.structural_issues.push_back("HG_INFLECTED_VERB_WITH_LIGHT_VERB");
        }
      }
    }

    // 4. Hinglish ergative concord with loan nouns ("Maine file check kiya" vs "Maine file check ki")
    if (has_ergative) {
      bool has_fem_obj = false;
      bool has_masc_obj = false;
      for (std::size_t i = erg_idx + 1; i < tokens.size(); ++i) {
        if (InSet(tokens[i].lower, HgFemLoanNouns())) has_fem_obj = true;
        if (InSet(tokens[i].lower, HgMascLoanNouns())) has_masc_obj = true;
      }
      bool ended_masc = false;
      bool ended_fem = false;
      for (std::size_t i = tokens.size(); i > 0; --i) {
        const auto& lv = tokens[i - 1].lower;
        if (lv == "kiya" || lv == "diya" || lv == "liya" || lv == "tha" || lv == "hua") {
          ended_masc = true;
          break;
        }
        if (lv == "ki" || lv == "di" || lv == "li" || lv == "thi" || lv == "hui") {
          ended_fem = true;
          break;
        }
        if (InSet(lv, HgLightVerbs())) break;
      }
      if (has_fem_obj && ended_masc && !has_masc_obj) {
        res.valid_structure = false;
        res.agreement_passed = false;
        res.structural_issues.push_back("HG_ERGATIVE_FEMININE_LOAN_MISMATCH");
      } else if (has_masc_obj && ended_fem && !has_fem_obj) {
        res.valid_structure = false;
        res.agreement_passed = false;
        res.structural_issues.push_back("HG_ERGATIVE_MASCULINE_LOAN_MISMATCH");
      }
    }
  }

  if (include_rules_and_patterns) {
    // Collect top applicable grammar rules fast via lookup index
    std::unordered_set<std::string> seen_gids;
    auto push_rules = [&](const std::string& cat, std::size_t limit) {
      auto r = LookupByCategory(cat, lang, limit);
      if (r.ok()) {
        for (auto& g : r.value) {
          if (seen_gids.insert(g.grammar_id).second) {
            res.applicable_rules.push_back(std::move(g));
          }
        }
      }
    };
    push_rules("sentence_structure", 2U);
    push_rules("grammatical_agreement", 2U);
    if (res.detected_word_order == "SVO_Passive") push_rules("verbs", 2U);
    if (res.detected_word_order == "SOV_Ergative") push_rules("postpositions", 2U);
    if (res.detected_sentence_type == "question") push_rules("moods", 2U);
    if (res.applicable_rules.empty()) {
      auto fallback_rules = LookupByLanguage(lang, 3U);
      if (fallback_rules.ok()) res.applicable_rules = std::move(fallback_rules.value);
    }

    auto pats = GetSentencePatterns(lang, res.detected_sentence_type);
    if (pats.ok()) {
      for (std::size_t i = 0; i < pats.value.size() && i < 3U; ++i) {
        res.matched_patterns.push_back(std::move(pats.value[i]));
      }
    }
  }

  res.confidence = res.valid_structure ? (res.used_fallback ? 0.72F : 0.96F) : 0.25F;
  return core::Result<GrammarAnalysisResult>::Ok(std::move(res));
}

core::Result<GrammarAnalysisResult> GrammarManager::ValidateSentenceStructure(
    const std::string& sentence, const std::string& language_hint) {
  return AnalyzeInternal(sentence, language_hint, false);
}

core::Result<GrammarAnalysisResult> GrammarManager::AnalyzeGrammaticalRelations(
    const std::string& sentence, const std::string& language_hint) {
  return AnalyzeInternal(sentence, language_hint, true);
}

core::Result<GrammarAnalysisResult> GrammarManager::CheckAgreement(
    const std::string& sentence, const std::string& language_hint) {
  return AnalyzeInternal(sentence, language_hint, false);
}

core::Result<std::vector<database::GrammarRecord>> GrammarManager::GetApplicableRules(
    const std::string& sentence, const std::string& language_hint) {
  auto analyzed = AnalyzeInternal(sentence, language_hint, true);
  if (!analyzed.ok()) {
    return core::Result<std::vector<database::GrammarRecord>>::Error(analyzed.status.code,
                                                                     analyzed.status.message);
  }
  return core::Result<std::vector<database::GrammarRecord>>::Ok(
      std::move(analyzed.value.applicable_rules));
}

}  // namespace friday::grammar
