#include "friday/database/domain_managers.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

#include "friday/database/hbin_database_io.hpp"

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
  const std::string needle = LowerAscii(surface_or_canonical);

  // Fast indexed lookup via sub_key (canonical form)
  const auto direct = db_.QuerySubKey("VOCABULARY", surface_or_canonical);
  for (const auto& idx : direct) {
    if (!language_hint.empty() && !EqualsInsensitive(idx.language, language_hint)) {
      continue;
    }
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) continue;
    auto dec = database::HbinDatabaseCodec::DecodeLexical(blk.value);
    if (dec.ok()) {
      out.push_back(std::move(dec.value));
    }
  }
  if (!out.empty()) {
    return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(out));
  }

  // Selective scan for transliteration, normalized spelling, or inflected/derived forms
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
    bool match = EqualsInsensitive(r.canonical, needle) ||
                 EqualsInsensitive(r.normalized, needle) ||
                 (!r.transliteration.empty() && EqualsInsensitive(r.transliteration, needle));
    if (!match) {
      for (const auto& f : r.inflected_forms) {
        if (EqualsInsensitive(f, needle)) {
          match = true;
          break;
        }
      }
    }
    if (!match) {
      for (const auto& d : r.derived_forms) {
        if (EqualsInsensitive(d, needle)) {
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

core::Result<std::vector<database::LexicalRecord>> VocabularyManager::GetByLanguage(
    const std::string& language) {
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
  }
  return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(out));
}

}  // namespace friday::vocabulary
