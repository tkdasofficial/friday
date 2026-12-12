#include "friday/database/domain_managers.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string_view>
#include <unordered_set>

#include "friday/database/hbin_database_io.hpp"
#include "friday/tokenizer/unicode_processor.hpp"

namespace friday::vocabulary {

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

}  // namespace

core::Result<std::vector<database::CharacterRecord>> AlphabetManager::GetByScript(
    const std::string& script) {
  const auto entries = db_.QueryDomain("ALPHABET");
  std::vector<database::CharacterRecord> out;
  for (const auto& idx : entries) {
    if (!script.empty() && !EqualsInsensitive(idx.language, script)) {
      // language column on ALPHABET index stores script hint too; decode if uncertain
    }
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) {
      return core::Result<std::vector<database::CharacterRecord>>::Error(blk.status.code,
                                                                         blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodeCharacter(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::CharacterRecord>>::Error(dec.status.code,
                                                                         dec.status.message);
    }
    if (script.empty() || EqualsInsensitive(dec.value.script, script)) {
      out.push_back(std::move(dec.value));
    }
  }
  return core::Result<std::vector<database::CharacterRecord>>::Ok(std::move(out));
}

core::Result<database::CharacterRecord> AlphabetManager::LookupCharacter(
    const std::string& utf8_char) {
  const auto sub_matches = db_.QuerySubKey("ALPHABET", utf8_char);
  for (const auto& idx : sub_matches) {
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) continue;
    auto dec = database::HbinDatabaseCodec::DecodeCharacter(blk.value);
    if (dec.ok() && dec.value.utf8_char == utf8_char) {
      return dec;
    }
  }
  const auto all = db_.QueryDomain("ALPHABET");
  for (const auto& idx : all) {
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) continue;
    auto dec = database::HbinDatabaseCodec::DecodeCharacter(blk.value);
    if (dec.ok() && (dec.value.utf8_char == utf8_char || dec.value.romanized == utf8_char)) {
      return dec;
    }
  }
  return core::Result<database::CharacterRecord>::Error(
      core::ErrorCode::NotFound, "Character not found: " + utf8_char);
}

void VocabularyManager::InvalidateLookupCache() noexcept {
  std::lock_guard lock(lookup_mutex_);
  lookup_loaded_ = false;
  has_lookup_index_file_ = false;
  lookup_map_.clear();
  pron_map_.clear();
}

void VocabularyManager::EnsureLookupIndexLoaded() {
  std::lock_guard lock(lookup_mutex_);
  if (lookup_loaded_) return;
  lookup_loaded_ = true;

  const auto lookup_path = db_.root() / "INDEX" / "vocabulary_lookup_index.hbin";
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
  lookup_map_.reserve(blocks.value.size());

  for (const auto& blk : blocks.value) {
    auto dec = database::HbinDatabaseCodec::DecodeVocabLookupEntry(blk);
    if (!dec.ok() || dec.value.lookup_key.empty() || dec.value.word_ids.empty()) {
      continue;
    }
    const std::string key = LowerAscii(dec.value.lookup_key);
    if (dec.value.match_kind == "pronunciation") {
      auto& dst = pron_map_[key];
      dst.insert(dst.end(), dec.value.word_ids.begin(), dec.value.word_ids.end());
    } else {
      auto& dst = lookup_map_[key];
      dst.insert(dst.end(), dec.value.word_ids.begin(), dec.value.word_ids.end());
    }
  }
}

core::Result<database::LexicalRecord> VocabularyManager::LookupByWordId(
    const std::string& word_id) {
  auto blk = db_.LoadRecordBlock(word_id);
  if (!blk.ok()) {
    return core::Result<database::LexicalRecord>::Error(blk.status.code, blk.status.message);
  }
  return database::HbinDatabaseCodec::DecodeLexical(blk.value);
}

