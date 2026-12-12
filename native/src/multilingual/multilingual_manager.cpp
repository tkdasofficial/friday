#include "friday/database/domain_managers.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

#include "friday/database/hbin_database_io.hpp"

namespace friday::multilingual {

namespace {

std::string LowerAscii(std::string_view sv) {
  std::string out(sv);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

bool MatchField(std::string_view field, std::string_view needle_lower) {
  if (field.empty() || needle_lower.empty()) return false;
  const std::string f = LowerAscii(field);
  return f == needle_lower || f.find(needle_lower) != std::string::npos ||
         needle_lower.find(f) != std::string::npos;
}

}  // namespace

core::Result<std::vector<database::MultilingualRecord>>
MultilingualManager::FindConceptEquivalents(const std::string& text_or_concept) {
  std::vector<database::MultilingualRecord> out;
  if (text_or_concept.empty()) {
    return core::Result<std::vector<database::MultilingualRecord>>::Ok(std::move(out));
  }
  const std::string needle = LowerAscii(text_or_concept);

  const auto sub = db_.QuerySubKey("MULTILINGUAL", text_or_concept);
  if (!sub.empty()) {
    for (const auto& idx : sub) {
      auto blk = db_.LoadRecordBlock(idx.record_id);
      if (!blk.ok()) continue;
      auto dec = database::HbinDatabaseCodec::DecodeMultilingual(blk.value);
      if (dec.ok()) out.push_back(std::move(dec.value));
    }
    if (!out.empty()) {
      return core::Result<std::vector<database::MultilingualRecord>>::Ok(std::move(out));
    }
  }

  const auto entries = db_.QueryDomain("MULTILINGUAL");
  for (const auto& idx : entries) {
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) {
      return core::Result<std::vector<database::MultilingualRecord>>::Error(blk.status.code,
                                                                            blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodeMultilingual(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::MultilingualRecord>>::Error(dec.status.code,
                                                                            dec.status.message);
    }
    const auto& r = dec.value;
    if (MatchField(r.concept_id, needle) || MatchField(r.english_text, needle) ||
        MatchField(r.hindi_devanagari, needle) || MatchField(r.hinglish_roman, needle)) {
      out.push_back(std::move(dec.value));
    }
  }
  return core::Result<std::vector<database::MultilingualRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::MultilingualRecord>> MultilingualManager::GetAllMappings() {
  std::vector<database::MultilingualRecord> out;
  const auto entries = db_.QueryDomain("MULTILINGUAL");
  for (const auto& idx : entries) {
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) {
      return core::Result<std::vector<database::MultilingualRecord>>::Error(blk.status.code,
                                                                            blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodeMultilingual(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::MultilingualRecord>>::Error(dec.status.code,
                                                                            dec.status.message);
    }
    out.push_back(std::move(dec.value));
  }
  return core::Result<std::vector<database::MultilingualRecord>>::Ok(std::move(out));
}

}  // namespace friday::multilingual
