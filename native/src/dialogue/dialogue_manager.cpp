#include "friday/database/domain_managers.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

#include "friday/database/hbin_database_io.hpp"

namespace friday::dialogue {

namespace {

std::string LowerAscii(std::string_view sv) {
  std::string out(sv);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

}  // namespace

core::Result<std::vector<database::DialogueTurnRecord>> DialogueManager::GetConversation(
    const std::string& conversation_id) {
  std::vector<database::DialogueTurnRecord> out;
  const auto entries = db_.QuerySubKey("DIALOGUE", conversation_id);
  for (const auto& idx : entries) {
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) {
      return core::Result<std::vector<database::DialogueTurnRecord>>::Error(blk.status.code,
                                                                            blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodeDialogueTurn(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::DialogueTurnRecord>>::Error(dec.status.code,
                                                                            dec.status.message);
    }
    out.push_back(std::move(dec.value));
  }
  std::sort(out.begin(), out.end(),
            [](const auto& a, const auto& b) { return a.turn_id < b.turn_id; });
  return core::Result<std::vector<database::DialogueTurnRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::DialogueTurnRecord>> DialogueManager::GetByLanguage(
    const std::string& language) {
  std::vector<database::DialogueTurnRecord> out;
  const std::string target = LowerAscii(language);
  const auto entries = db_.QueryDomain("DIALOGUE");
  for (const auto& idx : entries) {
    if (!target.empty() && LowerAscii(idx.language) != target) {
      continue;
    }
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) {
      return core::Result<std::vector<database::DialogueTurnRecord>>::Error(blk.status.code,
                                                                            blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodeDialogueTurn(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::DialogueTurnRecord>>::Error(dec.status.code,
                                                                            dec.status.message);
    }
    out.push_back(std::move(dec.value));
  }
  std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
    if (a.conversation_id != b.conversation_id) return a.conversation_id < b.conversation_id;
    return a.turn_id < b.turn_id;
  });
  return core::Result<std::vector<database::DialogueTurnRecord>>::Ok(std::move(out));
}

}  // namespace friday::dialogue
