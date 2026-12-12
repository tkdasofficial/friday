#include "friday/database/domain_managers.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>

#include "friday/database/hbin_database_io.hpp"

namespace friday::intent {

namespace {

std::string LowerAscii(std::string_view sv) {
  std::string out(sv);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

bool IsCommonFunctionWord(std::string_view w) {
  static constexpr auto kStopwords = std::to_array<std::string_view>({
      "a", "an", "the", "is", "are", "was", "were", "am", "you", "i", "me", "my",
      "it", "this", "that", "to", "for", "of", "in", "on", "hai", "ho", "ka", "ki", "ke",
  });
  return std::find(kStopwords.begin(), kStopwords.end(), w) != kStopwords.end();
}

std::vector<std::string> SplitWords(std::string_view sv) {
  std::vector<std::string> words;
  std::string current;
  for (unsigned char c : sv) {
    if (std::isspace(c) || c == '?' || c == '!' || c == '.' || c == ',' || c == ';') {
      if (!current.empty()) {
        words.push_back(LowerAscii(current));
        current.clear();
      }
    } else {
      current.push_back(static_cast<char>(c));
    }
  }
  if (!current.empty()) {
    words.push_back(LowerAscii(current));
  }
  return words;
}

bool HasIndirectRequestCue(std::string_view lower_input) {
  return lower_input.find("could you") != std::string_view::npos ||
         lower_input.find("can you") != std::string_view::npos ||
         lower_input.find("would you") != std::string_view::npos ||
         lower_input.find("will you please") != std::string_view::npos ||
         lower_input.find("क्या आप") != std::string_view::npos ||
         lower_input.find("thoda") != std::string_view::npos;
}

}  // namespace

core::Result<std::vector<database::IntentRecord>> IntentManager::GetAllIntents() {
  std::vector<database::IntentRecord> out;
  const auto entries = db_.QueryDomain("INTENT");
  for (const auto& idx : entries) {
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) {
      return core::Result<std::vector<database::IntentRecord>>::Error(blk.status.code,
                                                                      blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodeIntent(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::IntentRecord>>::Error(dec.status.code,
                                                                      dec.status.message);
    }
    out.push_back(std::move(dec.value));
  }
  return core::Result<std::vector<database::IntentRecord>>::Ok(std::move(out));
}

core::Result<database::IntentRecord> IntentManager::ClassifyText(
    const std::string& normalized_text, const std::string& language) {
  auto all = GetAllIntents();
  if (!all.ok()) {
    return core::Result<database::IntentRecord>::Error(all.status.code, all.status.message);
  }
  if (all.value.empty()) {
    return core::Result<database::IntentRecord>::Error(core::ErrorCode::NotFound,
                                                      "No intent records indexed");
  }

  const std::string lower_input = LowerAscii(normalized_text);
  const auto input_tokens = SplitWords(lower_input);
  const std::string target_lang = LowerAscii(language);
  const bool indirect_cue = HasIndirectRequestCue(lower_input);

  int best_score = -1;
  std::size_t best_idx = 0;

  for (std::size_t i = 0; i < all.value.size(); ++i) {
    const auto& r = all.value[i];
    int score = 0;

    if (!target_lang.empty() &&
        (LowerAscii(r.language) == target_lang || LowerAscii(r.language) == "multilingual" ||
         LowerAscii(r.language) == "mixed")) {
      score += 2;
    }

    for (const auto& ex : r.examples) {
      const std::string lower_ex = LowerAscii(ex);
      if (lower_ex == lower_input) {
        score += 100;
      } else if (!lower_ex.empty() && lower_input.find(lower_ex) != std::string::npos) {
        score += 30;
      }
      const auto ex_tokens = SplitWords(lower_ex);
      for (const auto& tok : input_tokens) {
        if (tok.size() <= 1) continue;
        if (std::find(ex_tokens.begin(), ex_tokens.end(), tok) != ex_tokens.end()) {
          score += IsCommonFunctionWord(tok) ? 1 : 8;
        }
      }
    }

    // Pragmatic cue boosts distinguishing indirect requests from literal questions
    if (r.category == "indirect" || r.intent_name == "indirect_request") {
      if (indirect_cue) {
        score += 36;
      }
    } else if (r.intent_name == "information_question") {
      if (!indirect_cue) {
        if (lower_input.find('?') != std::string::npos) score += 10;
        if (lower_input.find("where ") != std::string::npos ||
            lower_input.find("what ") != std::string::npos ||
            lower_input.find("who ") != std::string::npos ||
            lower_input.find("when ") != std::string::npos ||
            lower_input.find("why") != std::string::npos ||
            lower_input.find("कहाँ") != std::string::npos ||
            lower_input.find("kahan") != std::string::npos ||
            lower_input.find("क्या") != std::string::npos) {
          score += 18;
        }
      }
    } else if (r.category == "greeting" || r.intent_name == "greeting") {
      if (lower_input.find("hello") != std::string::npos ||
          lower_input.find("hi ") != std::string::npos ||
          lower_input == "hi" ||
          lower_input.find("namaste") != std::string::npos ||
          lower_input.find("नमस्ते") != std::string::npos) {
        score += 24;
      }
    } else if (r.category == "request" || r.intent_name == "need_request") {
      if (lower_input.find("chahiye") != std::string::npos ||
          lower_input.find("चाहिए") != std::string::npos ||
          lower_input.find("need ") != std::string::npos ||
          lower_input.find("give me") != std::string::npos) {
        score += 20;
      }
    } else if (r.category == "correction" || r.intent_name == "user_correction") {
      if (lower_input.find("actually") != std::string::npos ||
          lower_input.find("no i meant") != std::string::npos ||
          lower_input.find("nahi mera matlab") != std::string::npos ||
          lower_input.find("नहीं मेरा मतलब") != std::string::npos) {
        score += 26;
      }
    }

    if (score > best_score) {
      best_score = score;
      best_idx = i;
    }
  }

  return core::Result<database::IntentRecord>::Ok(all.value[best_idx]);
}

}  // namespace friday::intent