core::Result<std::vector<database::LexicalRecord>> VocabularyManager::LookupWord(
    const std::string& surface_or_canonical, const std::string& language_hint) {
  std::vector<database::LexicalRecord> out;
  if (surface_or_canonical.empty()) {
    return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(out));
  }

  const std::string normalized_utf8 =
      tokenizer::UnicodeProcessor::Normalize(surface_or_canonical).normalized_text;
  const std::string lower_raw = LowerAscii(surface_or_canonical);
  const std::string lower_norm = LowerAscii(normalized_utf8);
  const std::string hg_norm = tokenizer::UnicodeProcessor::NormalizeHinglishVariant(lower_norm);

  std::unordered_set<std::string> seen_ids;
  auto try_add_id = [&](const std::string& word_id) {
    if (!seen_ids.insert(word_id).second) return;
    if (!language_hint.empty()) {
      if (auto idx = db_.index_manager().FindById(word_id); idx.has_value()) {
        if (!EqualsInsensitive(idx->language, language_hint)) {
          return;
        }
      }
    }
    auto blk = db_.LoadRecordBlock(word_id);
    if (!blk.ok()) return;
    auto dec = database::HbinDatabaseCodec::DecodeLexical(blk.value);
    if (!dec.ok()) return;
    if (!language_hint.empty() && !EqualsInsensitive(dec.value.language, language_hint)) {
      return;
    }
    out.push_back(std::move(dec.value));
  };

  // 1. O(1) indexed lookup via primary sub_key (canonical form)
  for (const auto& q : {surface_or_canonical, normalized_utf8, hg_norm}) {
    if (q.empty()) continue;
    const auto direct = db_.QuerySubKey("VOCABULARY", q);
    for (const auto& idx : direct) {
      if (!language_hint.empty() && !EqualsInsensitive(idx.language, language_hint)) {
        continue;
      }
      try_add_id(idx.record_id);
    }
  }
  if (!out.empty()) {
    return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(out));
  }

  // 2. O(1) extended lookup via INDEX/vocabulary_lookup_index.hbin
  //    Covers normalized, native_script, romanized, Hinglish spelling variants,
  //    alternate_forms, inflected_forms, and derived_forms without scanning blocks.
  EnsureLookupIndexLoaded();
  bool has_lookup_file = false;
  std::vector<std::string> candidate_ids;
  {
    std::lock_guard lock(lookup_mutex_);
    has_lookup_file = has_lookup_index_file_;
    for (const auto& key : {lower_raw, lower_norm, hg_norm}) {
      if (key.empty()) continue;
      if (auto it = lookup_map_.find(key); it != lookup_map_.end()) {
        candidate_ids.insert(candidate_ids.end(), it->second.begin(), it->second.end());
      }
    }
    if (candidate_ids.empty()) {
      const std::string pron_key = tokenizer::UnicodeProcessor::NormalizePronunciationKey(lower_norm);
      if (!pron_key.empty()) {
        if (auto it = pron_map_.find(pron_key); it != pron_map_.end()) {
          candidate_ids.insert(candidate_ids.end(), it->second.begin(), it->second.end());
        }
      }
    }
  }

  for (const auto& wid : candidate_ids) {
    try_add_id(wid);
  }
  if (!out.empty() || has_lookup_file) {
    return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(out));
  }

  // 3. Legacy scan fallback when vocabulary_lookup_index.hbin is absent (v1 DBs)
  const auto candidates = db_.QueryDomain("VOCABULARY");
  for (const auto& idx : candidates) {
    if (!language_hint.empty() && !EqualsInsensitive(idx.language, language_hint)) {
      continue;
    }
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) continue;
    auto dec = database::HbinDatabaseCodec::DecodeLexical(blk.value);
    if (!dec.ok()) continue;
    const auto& r = dec.value;
    bool match = EqualsInsensitive(r.canonical, lower_norm) ||
                 EqualsInsensitive(r.normalized, lower_norm) ||
                 (!r.romanized.empty() && EqualsInsensitive(r.romanized, lower_norm)) ||
                 (!r.transliteration.empty() && EqualsInsensitive(r.transliteration, lower_norm));
    if (!match) {
      for (const auto& f : r.inflected_forms) {
        if (EqualsInsensitive(f, lower_norm) || EqualsInsensitive(f, hg_norm)) {
          match = true;
          break;
        }
      }
    }
    if (!match) {
      for (const auto& d : r.derived_forms) {
        if (EqualsInsensitive(d, lower_norm) || EqualsInsensitive(d, hg_norm)) {
          match = true;
          break;
        }
      }
    }
    if (!match) {
      for (const auto& a : r.alternate_forms) {
        if (EqualsInsensitive(a, lower_norm) || EqualsInsensitive(a, hg_norm)) {
          match = true;
          break;
        }
      }
    }
    if (match) {
      out.push_back(std::move(dec.value));
    }
  }
  return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::LexicalRecord>> VocabularyManager::LookupByPronunciation(
    const std::string& pronunciation_query, const std::string& language_hint) {
  std::vector<database::LexicalRecord> out;
  if (pronunciation_query.empty()) {
    return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(out));
  }
  EnsureLookupIndexLoaded();
  const std::string pron_key =
      tokenizer::UnicodeProcessor::NormalizePronunciationKey(pronunciation_query);
  if (pron_key.empty()) {
    return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(out));
  }
  std::vector<std::string> candidate_ids;
  {
    std::lock_guard lock(lookup_mutex_);
    if (auto it = pron_map_.find(pron_key); it != pron_map_.end()) {
      candidate_ids = it->second;
    }
  }
  std::unordered_set<std::string> seen;
  for (const auto& wid : candidate_ids) {
    if (!seen.insert(wid).second) continue;
    if (!language_hint.empty()) {
      if (auto idx = db_.index_manager().FindById(wid); idx.has_value()) {
        if (!EqualsInsensitive(idx->language, language_hint)) continue;
      }
    }
    auto blk = db_.LoadRecordBlock(wid);
    if (!blk.ok()) continue;
    auto dec = database::HbinDatabaseCodec::DecodeLexical(blk.value);
    if (dec.ok() && (language_hint.empty() || EqualsInsensitive(dec.value.language, language_hint))) {
      out.push_back(std::move(dec.value));
    }
  }
  return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::LexicalRecord>> VocabularyManager::SearchPrefix(
    const std::string& prefix,
    const std::string& language_hint,
    std::size_t max_results) {
  std::vector<database::LexicalRecord> out;
  if (prefix.empty()) {
    return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(out));
  }
  const std::string norm_prefix =
      LowerAscii(tokenizer::UnicodeProcessor::Normalize(prefix).normalized_text);
  if (norm_prefix.empty()) {
    return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(out));
  }
  const auto entries = db_.QueryDomain("VOCABULARY");
  for (const auto& idx : entries) {
    if (!language_hint.empty() && !EqualsInsensitive(idx.language, language_hint)) {
      continue;
    }
    const std::string lower_sub = LowerAscii(idx.sub_key);
    if (lower_sub.rfind(norm_prefix, 0) == 0) {
      auto blk = db_.LoadRecordBlock(idx.record_id);
      if (!blk.ok()) continue;
      auto dec = database::HbinDatabaseCodec::DecodeLexical(blk.value);
      if (dec.ok()) {
        out.push_back(std::move(dec.value));
        if (max_results > 0 && out.size() >= max_results) break;
      }
    }
  }
  return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::LexicalRecord>> VocabularyManager::LookupByDomain(
    const std::string& domain,
    const std::string& language_hint,
    std::size_t max_results) {
  std::vector<database::LexicalRecord> out;
  if (domain.empty()) {
    return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(out));
  }
  const auto entries = db_.QueryDomain("VOCABULARY");
  for (const auto& idx : entries) {
    if (!language_hint.empty() && !EqualsInsensitive(idx.language, language_hint)) {
      continue;
    }
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) continue;
    auto dec = database::HbinDatabaseCodec::DecodeLexical(blk.value);
    if (dec.ok() && EqualsInsensitive(dec.value.domain, domain)) {
      out.push_back(std::move(dec.value));
      if (max_results > 0 && out.size() >= max_results) break;
    }
  }
  return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(out));
}

