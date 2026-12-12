#include "friday/database/domain_managers.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string_view>
#include <unordered_set>

#include "friday/database/hbin_database_io.hpp"
#include "friday/tokenizer/unicode_processor.hpp"

namespace friday::morphology {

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

bool StartsWith(std::string_view s, std::string_view prefix) {
  return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

std::vector<std::string> ExpandQueryKeys(const std::string& raw) {
  std::vector<std::string> keys;
  auto push = [&](std::string k) {
    if (!k.empty() && std::find(keys.begin(), keys.end(), k) == keys.end()) {
      keys.push_back(std::move(k));
    }
  };
  const std::string lower_raw = LowerAscii(raw);
  const std::string norm = tokenizer::UnicodeProcessor::Normalize(raw).normalized_text;
  const std::string lower_norm = LowerAscii(norm);
  const std::string hg_norm = tokenizer::UnicodeProcessor::NormalizeHinglishVariant(lower_norm);
  push(lower_raw);
  push(lower_norm);
  push(hg_norm);
  return keys;
}

}  // namespace

void MorphologyManager::InvalidateLookupCache() noexcept {
  std::lock_guard lock(lookup_mutex_);
  lookup_loaded_ = false;
  has_lookup_index_file_ = false;
  inflected_map_.clear();
  lemma_map_.clear();
  root_map_.clear();
  word_id_map_.clear();
  pos_map_.clear();
  irregular_ids_.clear();
}

void MorphologyManager::EnsureLookupIndexLoaded() const {
  std::lock_guard lock(lookup_mutex_);
  if (lookup_loaded_) return;
  lookup_loaded_ = true;

  const auto lookup_path = db_.root() / "INDEX" / "morphology_lookup_index.hbin";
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
  inflected_map_.reserve(blocks.value.size());

  auto append_to = [](auto& map, const std::string& key, const std::vector<std::string>& ids) {
    auto& dst = map[key];
    for (const auto& id : ids) {
      if (std::find(dst.begin(), dst.end(), id) == dst.end()) {
        dst.push_back(id);
      }
    }
  };

  for (const auto& blk : blocks.value) {
    auto dec = database::HbinDatabaseCodec::DecodeMorphLookupEntry(blk);
    if (!dec.ok() || dec.value.lookup_key.empty() || dec.value.morph_ids.empty()) {
      continue;
    }
    const std::string key = LowerAscii(dec.value.lookup_key);
    const std::string& kind = dec.value.match_kind;
    if (kind == "inflected" || kind == "variant" || kind == "romanized") {
      append_to(inflected_map_, key, dec.value.morph_ids);
    } else if (kind == "lemma") {
      append_to(lemma_map_, key, dec.value.morph_ids);
    } else if (kind == "root" || kind == "stem") {
      append_to(root_map_, key, dec.value.morph_ids);
    } else if (kind == "word_id") {
      append_to(word_id_map_, key, dec.value.morph_ids);
    } else if (kind == "pos") {
      append_to(pos_map_, key, dec.value.morph_ids);
    } else if (kind == "irregular") {
      for (const auto& id : dec.value.morph_ids) {
        if (std::find(irregular_ids_.begin(), irregular_ids_.end(), id) == irregular_ids_.end()) {
          irregular_ids_.push_back(id);
        }
      }
    } else {
      append_to(inflected_map_, key, dec.value.morph_ids);
    }
  }
}

core::Result<std::vector<database::MorphologyRecord>> MorphologyManager::FetchMorphIds(
    const std::vector<std::string>& morph_ids,
    const std::string& language_hint,
    std::size_t max_results) {
  std::vector<database::MorphologyRecord> out;
  std::unordered_set<std::string> seen;
  for (const auto& mid : morph_ids) {
    if (!seen.insert(mid).second) continue;
    if (!language_hint.empty()) {
      if (auto idx = db_.index_manager().FindById(mid); idx.has_value()) {
        if (!EqualsInsensitive(idx->language, language_hint)) {
          continue;
        }
      }
    }
    auto blk = db_.LoadRecordBlock(mid);
    if (!blk.ok()) {
      return core::Result<std::vector<database::MorphologyRecord>>::Error(
          blk.status.code, blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodeMorphology(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::MorphologyRecord>>::Error(
          dec.status.code, dec.status.message);
    }
    if (language_hint.empty() || EqualsInsensitive(dec.value.language, language_hint)) {
      out.push_back(std::move(dec.value));
      if (max_results > 0 && out.size() >= max_results) break;
    }
  }
  return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
}

core::Result<database::MorphologyRecord> MorphologyManager::LookupByMorphId(
    const std::string& morph_id) {
  auto blk = db_.LoadRecordBlock(morph_id);
  if (!blk.ok()) {
    return core::Result<database::MorphologyRecord>::Error(blk.status.code, blk.status.message);
  }
  return database::HbinDatabaseCodec::DecodeMorphology(blk.value);
}

core::Result<std::vector<database::MorphologyRecord>> MorphologyManager::LookupByWordId(
    const std::string& word_id) {
  std::vector<database::MorphologyRecord> out;
  if (word_id.empty()) {
    return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
  }
  EnsureLookupIndexLoaded();
  bool has_idx = false;
  std::vector<std::string> candidate_ids;
  {
    std::lock_guard lock(lookup_mutex_);
    has_idx = has_lookup_index_file_;
    if (auto it = word_id_map_.find(LowerAscii(word_id)); it != word_id_map_.end()) {
      candidate_ids = it->second;
    }
  }
  if (has_idx) {
    return FetchMorphIds(candidate_ids, "", 0);
  }

  // Fallback scan when lookup index is absent
  const auto entries = db_.QueryDomain("MORPHOLOGY");
  for (const auto& idx : entries) {
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) continue;
    auto dec = database::HbinDatabaseCodec::DecodeMorphology(blk.value);
    if (!dec.ok()) continue;
    const auto& r = dec.value;
    bool linked = (r.base_word_id == word_id);
    if (!linked) {
      linked = std::find(r.related_word_ids.begin(), r.related_word_ids.end(), word_id) !=
               r.related_word_ids.end();
    }
    if (linked) out.push_back(std::move(dec.value));
  }
  return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::MorphologyRecord>> MorphologyManager::LookupByLemma(
    const std::string& lemma, const std::string& language_hint) {
  std::vector<database::MorphologyRecord> out;
  if (lemma.empty()) {
    return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
  }
  const auto keys = ExpandQueryKeys(lemma);
  EnsureLookupIndexLoaded();
  bool has_idx = false;
  std::vector<std::string> ids;
  {
    std::lock_guard lock(lookup_mutex_);
    has_idx = has_lookup_index_file_;
    for (const auto& k : keys) {
      if (auto it = lemma_map_.find(k); it != lemma_map_.end()) {
        ids.insert(ids.end(), it->second.begin(), it->second.end());
      }
    }
  }
  if (has_idx) {
    return FetchMorphIds(ids, language_hint, 0);
  }

  const auto entries = db_.QueryDomain("MORPHOLOGY");
  for (const auto& idx : entries) {
    if (!language_hint.empty() && !EqualsInsensitive(idx.language, language_hint)) continue;
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) continue;
    auto dec = database::HbinDatabaseCodec::DecodeMorphology(blk.value);
    if (!dec.ok()) continue;
    const auto& r = dec.value;
    const std::string l_base = LowerAscii(r.base_form);
    const std::string l_lemma = LowerAscii(r.lemma);
    for (const auto& k : keys) {
      if (l_base == k || l_lemma == k) {
        out.push_back(std::move(dec.value));
        break;
      }
    }
  }
  return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::MorphologyRecord>> MorphologyManager::LookupInflectedForm(
    const std::string& inflected_form, const std::string& language_hint) {
  std::vector<database::MorphologyRecord> out;
  if (inflected_form.empty()) {
    return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
  }
  const auto keys = ExpandQueryKeys(inflected_form);
  EnsureLookupIndexLoaded();
  bool has_idx = false;
  std::vector<std::string> ids;
  {
    std::lock_guard lock(lookup_mutex_);
    has_idx = has_lookup_index_file_;
    for (const auto& k : keys) {
      if (auto it = inflected_map_.find(k); it != inflected_map_.end()) {
        ids.insert(ids.end(), it->second.begin(), it->second.end());
      }
    }
  }
  if (has_idx) {
    return FetchMorphIds(ids, language_hint, 0);
  }

  const auto entries = db_.QueryDomain("MORPHOLOGY");
  for (const auto& idx : entries) {
    if (!language_hint.empty() && !EqualsInsensitive(idx.language, language_hint)) continue;
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) continue;
    auto dec = database::HbinDatabaseCodec::DecodeMorphology(blk.value);
    if (!dec.ok()) continue;
    const auto& r = dec.value;
    const std::string l_trans = LowerAscii(r.transformed_form);
    const std::string l_infl = LowerAscii(r.inflected_form);
    for (const auto& k : keys) {
      if (l_trans == k || l_infl == k) {
        out.push_back(std::move(dec.value));
        break;
      }
    }
  }
  return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::MorphologyRecord>> MorphologyManager::LookupRootWord(
    const std::string& root_word, const std::string& language_hint) {
  std::vector<database::MorphologyRecord> out;
  if (root_word.empty()) {
    return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
  }
  const auto keys = ExpandQueryKeys(root_word);
  EnsureLookupIndexLoaded();
  bool has_idx = false;
  std::vector<std::string> ids;
  {
    std::lock_guard lock(lookup_mutex_);
    has_idx = has_lookup_index_file_;
    for (const auto& k : keys) {
      if (auto it = root_map_.find(k); it != root_map_.end()) {
        ids.insert(ids.end(), it->second.begin(), it->second.end());
      }
      if (auto it2 = lemma_map_.find(k); it2 != lemma_map_.end()) {
        ids.insert(ids.end(), it2->second.begin(), it2->second.end());
      }
    }
  }
  if (has_idx) {
    return FetchMorphIds(ids, language_hint, 0);
  }

  const auto entries = db_.QueryDomain("MORPHOLOGY");
  for (const auto& idx : entries) {
    if (!language_hint.empty() && !EqualsInsensitive(idx.language, language_hint)) continue;
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) continue;
    auto dec = database::HbinDatabaseCodec::DecodeMorphology(blk.value);
    if (!dec.ok()) continue;
    const auto& r = dec.value;
    const std::string l_root = LowerAscii(r.root_word);
    const std::string l_stem = LowerAscii(r.stem);
    const std::string l_base = LowerAscii(r.base_form);
    for (const auto& k : keys) {
      if (l_root == k || l_stem == k || l_base == k) {
        out.push_back(std::move(dec.value));
        break;
      }
    }
  }
  return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::MorphologyRecord>> MorphologyManager::LookupByLanguage(
    const std::string& language, std::size_t max_results) {
  std::vector<database::MorphologyRecord> out;
  const auto entries = db_.QueryDomain("MORPHOLOGY");
  for (const auto& idx : entries) {
    if (!language.empty() && !EqualsInsensitive(idx.language, language)) {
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
    out.push_back(std::move(dec.value));
    if (max_results > 0 && out.size() >= max_results) break;
  }
  return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::MorphologyRecord>> MorphologyManager::LookupByPartOfSpeech(
    const std::string& pos, const std::string& language_hint, std::size_t max_results) {
  std::vector<database::MorphologyRecord> out;
  if (pos.empty()) {
    return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
  }
  const std::string lower_pos = LowerAscii(pos);
  EnsureLookupIndexLoaded();
  bool has_idx = false;
  std::vector<std::string> ids;
  {
    std::lock_guard lock(lookup_mutex_);
    has_idx = has_lookup_index_file_;
    if (auto it = pos_map_.find(lower_pos); it != pos_map_.end()) {
      ids = it->second;
    }
  }
  if (has_idx) {
    return FetchMorphIds(ids, language_hint, max_results);
  }

  const auto entries = db_.QueryDomain("MORPHOLOGY");
  for (const auto& idx : entries) {
    if (!language_hint.empty() && !EqualsInsensitive(idx.language, language_hint)) continue;
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) continue;
    auto dec = database::HbinDatabaseCodec::DecodeMorphology(blk.value);
    if (dec.ok() && EqualsInsensitive(dec.value.pos, lower_pos)) {
      out.push_back(std::move(dec.value));
      if (max_results > 0 && out.size() >= max_results) break;
    }
  }
  return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::MorphologyRecord>> MorphologyManager::GetWordForms(
    const std::string& word_or_id, const std::string& language_hint) {
  std::vector<database::MorphologyRecord> out;
  if (word_or_id.empty()) {
    return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
  }
  std::unordered_set<std::string> seen;
  auto append_res = [&](const core::Result<std::vector<database::MorphologyRecord>>& res) {
    if (!res.ok()) return;
    for (const auto& rec : res.value) {
      if (language_hint.empty() || EqualsInsensitive(rec.language, language_hint)) {
        if (seen.insert(rec.morph_id).second) {
          out.push_back(rec);
        }
      }
    }
  };

  if (StartsWith(word_or_id, "LEX-")) {
    append_res(LookupByWordId(word_or_id));
  }
  append_res(LookupByLemma(word_or_id, language_hint));
  append_res(LookupRootWord(word_or_id, language_hint));
  if (out.empty()) {
    append_res(LookupInflectedForm(word_or_id, language_hint));
    if (!out.empty()) {
      const std::string resolved_lemma = out.front().lemma;
      if (!resolved_lemma.empty()) {
        append_res(LookupByLemma(resolved_lemma, language_hint));
      }
    }
  }
  return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::MorphologyRecord>> MorphologyManager::GetRelatedForms(
    const std::string& word_or_id, const std::string& language_hint) {
  return GetWordForms(word_or_id, language_hint);
}

core::Result<MorphologyAnalysisResult> MorphologyManager::AnalyzeMorphology(
    const std::string& surface, const std::string& language_hint) {
  MorphologyAnalysisResult res{};
  res.query = surface;
  res.normalized_query = tokenizer::UnicodeProcessor::Normalize(surface).normalized_text;
  res.language_hint = language_hint;

  auto analyzed = AnalyzeWord(surface, language_hint);
  if (!analyzed.ok()) {
    return core::Result<MorphologyAnalysisResult>::Error(
        analyzed.status.code, analyzed.status.message);
  }
  res.matches = std::move(analyzed.value);

  std::unordered_set<std::string> seen_lemmas;
  std::unordered_set<std::string> seen_wids;
  for (const auto& m : res.matches) {
    const std::string& lem = m.lemma.empty() ? m.base_form : m.lemma;
    if (!lem.empty() && seen_lemmas.insert(lem).second) {
      res.matched_lemmas.push_back(lem);
    }
    if (!m.base_word_id.empty() && seen_wids.insert(m.base_word_id).second) {
      res.linked_word_ids.push_back(m.base_word_id);
    }
    for (const auto& rw : m.related_word_ids) {
      if (!rw.empty() && seen_wids.insert(rw).second) {
        res.linked_word_ids.push_back(rw);
      }
    }
  }
  res.used_fallback = res.matches.empty();
  return core::Result<MorphologyAnalysisResult>::Ok(std::move(res));
}

core::Result<std::vector<database::MorphologyRecord>> MorphologyManager::AnalyzeWord(
    const std::string& surface, const std::string& language) {
  std::vector<database::MorphologyRecord> out;
  if (surface.empty()) {
    return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(out));
  }

  const auto keys = ExpandQueryKeys(surface);
  EnsureLookupIndexLoaded();
  bool has_idx = false;
  std::vector<std::string> candidate_ids;
  {
    std::lock_guard lock(lookup_mutex_);
    has_idx = has_lookup_index_file_;
    if (has_idx) {
      for (const auto& k : keys) {
        if (auto it = inflected_map_.find(k); it != inflected_map_.end()) {
          candidate_ids.insert(candidate_ids.end(), it->second.begin(), it->second.end());
        }
      }
      for (const auto& k : keys) {
        if (auto it = lemma_map_.find(k); it != lemma_map_.end()) {
          candidate_ids.insert(candidate_ids.end(), it->second.begin(), it->second.end());
        }
        if (auto it2 = root_map_.find(k); it2 != root_map_.end()) {
          candidate_ids.insert(candidate_ids.end(), it2->second.begin(), it2->second.end());
        }
      }
    }
  }

  if (has_idx) {
    return FetchMorphIds(candidate_ids, language, 0);
  }

  // Legacy V1 fallback scan when morphology_lookup_index.hbin is absent
  const std::string lower_surface = LowerAscii(surface);
  const auto entries = db_.QueryDomain("MORPHOLOGY");
  for (const auto& idx : entries) {
    if (!language.empty() && !EqualsInsensitive(idx.language, language)) {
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

MorphologyLanguageCounts MorphologyManager::GetLanguageCounts() const {
  MorphologyLanguageCounts counts{};
  const auto entries = db_.QueryDomain("MORPHOLOGY");
  counts.total = static_cast<std::uint32_t>(entries.size());
  for (const auto& idx : entries) {
    if (EqualsInsensitive(idx.language, "en")) ++counts.english;
    else if (EqualsInsensitive(idx.language, "hi")) ++counts.hindi;
    else if (EqualsInsensitive(idx.language, "hinglish")) ++counts.hinglish;
  }
  EnsureLookupIndexLoaded();
  bool has_idx = false;
  {
    std::lock_guard lock(lookup_mutex_);
    has_idx = has_lookup_index_file_;
    if (has_idx) {
      counts.irregular = static_cast<std::uint32_t>(irregular_ids_.size());
    }
  }
  if (!has_idx) {
    for (const auto& idx : entries) {
      auto blk = db_.LoadRecordBlock(idx.record_id);
      if (!blk.ok()) continue;
      auto dec = database::HbinDatabaseCodec::DecodeMorphology(blk.value);
      if (dec.ok() && dec.value.is_irregular) ++counts.irregular;
    }
  }
  return counts;
}

}  // namespace friday::morphology
