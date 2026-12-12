#include "friday/database/domain_managers.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

#include "friday/database/hbin_database_io.hpp"

namespace friday::grammar {

namespace {

std::string LowerAscii(std::string_view sv) {
  std::string out(sv);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

}  // namespace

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

}  // namespace friday::grammar
