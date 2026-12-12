#include "friday/database/domain_managers.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

#include "friday/database/hbin_database_io.hpp"

namespace friday::response {

namespace {

std::string LowerAscii(std::string_view sv) {
  std::string out(sv);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

}  // namespace

core::Result<std::vector<database::PragmaticsRecord>> ResponseKnowledgeManager::GetPragmatics(
    const std::string& language) {
  std::vector<database::PragmaticsRecord> out;
  const std::string target = LowerAscii(language);
  const auto entries = db_.QueryDomain("PRAGMATICS");
  for (const auto& idx : entries) {
    if (!target.empty() && LowerAscii(idx.language) != target &&
        LowerAscii(idx.language) != "multi") {
      continue;
    }
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) {
      return core::Result<std::vector<database::PragmaticsRecord>>::Error(blk.status.code,
                                                                          blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodePragmatics(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::PragmaticsRecord>>::Error(dec.status.code,
                                                                          dec.status.message);
    }
    out.push_back(std::move(dec.value));
  }
  return core::Result<std::vector<database::PragmaticsRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::ResponseKnowledgeRecord>>
ResponseKnowledgeManager::GetResponseKnowledge(const std::string& language) {
  std::vector<database::ResponseKnowledgeRecord> out;
  const std::string target = LowerAscii(language);
  const auto entries = db_.QueryDomain("RESPONSE");
  for (const auto& idx : entries) {
    if (!target.empty() && LowerAscii(idx.language) != target &&
        LowerAscii(idx.language) != "multi") {
      continue;
    }
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) {
      return core::Result<std::vector<database::ResponseKnowledgeRecord>>::Error(
          blk.status.code, blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodeResponseKnowledge(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::ResponseKnowledgeRecord>>::Error(
          dec.status.code, dec.status.message);
    }
    out.push_back(std::move(dec.value));
  }
  return core::Result<std::vector<database::ResponseKnowledgeRecord>>::Ok(std::move(out));
}

}  // namespace friday::response
