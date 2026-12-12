#include "friday/database/domain_managers.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

#include "friday/database/hbin_database_io.hpp"

namespace friday::morphology {

namespace {

std::string LowerAscii(std::string_view sv) {
  std::string out(sv);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

bool EndsWith(std::string_view s, std::string_view suffix) {
  return s.size() >= suffix.size() &&
         s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool StartsWith(std::string_view s, std::string_view prefix) {
  return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

}  // namespace

core::Result<std::vector<database::MorphologyRecord>> MorphologyManager::AnalyzeWord(
    const std::string& surface, const std::string& language) {
  std::vector<database::MorphologyRecord> out;
  if (surface.empty()) {
    return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
  }
  const std::string lower_surface = LowerAscii(surface);
  const auto entries = db_.QueryDomain("MORPHOLOGY");
  for (const auto& idx : entries) {
    if (!language.empty() && LowerAscii(idx.language) != LowerAscii(language)) {
      continue;
    }
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) {
      return core::Result<std::vector<database::MorphologyRecord>>::Error(blk.status.code,
                                                                          blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodeMorphology(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::MorphologyRecord>>::Error(dec.status.code,
                                                                          dec.status.message);
    }
    const auto& r = dec.value;
    const std::string base = LowerAscii(r.base_form);
    const std::string trans = LowerAscii(r.transformed_form);
    const std::string morph = LowerAscii(r.morpheme);

    bool matched = (trans == lower_surface || base == lower_surface);
    if (!matched && r.morph_type == "prefix" && !morph.empty()) {
      std::string clean_prefix = morph;
      if (!clean_prefix.empty() && clean_prefix.back() == '-') clean_prefix.pop_back();
      matched = !clean_prefix.empty() && lower_surface.size() > clean_prefix.size() &&
                StartsWith(lower_surface, clean_prefix);
    }
    if (!matched && (r.morph_type == "suffix" || r.morph_type == "inflection" ||
                     r.morph_type == "derivation" || r.morph_type == "conjugation" ||
                     r.morph_type == "declension") &&
        !morph.empty()) {
      std::string clean_suffix = morph;
      if (!clean_suffix.empty() && clean_suffix.front() == '-') clean_suffix.erase(0, 1);
      matched = !clean_suffix.empty() && lower_surface.size() > clean_suffix.size() &&
                EndsWith(lower_surface, clean_suffix);
    }
    if (matched) {
      out.push_back(std::move(dec.value));
    }
  }
  return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::MorphologyRecord>> MorphologyManager::GetByType(
    const std::string& morph_type) {
  std::vector<database::MorphologyRecord> out;
  const auto entries =
      morph_type.empty() ? db_.QueryDomain("MORPHOLOGY")
                         : db_.QuerySubKey("MORPHOLOGY", morph_type);
  for (const auto& idx : entries) {
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) {
      return core::Result<std::vector<database::MorphologyRecord>>::Error(blk.status.code,
                                                                          blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodeMorphology(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::MorphologyRecord>>::Error(dec.status.code,
                                                                          dec.status.message);
    }
    out.push_back(std::move(dec.value));
  }
  return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
}

}  // namespace friday::morphology
