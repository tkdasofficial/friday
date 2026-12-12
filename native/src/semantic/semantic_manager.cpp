#include "friday/database/domain_managers.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

#include "friday/database/hbin_database_io.hpp"

namespace friday::semantic {

namespace {

std::string LowerAscii(std::string_view sv) {
  std::string out(sv);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

bool ContainsInsensitive(std::string_view haystack, std::string_view needle) {
  if (needle.empty()) return false;
  return LowerAscii(haystack).find(LowerAscii(needle)) != std::string::npos;
}

}  // namespace

core::Result<std::vector<database::SemanticRecord>> SemanticManager::LookupTerm(
    const std::string& term) {
  std::vector<database::SemanticRecord> out;
  if (term.empty()) {
    return core::Result<std::vector<database::SemanticRecord>>::Ok(std::move(out));
  }
  const auto entries = db_.QueryDomain("SEMANTICS");
  for (const auto& idx : entries) {
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) {
      return core::Result<std::vector<database::SemanticRecord>>::Error(blk.status.code,
                                                                        blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodeSemantic(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::SemanticRecord>>::Error(dec.status.code,
                                                                        dec.status.message);
    }
    const auto& r = dec.value;
    if (LowerAscii(r.source_term) == LowerAscii(term) ||
        LowerAscii(r.target_term) == LowerAscii(term) ||
        LowerAscii(r.concept_id) == LowerAscii(term) ||
        ContainsInsensitive(r.source_term, term)) {
      out.push_back(std::move(dec.value));
    }
  }
  return core::Result<std::vector<database::SemanticRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::SemanticRecord>> SemanticManager::GetByRelationType(
    const std::string& relation_type) {
  std::vector<database::SemanticRecord> out;
  const auto entries = relation_type.empty() ? db_.QueryDomain("SEMANTICS")
                                             : db_.QuerySubKey("SEMANTICS", relation_type);
  for (const auto& idx : entries) {
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) {
      return core::Result<std::vector<database::SemanticRecord>>::Error(blk.status.code,
                                                                        blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodeSemantic(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::SemanticRecord>>::Error(dec.status.code,
                                                                        dec.status.message);
    }
    out.push_back(std::move(dec.value));
  }
  return core::Result<std::vector<database::SemanticRecord>>::Ok(std::move(out));
}

}  // namespace friday::semantic