core::Result<std::vector<database::LexicalRecord>> VocabularyManager::GetByLanguage(
    const std::string& language, std::size_t max_results) {
  std::vector<database::LexicalRecord> out;
  const auto entries = db_.QueryDomain("VOCABULARY");
  for (const auto& idx : entries) {
    if (!language.empty() && !EqualsInsensitive(idx.language, language)) {
      continue;
    }
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) {
      return core::Result<std::vector<database::LexicalRecord>>::Error(blk.status.code,
                                                                       blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodeLexical(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::LexicalRecord>>::Error(dec.status.code,
                                                                       dec.status.message);
    }
    out.push_back(std::move(dec.value));
    if (max_results > 0 && out.size() >= max_results) break;
  }
  return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(out));
}

VocabularyLanguageCounts VocabularyManager::GetLanguageCounts() const {
  VocabularyLanguageCounts counts{};
  const auto entries = db_.QueryDomain("VOCABULARY");
  counts.total = static_cast<std::uint32_t>(entries.size());
  for (const auto& idx : entries) {
    if (EqualsInsensitive(idx.language, "en")) ++counts.english;
    else if (EqualsInsensitive(idx.language, "hi")) ++counts.hindi;
    else if (EqualsInsensitive(idx.language, "hinglish")) ++counts.hinglish;
  }
  return counts;
}

}  // namespace friday::vocabulary
