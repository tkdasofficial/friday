#include "friday/dataset_pipeline/dataset_pipeline.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <unordered_set>

#include "friday/database/hbin_database_io.hpp"
#include "friday/hbin/hbin_format.hpp"
#include "friday/tokenizer/tokenizer.hpp"
#include "friday/tokenizer/unicode_processor.hpp"

namespace friday::dataset_pipeline {

namespace {

using database::DbBlockType;
using database::DbFileType;
using database::DbIndexEntry;
using database::DbIntegrityEntry;
using database::DbManifestEntry;
using database::HbinDatabaseCodec;
using database::HbinDatabaseWriter;

struct WrittenFileMeta {
  std::string relative_path;
  std::string domain;
  DbFileType file_type;
  std::vector<std::vector<std::uint8_t>> blocks;
  // Optional index entries corresponding 1:1 with blocks (or subset)
  struct BlockIdxSpec {
    std::string record_id;
    std::string domain;
    std::string sub_key;
    std::string language;
    std::uint16_t block_type;
    bool primary_index{true};
  };
  std::vector<BlockIdxSpec> idx_specs;
};

core::Status ComputeIntegrityAndWrite(
    const std::filesystem::path& out_root,
    const WrittenFileMeta& spec,
    std::vector<DbManifestEntry>& manifests,
    std::vector<DbIntegrityEntry>& integrities,
    std::vector<DbIndexEntry>& all_indices,
    std::uint32_t& files_written) {
  const auto full_path = out_root / spec.relative_path;
  if (auto st = HbinDatabaseWriter::WriteHbinFileAtomic(full_path, spec.file_type, 0U, spec.blocks);
      !st.ok()) {
    return st;
  }
  ++files_written;

  // Read back exact written bytes to compute exact file offsets + CRC32 + SHA-256
  std::ifstream in(full_path, std::ios::binary);
  if (!in.is_open()) {
    return core::Status::Error(core::ErrorCode::IoError, "Re-read failed: " + spec.relative_path);
  }
  in.seekg(0, std::ios::end);
  const auto file_size = static_cast<std::uint64_t>(in.tellg());
  in.seekg(0, std::ios::beg);
  std::vector<std::uint8_t> raw(static_cast<std::size_t>(file_size));
  if (!in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()))) {
    return core::Status::Error(core::ErrorCode::IoError, "Read error: " + spec.relative_path);
  }

  auto hdr = hbin::ParseFileHeader(raw);
  if (!hdr.ok()) return hdr.status;

  DbManifestEntry man{};
  man.relative_path = spec.relative_path;
  man.domain = spec.domain;
  man.record_count = hdr.value.record_count;
  man.file_type = static_cast<std::uint16_t>(spec.file_type);
  man.schema_version = "1.0";
  manifests.push_back(std::move(man));

  // Do not put CORE/database_integrity.hbin inside itself
  if (spec.relative_path != "CORE/database_integrity.hbin") {
    DbIntegrityEntry integ{};
    integ.relative_path = spec.relative_path;
    integ.file_size = file_size;
    integ.record_count = hdr.value.record_count;
    integ.header_crc32 = hdr.value.header_crc32;
    integ.payload_crc32 = hdr.value.payload_crc32;
    integ.sha256_digest = hbin::ComputeSha256(raw);
    integrities.push_back(std::move(integ));
  }

  std::uint64_t offset = hbin::kFileHeaderSize;
  for (std::size_t i = 0; i < spec.blocks.size(); ++i) {
    const auto blk_size = static_cast<std::uint32_t>(spec.blocks[i].size());
    if (i < spec.idx_specs.size() && spec.idx_specs[i].primary_index) {
      DbIndexEntry ie{};
      ie.record_id = spec.idx_specs[i].record_id;
      ie.domain = spec.idx_specs[i].domain;
      ie.sub_key = spec.idx_specs[i].sub_key;
      ie.language = spec.idx_specs[i].language;
      ie.relative_path = spec.relative_path;
      ie.block_offset = offset;
      ie.block_total_size = blk_size;
      ie.block_type = spec.idx_specs[i].block_type;
      all_indices.push_back(std::move(ie));
    }
    offset += blk_size;
  }

  return core::Status::Ok();
}

void AppendVocabularyFileQueue(const std::vector<database::LexicalRecord>& vocab,
                               std::vector<WrittenFileMeta>& file_queue) {
  auto add_vocab_file = [&](const std::string& rel, auto pred, bool primary_idx) {
    WrittenFileMeta m{rel, "VOCABULARY", DbFileType::DbVocabulary, {}, {}};
    for (const auto& v : vocab) {
      if (pred(v)) {
        auto enc = HbinDatabaseCodec::EncodeLexical(v);
        if (enc.ok()) {
          m.blocks.push_back(std::move(enc.value));
          m.idx_specs.push_back({v.word_id, "VOCABULARY", v.canonical, v.language,
                                 static_cast<std::uint16_t>(DbBlockType::LexicalEntry),
                                 primary_idx});
        }
      }
    }
    if (!m.blocks.empty()) file_queue.push_back(std::move(m));
  };
  add_vocab_file("VOCABULARY/english_words.hbin",
                 [](const auto& v) { return v.language == "en"; }, true);
  add_vocab_file("VOCABULARY/hindi_words.hbin",
                 [](const auto& v) { return v.language == "hi"; }, true);
  add_vocab_file("VOCABULARY/hinglish_words.hbin",
                 [](const auto& v) { return v.language == "hinglish"; }, true);
  add_vocab_file("VOCABULARY/common_words.hbin",
                 [](const auto& v) {
                   return (v.frequency_rank > 0 && v.frequency_rank <= 250) ||
                          v.frequency_class == "very_common";
                 },
                 false);
  add_vocab_file("VOCABULARY/technical_words.hbin",
                 [](const auto& v) { return v.domain == "technical" || v.domain == "technology"; },
                 false);
  add_vocab_file("VOCABULARY/conversational_words.hbin",
                 [](const auto& v) { return v.domain == "conversational" || v.domain == "dialogue"; },
                 false);
  add_vocab_file("VOCABULARY/word_forms.hbin",
                 [](const auto& v) { return !v.inflected_forms.empty() || !v.derived_forms.empty(); },
                 false);
  add_vocab_file("VOCABULARY/word_frequency.hbin",
                 [](const auto& v) { return v.frequency_rank > 0 || !v.frequency_class.empty(); },
                 false);
  add_vocab_file("VOCABULARY/spelling_variants.hbin",
                 [](const auto& v) {
                   return v.language == "hinglish" || !v.romanized.empty() ||
                          !v.transliteration.empty() || !v.alternate_forms.empty();
                 },
                 false);
  add_vocab_file("VOCABULARY/abbreviations.hbin",
                 [](const auto& v) {
                   return v.domain == "abbreviation" || v.pos == "abbreviation";
                 },
                 false);
  add_vocab_file("VOCABULARY/slang_expressions.hbin",
                 [](const auto& v) {
                   return v.is_slang || v.domain == "slang" || v.register_type == "slang" ||
                          v.register_type == "informal";
                 },
                 false);
  add_vocab_file("VOCABULARY/borrowed_words.hbin",
                 [](const auto& v) {
                   return v.domain == "borrowed" || v.canonical == "phone" || v.canonical == "फ़ोन";
                 },
                 false);
}

core::Result<WrittenFileMeta> BuildVocabLookupIndexMeta(
    const std::vector<database::LexicalRecord>& vocab, std::uint32_t& out_key_count) {
  struct Bucket {
    std::string lookup_key;
    std::string match_kind;
    std::string language;
    std::vector<std::string> word_ids;
  };
  std::unordered_map<std::string, Bucket> buckets;
  buckets.reserve(vocab.size() * 6U);

  auto add_key = [&](const std::string& raw_key, const std::string& kind,
                     const std::string& lang, const std::string& word_id) {
    if (raw_key.empty() || word_id.empty()) return;
    const std::string lowered = tokenizer::UnicodeProcessor::ToLowerAscii(
        tokenizer::UnicodeProcessor::Normalize(raw_key).normalized_text);
    if (lowered.empty()) return;
    const std::string bkey = kind + "\x1F" + lowered;
    auto& b = buckets[bkey];
    if (b.lookup_key.empty()) {
      b.lookup_key = lowered;
      b.match_kind = kind;
      b.language = lang;
    }
    if (std::find(b.word_ids.begin(), b.word_ids.end(), word_id) == b.word_ids.end()) {
      b.word_ids.push_back(word_id);
    }
  };

  for (const auto& v : vocab) {
    add_key(v.canonical, "canonical", v.language, v.word_id);
    add_key(v.normalized, "normalized", v.language, v.word_id);
    add_key(v.native_script, "native_script", v.language, v.word_id);
    add_key(v.romanized, "romanized", v.language, v.word_id);
    add_key(v.transliteration, "romanized", v.language, v.word_id);
    if (v.language == "hinglish" || !v.romanized.empty()) {
      const auto norm_hg = tokenizer::UnicodeProcessor::NormalizeHinglishVariant(
          !v.romanized.empty() ? v.romanized : v.canonical);
      add_key(norm_hg, "variant", v.language, v.word_id);
    }
    for (const auto& alt : v.alternate_forms) {
      add_key(alt, "variant", v.language, v.word_id);
      add_key(tokenizer::UnicodeProcessor::NormalizeHinglishVariant(alt), "variant", v.language,
              v.word_id);
    }
    for (const auto& inf : v.inflected_forms) {
      add_key(inf, "inflection", v.language, v.word_id);
    }
    for (const auto& drv : v.derived_forms) {
      add_key(drv, "inflection", v.language, v.word_id);
    }
    if (!v.pronunciation.empty()) {
      add_key(tokenizer::UnicodeProcessor::NormalizePronunciationKey(v.pronunciation),
              "pronunciation", v.language, v.word_id);
    }
    if (!v.ipa.empty()) {
      add_key(tokenizer::UnicodeProcessor::NormalizePronunciationKey(v.ipa), "pronunciation",
              v.language, v.word_id);
    }
    if (!v.romanized.empty()) {
      add_key(tokenizer::UnicodeProcessor::NormalizePronunciationKey(v.romanized),
              "pronunciation", v.language, v.word_id);
    } else if (v.language == "en" || v.language == "hinglish") {
      add_key(tokenizer::UnicodeProcessor::NormalizePronunciationKey(v.canonical),
              "pronunciation", v.language, v.word_id);
    }
  }

  WrittenFileMeta meta{"INDEX/vocabulary_lookup_index.hbin", "INDEX", DbFileType::DbIndex, {}, {}};
  std::vector<std::string> keys;
  keys.reserve(buckets.size());
  for (const auto& [k, _] : buckets) keys.push_back(k);
  std::sort(keys.begin(), keys.end());

  for (const auto& k : keys) {
    const auto& b = buckets[k];
    database::VocabLookupEntry entry{};
    entry.lookup_key = b.lookup_key;
    entry.match_kind = b.match_kind;
    entry.language = b.language;
    entry.word_ids = b.word_ids;
    auto enc = HbinDatabaseCodec::EncodeVocabLookupEntry(entry);
    if (!enc.ok()) {
      return core::Result<WrittenFileMeta>::Error(enc.status.code, enc.status.message);
    }
    meta.blocks.push_back(std::move(enc.value));
  }
  out_key_count = static_cast<std::uint32_t>(meta.blocks.size());
  return core::Result<WrittenFileMeta>::Ok(std::move(meta));
}

void AppendMorphologyFileQueue(const std::vector<database::MorphologyRecord>& morphology,
                               std::vector<WrittenFileMeta>& file_queue) {
  const std::vector<std::pair<std::string, std::string>> files = {
      {"MORPHOLOGY/roots.hbin", "root"},
      {"MORPHOLOGY/prefixes.hbin", "prefix"},
      {"MORPHOLOGY/suffixes.hbin", "suffix"},
      {"MORPHOLOGY/inflections.hbin", "inflection"},
      {"MORPHOLOGY/derivations.hbin", "derivation"},
      {"MORPHOLOGY/compounds.hbin", "compound"},
      {"MORPHOLOGY/word_formation.hbin", "word_formation"},
      {"MORPHOLOGY/conjugations.hbin", "conjugation"},
      {"MORPHOLOGY/declensions.hbin", "declension"},
  };
  for (const auto& [rel, type] : files) {
    WrittenFileMeta m{rel, "MORPHOLOGY", DbFileType::DbMorphology, {}, {}};
    for (const auto& r : morphology) {
      if (r.morph_type == type) {
        auto enc = HbinDatabaseCodec::EncodeMorphology(r);
        if (enc.ok()) {
          m.blocks.push_back(std::move(enc.value));
          m.idx_specs.push_back({r.morph_id, "MORPHOLOGY", r.morph_type, r.language,
                                 static_cast<std::uint16_t>(DbBlockType::MorphemeEntry),
                                 true});
        }
      }
    }
    if (!m.blocks.empty()) file_queue.push_back(std::move(m));
  }
}

core::Result<WrittenFileMeta> BuildMorphologyLookupIndexMeta(
    const std::vector<database::MorphologyRecord>& morphology,
    std::uint32_t& out_key_count) {
  struct Bucket {
    std::string lookup_key;
    std::string match_kind;
    std::string language;
    std::vector<std::string> morph_ids;
  };
  std::unordered_map<std::string, Bucket> buckets;
  buckets.reserve(morphology.size() * 6U);

  auto add_key = [&](const std::string& raw_key, const std::string& kind,
                     const std::string& lang, const std::string& morph_id) {
    if (raw_key.empty() || morph_id.empty()) return;
    const std::string lowered = tokenizer::UnicodeProcessor::ToLowerAscii(
        tokenizer::UnicodeProcessor::Normalize(raw_key).normalized_text);
    if (lowered.empty()) return;
    const std::string bkey = kind + "\x1F" + lowered;
    auto& b = buckets[bkey];
    if (b.lookup_key.empty()) {
      b.lookup_key = lowered;
      b.match_kind = kind;
      b.language = lang;
    }
    if (std::find(b.morph_ids.begin(), b.morph_ids.end(), morph_id) == b.morph_ids.end()) {
      b.morph_ids.push_back(morph_id);
    }
  };

  auto split_slash_tokens = [](const std::string& s) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= s.size()) {
      const auto pos = s.find('/', start);
      std::string tok = (pos == std::string::npos) ? s.substr(start) : s.substr(start, pos - start);
      while (!tok.empty() && tok.front() == ' ') tok.erase(0, 1);
      while (!tok.empty() && tok.back() == ' ') tok.pop_back();
      if (!tok.empty()) out.push_back(std::move(tok));
      if (pos == std::string::npos) break;
      start = pos + 1;
    }
    return out;
  };

  for (const auto& r : morphology) {
    const std::string& infl = !r.inflected_form.empty() ? r.inflected_form : r.transformed_form;
    const std::string& lem = !r.lemma.empty() ? r.lemma : r.base_form;
    add_key(infl, "inflected", r.language, r.morph_id);
    if (infl.find('/') != std::string::npos) {
      for (const auto& part : split_slash_tokens(infl)) {
        add_key(part, "inflected", r.language, r.morph_id);
      }
    }
    add_key(r.normalized_form, "inflected", r.language, r.morph_id);
    add_key(lem, "lemma", r.language, r.morph_id);
    if (!r.base_form.empty() && r.base_form != lem) {
      add_key(r.base_form, "lemma", r.language, r.morph_id);
    }
    add_key(r.root_word, "root", r.language, r.morph_id);
    add_key(r.stem, "stem", r.language, r.morph_id);

    if (!r.romanized_form.empty()) {
      add_key(r.romanized_form, "romanized", r.language, r.morph_id);
      add_key(tokenizer::UnicodeProcessor::NormalizeHinglishVariant(r.romanized_form),
              "variant", r.language, r.morph_id);
    }
    if (r.language == "hinglish") {
      add_key(tokenizer::UnicodeProcessor::NormalizeHinglishVariant(infl),
              "variant", r.language, r.morph_id);
      add_key(tokenizer::UnicodeProcessor::NormalizeHinglishVariant(lem),
              "lemma", r.language, r.morph_id);
    }
    for (const auto& alt : r.alternate_spellings) {
      add_key(alt, "variant", r.language, r.morph_id);
      add_key(tokenizer::UnicodeProcessor::NormalizeHinglishVariant(alt),
              "variant", r.language, r.morph_id);
    }
    if (!r.base_word_id.empty()) {
      add_key(r.base_word_id, "word_id", r.language, r.morph_id);
    }
    for (const auto& wid : r.related_word_ids) {
      add_key(wid, "word_id", r.language, r.morph_id);
    }
    if (!r.pos.empty()) {
      add_key(r.pos, "pos", r.language, r.morph_id);
    }
    if (r.is_irregular) {
      add_key("irregular", "irregular", r.language, r.morph_id);
    }
  }

  WrittenFileMeta meta{"INDEX/morphology_lookup_index.hbin", "INDEX", DbFileType::DbIndex, {}, {}};
  std::vector<std::string> keys;
  keys.reserve(buckets.size());
  for (const auto& [k, _] : buckets) keys.push_back(k);
  std::sort(keys.begin(), keys.end());

  for (const auto& k : keys) {
    const auto& b = buckets[k];
    database::MorphLookupEntry entry{};
    entry.lookup_key = b.lookup_key;
    entry.match_kind = b.match_kind;
    entry.language = b.language;
    entry.morph_ids = b.morph_ids;
    auto enc = HbinDatabaseCodec::EncodeMorphLookupEntry(entry);
    if (!enc.ok()) {
      return core::Result<WrittenFileMeta>::Error(enc.status.code, enc.status.message);
    }
    meta.blocks.push_back(std::move(enc.value));
  }
  out_key_count = static_cast<std::uint32_t>(meta.blocks.size());
  return core::Result<WrittenFileMeta>::Ok(std::move(meta));
}

void AppendGrammarFileQueue(const std::vector<database::GrammarRecord>& grammar,
                            std::vector<WrittenFileMeta>& file_queue) {
  const std::vector<std::pair<std::string, std::string>> files = {
      {"GRAMMAR/parts_of_speech.hbin", "parts_of_speech"},
      {"GRAMMAR/nouns.hbin", "nouns"},
      {"GRAMMAR/pronouns.hbin", "pronouns"},
      {"GRAMMAR/verbs.hbin", "verbs"},
      {"GRAMMAR/adjectives.hbin", "adjectives"},
      {"GRAMMAR/adverbs.hbin", "adverbs"},
      {"GRAMMAR/prepositions.hbin", "prepositions"},
      {"GRAMMAR/postpositions.hbin", "postpositions"},
      {"GRAMMAR/conjunctions.hbin", "conjunctions"},
      {"GRAMMAR/determiners.hbin", "determiners"},
      {"GRAMMAR/auxiliaries.hbin", "auxiliaries"},
      {"GRAMMAR/tenses.hbin", "tenses"},
      {"GRAMMAR/aspects.hbin", "aspects"},
      {"GRAMMAR/moods.hbin", "moods"},
      {"GRAMMAR/grammatical_agreement.hbin", "grammatical_agreement"},
      {"GRAMMAR/sentence_structure.hbin", "sentence_structure"},
      {"GRAMMAR/punctuation.hbin", "punctuation"},
      {"GRAMMAR/grammar_exceptions.hbin", "grammar_exceptions"},
  };
  std::unordered_set<std::string> canonical_cats;
  for (const auto& [rel, cat] : files) {
    canonical_cats.insert(cat);
    WrittenFileMeta m{rel, "GRAMMAR", DbFileType::DbGrammar, {}, {}};
    for (const auto& r : grammar) {
      if (r.category == cat) {
        auto enc = HbinDatabaseCodec::EncodeGrammar(r);
        if (enc.ok()) {
          m.blocks.push_back(std::move(enc.value));
          m.idx_specs.push_back({r.grammar_id, "GRAMMAR", r.category, r.language,
                                 static_cast<std::uint16_t>(DbBlockType::GrammarRuleEntry),
                                 true});
        }
      }
    }
    if (!m.blocks.empty()) file_queue.push_back(std::move(m));
  }

  // Fallback shard for any non-canonical custom grammar categories so zero records are dropped
  WrittenFileMeta ext{"GRAMMAR/extended_grammar.hbin", "GRAMMAR", DbFileType::DbGrammar, {}, {}};
  for (const auto& r : grammar) {
    if (canonical_cats.find(r.category) == canonical_cats.end()) {
      auto enc = HbinDatabaseCodec::EncodeGrammar(r);
      if (enc.ok()) {
        ext.blocks.push_back(std::move(enc.value));
        ext.idx_specs.push_back({r.grammar_id, "GRAMMAR", r.category, r.language,
                                 static_cast<std::uint16_t>(DbBlockType::GrammarRuleEntry),
                                 true});
      }
    }
  }
  if (!ext.blocks.empty()) file_queue.push_back(std::move(ext));
}

void AppendSentencePatternFileQueue(
    const std::vector<database::SentencePatternRecord>& patterns,
    std::vector<WrittenFileMeta>& file_queue) {
  auto add_sent = [&](const std::string& rel, auto pred, bool primary_idx) {
    WrittenFileMeta m{rel, "SENTENCE", DbFileType::DbSentence, {}, {}};
    for (const auto& r : patterns) {
      if (pred(r)) {
        auto enc = HbinDatabaseCodec::EncodeSentencePattern(r);
        if (enc.ok()) {
          m.blocks.push_back(std::move(enc.value));
          m.idx_specs.push_back({r.pattern_id, "SENTENCE", r.sentence_type, r.language,
                                 static_cast<std::uint16_t>(DbBlockType::SentencePatternEntry),
                                 primary_idx});
        }
      }
    }
    if (!m.blocks.empty()) file_queue.push_back(std::move(m));
  };
  add_sent("SENTENCE/sentence_patterns.hbin", [](const auto&) { return true; }, true);
  add_sent("SENTENCE/sentence_types.hbin", [](const auto&) { return true; }, false);
  add_sent("SENTENCE/question_patterns.hbin", [](const auto& r) { return r.sentence_type == "question"; }, false);
  add_sent("SENTENCE/statement_patterns.hbin", [](const auto& r) { return r.sentence_type == "statement"; }, false);
  add_sent("SENTENCE/command_patterns.hbin", [](const auto& r) { return r.sentence_type == "command"; }, false);
  add_sent("SENTENCE/negative_patterns.hbin", [](const auto& r) { return r.sentence_type == "negative"; }, false);
  add_sent("SENTENCE/conditional_patterns.hbin", [](const auto& r) { return r.sentence_type == "conditional"; }, false);
  add_sent("SENTENCE/complex_sentences.hbin", [](const auto& r) { return r.sentence_type == "complex"; }, false);
  add_sent("SENTENCE/sentence_transformation.hbin", [](const auto& r) { return r.sentence_type == "negative" || r.sentence_type == "question"; }, false);
  add_sent("SENTENCE/sentence_validation.hbin", [](const auto& r) { return !r.word_order.empty(); }, false);
}

core::Result<WrittenFileMeta> BuildGrammarLookupIndexMeta(
    const std::vector<database::GrammarRecord>& grammar,
    const std::vector<database::SentencePatternRecord>& patterns,
    std::uint32_t& out_key_count) {
  struct Bucket {
    std::string lookup_key;
    std::string match_kind;
    std::string language;
    std::vector<std::string> record_ids;
  };
  std::unordered_map<std::string, Bucket> buckets;
  buckets.reserve((grammar.size() + patterns.size()) * 6U);

  auto add_key = [&](const std::string& raw_key, const std::string& kind,
                     const std::string& lang, const std::string& rec_id) {
    if (raw_key.empty() || rec_id.empty()) return;
    const std::string lowered = tokenizer::UnicodeProcessor::ToLowerAscii(
        tokenizer::UnicodeProcessor::Normalize(raw_key).normalized_text);
    if (lowered.empty()) return;
    const std::string bkey = kind + "\x1F" + lowered;
    auto& b = buckets[bkey];
    if (b.lookup_key.empty()) {
      b.lookup_key = lowered;
      b.match_kind = kind;
      b.language = lang;
    }
    if (std::find(b.record_ids.begin(), b.record_ids.end(), rec_id) == b.record_ids.end()) {
      b.record_ids.push_back(rec_id);
    }
  };

  for (const auto& g : grammar) {
    add_key(g.category, "category", g.language, g.grammar_id);
    add_key(g.subcategory, "subcategory", g.language, g.grammar_id);
    for (const auto& pos : g.applicable_pos) {
      add_key(pos, "pos", g.language, g.grammar_id);
    }
    for (const auto& feat : g.required_features) {
      add_key(feat, "pattern_token", g.language, g.grammar_id);
    }
    for (const auto& wid : g.vocabulary_dependencies) {
      add_key(wid, "pattern_token", g.language, g.grammar_id);
    }
    for (const auto& mid : g.morphology_dependencies) {
      add_key(mid, "pattern_token", g.language, g.grammar_id);
    }
    for (const auto& sp : tokenizer::UnicodeProcessor::SegmentWords(g.structure_pattern)) {
      if (!sp.is_punctuation && sp.text.size() >= 2U) {
        add_key(sp.text, "pattern_token", g.language, g.grammar_id);
      }
    }
    for (const auto& sp : tokenizer::UnicodeProcessor::SegmentWords(g.title)) {
      if (!sp.is_punctuation && sp.text.size() >= 3U) {
        add_key(sp.text, "pattern_token", g.language, g.grammar_id);
      }
    }
  }

  for (const auto& p : patterns) {
    add_key(p.sentence_type, "sentence_type", p.language, p.pattern_id);
    add_key(p.word_order, "word_order", p.language, p.pattern_id);
  }

  WrittenFileMeta meta{"INDEX/grammar_lookup_index.hbin", "INDEX", DbFileType::DbIndex, {}, {}};
  std::vector<std::string> keys;
  keys.reserve(buckets.size());
  for (const auto& [k, _] : buckets) keys.push_back(k);
  std::sort(keys.begin(), keys.end());

  for (const auto& k : keys) {
    const auto& b = buckets[k];
    database::GrammarLookupEntry entry{};
    entry.lookup_key = b.lookup_key;
    entry.match_kind = b.match_kind;
    entry.language = b.language;
    entry.record_ids = b.record_ids;
    auto enc = HbinDatabaseCodec::EncodeGrammarLookupEntry(entry);
    if (!enc.ok()) {
      return core::Result<WrittenFileMeta>::Error(enc.status.code, enc.status.message);
    }
    meta.blocks.push_back(std::move(enc.value));
  }
  out_key_count = static_cast<std::uint32_t>(meta.blocks.size());
  return core::Result<WrittenFileMeta>::Ok(std::move(meta));
}

}  // namespace

core::Result<PipelineReport> DatasetPipeline::RunFullPipeline(
    const std::filesystem::path& source_root,
    const std::filesystem::path& output_conversational_root) {
  PipelineReport report{};

  // Stage 1: Import RAW source datasets
  auto imp = DatasetImporter::ImportSourceDirectory(source_root);
  if (!imp.ok()) {
    return core::Result<PipelineReport>::Error(imp.status.code, imp.status.message);
  }
  SourceBundle bundle = std::move(imp.value);
  report.raw_records = static_cast<std::uint32_t>(
      bundle.characters.size() + bundle.vocabulary.size() + bundle.morphology.size() +
      bundle.grammar.size() + bundle.sentence_patterns.size() + bundle.semantics.size() +
      bundle.intents.size() + bundle.dialogue_turns.size() + bundle.context_rules.size() +
      bundle.multilingual.size() + bundle.pragmatics.size() + bundle.response_knowledge.size() +
      bundle.corpus_samples.size());

  // Stage 2: Comprehensive Vocabulary & Morphology Validation, Deduplication + Provenance Verification
  const auto vocab_report =
      DatasetValidator::ValidateAndCleanVocabulary(bundle.vocabulary, bundle.provenance);
  report.rejected_records += vocab_report.rejected;
  report.duplicates_removed += vocab_report.duplicates_removed;
  report.rejected_vocab_details = vocab_report.rejected_records;

  const auto morph_report = DatasetValidator::ValidateAndCleanMorphology(
      bundle.morphology, bundle.vocabulary, bundle.provenance);
  report.rejected_records += morph_report.rejected;
  report.duplicates_removed += morph_report.duplicates_removed;
  report.rejected_morphology_details = morph_report.rejected_records;

  const auto grammar_report = DatasetValidator::ValidateAndCleanGrammar(
      bundle.grammar, bundle.vocabulary, bundle.morphology, bundle.provenance);
  report.rejected_records += grammar_report.rejected;
  report.duplicates_removed += grammar_report.duplicates_removed;
  report.rejected_grammar_details.insert(report.rejected_grammar_details.end(),
                                         grammar_report.rejected_records.begin(),
                                         grammar_report.rejected_records.end());

  const auto pattern_report = DatasetValidator::ValidateAndCleanSentencePatterns(
      bundle.sentence_patterns, bundle.grammar, bundle.provenance);
  report.rejected_records += pattern_report.rejected;
  report.duplicates_removed += pattern_report.duplicates_removed;
  report.rejected_grammar_details.insert(report.rejected_grammar_details.end(),
                                         pattern_report.rejected_records.begin(),
                                         pattern_report.rejected_records.end());

  if (auto st = DatasetValidator::ValidateProvenance(bundle); !st.ok()) {
    return core::Result<PipelineReport>::Error(st.code, st.message);
  }

  // Keep snapshot of RAW corpus samples before cleaning/splitting
  const auto raw_corpus_snapshot = bundle.corpus_samples;

  // Stage 3 & 4: Cleaning + Unicode Normalization
  (void)DatasetValidator::CleanAndNormalize(bundle);
  const auto cleaned_corpus_snapshot = bundle.corpus_samples;

  // Stage 5: Deduplication
  report.duplicates_removed += DatasetValidator::DeduplicateCorpusAndVocab(bundle);
  report.cleaned_records = static_cast<std::uint32_t>(
      bundle.characters.size() + bundle.vocabulary.size() + bundle.morphology.size() +
      bundle.grammar.size() + bundle.sentence_patterns.size() + bundle.semantics.size() +
      bundle.intents.size() + bundle.dialogue_turns.size() + bundle.context_rules.size() +
      bundle.multilingual.size() + bundle.pragmatics.size() + bundle.response_knowledge.size() +
      bundle.corpus_samples.size());

  for (const auto& v : bundle.vocabulary) {
    if (v.language == "en") ++report.vocab_english;
    else if (v.language == "hi") ++report.vocab_hindi;
    else if (v.language == "hinglish") ++report.vocab_hinglish;
    report.vocab_senses += static_cast<std::uint32_t>(v.senses.size());
  }
  for (const auto& m : bundle.morphology) {
    if (m.language == "en") ++report.morphology_english;
    else if (m.language == "hi") ++report.morphology_hindi;
    else if (m.language == "hinglish") ++report.morphology_hinglish;
    if (m.is_irregular) ++report.morphology_irregulars;
  }
  for (const auto& g : bundle.grammar) {
    if (g.language == "en") ++report.grammar_english;
    else if (g.language == "hi") ++report.grammar_hindi;
    else if (g.language == "hinglish") ++report.grammar_hinglish;
  }
  report.sentence_patterns_total = static_cast<std::uint32_t>(bundle.sentence_patterns.size());

  // Stage 6 & 7: Language Identification & Annotation check
  for (auto& s : bundle.corpus_samples) {
    if (s.language.empty()) {
      const auto sc = tokenizer::UnicodeProcessor::DetectDominantScript(s.input_text);
      s.language = (sc == tokenizer::ScriptType::Devanagari) ? "hi"
                 : (sc == tokenizer::ScriptType::Mixed)      ? "hinglish"
                                                             : "en";
    }
  }

  // Stage 8 & 9: Grammar/Semantic validation & Quality filtering (score >= 0.70)
  if (auto st = DatasetValidator::ValidateGrammarAndSemantics(bundle); !st.ok()) {
    return core::Result<PipelineReport>::Error(st.code, st.message);
  }
  {
    std::vector<database::DatasetSampleRecord> filtered;
    for (auto& s : bundle.corpus_samples) {
      if (s.quality_score >= 0.70F && !s.input_text.empty() && !s.target_response.empty()) {
        filtered.push_back(std::move(s));
      } else {
        ++report.rejected_records;
      }
    }
    bundle.corpus_samples = std::move(filtered);
  }

  // Stage 10: Deterministic balanced Train (80%) / Validation (10%) / Test (10%) Splitting + Leakage check
  for (std::size_t i = 0; i < bundle.corpus_samples.size(); ++i) {
    const std::size_t bucket = i % 10U;
    if (bucket == 8U) bundle.corpus_samples[i].split = "validation";
    else if (bucket == 9U) bundle.corpus_samples[i].split = "test";
    else bundle.corpus_samples[i].split = "train";
  }
  auto leak = DatasetValidator::CheckAndFixTrainValTestLeakage(bundle.corpus_samples);
  if (!leak.ok()) {
    return core::Result<PipelineReport>::Error(leak.status.code, leak.status.message);
  }
  report.leakage_conflicts_detected = leak.value;

  // Create complete directory skeleton (all 19 directories + subdirs)
  std::error_code ec;
  const std::vector<std::filesystem::path> dirs = {
      output_conversational_root / "CORE",
      output_conversational_root / "ALPHABET",
      output_conversational_root / "VOCABULARY",
      output_conversational_root / "MORPHOLOGY",
      output_conversational_root / "GRAMMAR",
      output_conversational_root / "SEMANTICS",
      output_conversational_root / "SENTENCE",
      output_conversational_root / "INTENT",
      output_conversational_root / "DIALOGUE",
      output_conversational_root / "CONTEXT",
      output_conversational_root / "MULTILINGUAL",
      output_conversational_root / "PRAGMATICS",
      output_conversational_root / "RESPONSE",
      output_conversational_root / "TRAINING_DATA" / "RAW",
      output_conversational_root / "TRAINING_DATA" / "CLEANED",
      output_conversational_root / "TRAINING_DATA" / "NORMALIZED",
      output_conversational_root / "TRAINING_DATA" / "ANNOTATED",
      output_conversational_root / "TRAINING_DATA" / "TRAIN",
      output_conversational_root / "TRAINING_DATA" / "VALIDATION",
      output_conversational_root / "TRAINING_DATA" / "TEST",
      output_conversational_root / "INDEX",
      output_conversational_root / "CACHE" / "vocabulary_cache",
      output_conversational_root / "CACHE" / "grammar_cache",
      output_conversational_root / "CACHE" / "semantic_cache",
      output_conversational_root / "CACHE" / "active_context_cache",
      output_conversational_root / "TRANSACTIONS",
      output_conversational_root / "BACKUP",
      output_conversational_root / "SYSTEM",
  };
  for (const auto& d : dirs) {
    std::filesystem::create_directories(d, ec);
    if (ec) {
      return core::Result<PipelineReport>::Error(core::ErrorCode::IoError,
                                                 "Failed creating dir: " + d.string());
    }
  }

  // Write cache placeholders & WAL & backup policy marker
  for (const auto& sub : {"CACHE/vocabulary_cache/.gitkeep", "CACHE/grammar_cache/.gitkeep",
                          "CACHE/semantic_cache/.gitkeep", "CACHE/active_context_cache/.gitkeep",
                          "BACKUP/.gitkeep"}) {
    std::ofstream marker(output_conversational_root / sub);
    marker << "# Managed runtime directory\n";
  }
  {
    std::ofstream wal(output_conversational_root / "TRANSACTIONS" / "database.wal");
    wal << "BEGIN|TX-PIPELINE-GEN|CONVERSATIONAL\nCOMMIT|TX-PIPELINE-GEN\n";
  }

  // Count verified vs synthetic across all records
  auto tally_synth = [&](bool is_synth) {
    if (is_synth) ++report.synthetic_records;
    else ++report.verified_records;
  };
  for (std::size_t i = 0; i < bundle.characters.size(); ++i) tally_synth(false);
  for (const auto& v : bundle.vocabulary) tally_synth(v.is_synthetic || !v.verified);
  for (const auto& m : bundle.morphology) tally_synth(!m.verified);
  for (const auto& g : bundle.grammar) tally_synth(!g.verified);
  for (const auto& sp : bundle.sentence_patterns) tally_synth(sp.is_synthetic);
  for (const auto& s : bundle.semantics) tally_synth(!s.verified);
  for (const auto& it : bundle.intents) tally_synth(it.is_synthetic);
  for (const auto& d : bundle.dialogue_turns) tally_synth(d.is_synthetic);
  for (const auto& c : bundle.context_rules) tally_synth(c.is_synthetic);
  for (const auto& ml : bundle.multilingual) tally_synth(!ml.verified);
  for (const auto& pr : bundle.pragmatics) tally_synth(pr.is_synthetic);
  for (const auto& rs : bundle.response_knowledge) tally_synth(rs.is_synthetic);
  for (const auto& cs : bundle.corpus_samples) tally_synth(cs.is_synthetic);

  std::vector<WrittenFileMeta> file_queue;

  // --- ALPHABET/ ---
  {
    auto add_char_file = [&](const std::string& rel, auto pred, bool primary_idx) {
      WrittenFileMeta m{rel, "ALPHABET", DbFileType::DbAlphabet, {}, {}};
      for (const auto& c : bundle.characters) {
        if (pred(c)) {
          auto enc = HbinDatabaseCodec::EncodeCharacter(c);
          if (enc.ok()) {
            m.blocks.push_back(std::move(enc.value));
            m.idx_specs.push_back({c.char_id, "ALPHABET", c.utf8_char, c.script,
                                   static_cast<std::uint16_t>(DbBlockType::CharacterEntry),
                                   primary_idx});
          }
        }
      }
      if (!m.blocks.empty()) file_queue.push_back(std::move(m));
    };
    add_char_file("ALPHABET/latin_alphabet.hbin",
                  [](const auto& c) { return c.script == "Latin"; }, false);
    add_char_file("ALPHABET/devanagari_alphabet.hbin",
                  [](const auto& c) { return c.script == "Devanagari"; }, false);
    add_char_file("ALPHABET/unicode_characters.hbin",
                  [](const auto&) { return true; }, true);
    add_char_file("ALPHABET/character_properties.hbin",
                  [](const auto& c) { return c.is_combining || c.is_word_boundary; }, false);
    add_char_file("ALPHABET/phonetic_units.hbin",
                  [](const auto& c) { return !c.romanized.empty() || c.category == "vowel"; }, false);
    add_char_file("ALPHABET/grapheme_registry.hbin",
                  [](const auto& c) { return c.category == "virama" || c.category == "matra" || c.category == "vowel"; },
                  false);
  }

  // --- VOCABULARY/ ---
  AppendVocabularyFileQueue(bundle.vocabulary, file_queue);

  // --- MORPHOLOGY/ ---
  AppendMorphologyFileQueue(bundle.morphology, file_queue);

  // --- GRAMMAR/ ---
  AppendGrammarFileQueue(bundle.grammar, file_queue);

  // --- SEMANTICS/ ---
  {
    auto add_sem = [&](const std::string& rel, auto pred, bool primary_idx) {
      WrittenFileMeta m{rel, "SEMANTICS", DbFileType::DbSemantics, {}, {}};
      for (const auto& s : bundle.semantics) {
        if (pred(s)) {
          auto enc = HbinDatabaseCodec::EncodeSemantic(s);
          if (enc.ok()) {
            m.blocks.push_back(std::move(enc.value));
            m.idx_specs.push_back({s.semantic_id, "SEMANTICS", s.relation_type, s.language,
                                   static_cast<std::uint16_t>(DbBlockType::SemanticRelationEntry),
                                   primary_idx});
          }
        }
      }
      if (!m.blocks.empty()) file_queue.push_back(std::move(m));
    };
    add_sem("SEMANTICS/word_meanings.hbin", [](const auto& s) { return s.relation_type == "polysemy" || s.relation_type == "word_context"; }, false);
    add_sem("SEMANTICS/multiple_meanings.hbin", [](const auto& s) { return s.relation_type == "polysemy" || s.relation_type == "homonym"; }, false);
    add_sem("SEMANTICS/synonyms.hbin", [](const auto& s) { return s.relation_type == "synonym"; }, false);
    add_sem("SEMANTICS/antonyms.hbin", [](const auto& s) { return s.relation_type == "antonym"; }, false);
    add_sem("SEMANTICS/homonyms.hbin", [](const auto& s) { return s.relation_type == "homonym"; }, false);
    add_sem("SEMANTICS/homophones.hbin", [](const auto& s) { return s.relation_type == "homophone"; }, false);
    add_sem("SEMANTICS/polysemy.hbin", [](const auto& s) { return s.relation_type == "polysemy"; }, false);
    add_sem("SEMANTICS/semantic_relations.hbin", [](const auto&) { return true; }, true);
    add_sem("SEMANTICS/semantic_roles.hbin", [](const auto& s) { return s.relation_type == "semantic_role"; }, false);
    add_sem("SEMANTICS/concept_registry.hbin", [](const auto& s) { return !s.concept_id.empty(); }, false);
    add_sem("SEMANTICS/word_context.hbin", [](const auto& s) { return s.relation_type == "word_context" || s.relation_type == "polysemy"; }, false);
    add_sem("SEMANTICS/figurative_language.hbin", [](const auto& s) { return s.relation_type == "idiom" || s.relation_type == "metaphor"; }, false);
    add_sem("SEMANTICS/idioms.hbin", [](const auto& s) { return s.relation_type == "idiom"; }, false);
    add_sem("SEMANTICS/metaphors.hbin", [](const auto& s) { return s.relation_type == "metaphor"; }, false);
    add_sem("SEMANTICS/phrasal_expressions.hbin", [](const auto& s) { return s.relation_type == "phrasal"; }, false);
  }

  // --- SENTENCE/ ---
  AppendSentencePatternFileQueue(bundle.sentence_patterns, file_queue);

  // --- INTENT/ ---
  {
    auto add_int = [&](const std::string& rel, auto pred, bool primary_idx) {
      WrittenFileMeta m{rel, "INTENT", DbFileType::DbIntent, {}, {}};
      for (const auto& r : bundle.intents) {
        if (pred(r)) {
          auto enc = HbinDatabaseCodec::EncodeIntent(r);
          if (enc.ok()) {
            m.blocks.push_back(std::move(enc.value));
            m.idx_specs.push_back({r.intent_id, "INTENT", r.intent_name, r.language,
                                   static_cast<std::uint16_t>(DbBlockType::IntentEntry),
                                   primary_idx});
          }
        }
      }
      if (!m.blocks.empty()) file_queue.push_back(std::move(m));
    };
    add_int("INTENT/intent_registry.hbin", [](const auto&) { return true; }, true);
    add_int("INTENT/question_intents.hbin", [](const auto& r) { return r.category == "question"; }, false);
    add_int("INTENT/request_intents.hbin", [](const auto& r) { return r.category == "request"; }, false);
    add_int("INTENT/command_intents.hbin", [](const auto& r) { return r.category == "command"; }, false);
    add_int("INTENT/information_intents.hbin", [](const auto& r) { return r.intent_name == "information_question"; }, false);
    add_int("INTENT/confirmation_intents.hbin", [](const auto& r) { return r.category == "confirmation"; }, false);
    add_int("INTENT/correction_intents.hbin", [](const auto& r) { return r.category == "correction"; }, false);
    add_int("INTENT/emotional_expressions.hbin", [](const auto& r) { return r.category == "emotional"; }, false);
    add_int("INTENT/conversational_intents.hbin", [](const auto& r) { return r.category == "conversational"; }, false);
    add_int("INTENT/intent_examples.hbin", [](const auto& r) { return !r.examples.empty(); }, false);
  }

  // --- DIALOGUE/ ---
  {
    auto add_dlg = [&](const std::string& rel, auto pred, bool primary_idx) {
      WrittenFileMeta m{rel, "DIALOGUE", DbFileType::DbDialogue, {}, {}};
      for (const auto& d : bundle.dialogue_turns) {
        if (pred(d)) {
          auto enc = HbinDatabaseCodec::EncodeDialogueTurn(d);
          if (enc.ok()) {
            const std::string id = d.conversation_id + "#" + std::to_string(d.turn_id);
            m.blocks.push_back(std::move(enc.value));
            m.idx_specs.push_back({id, "DIALOGUE", d.conversation_id, d.language,
                                   static_cast<std::uint16_t>(DbBlockType::DialogueTurnEntry),
                                   primary_idx});
          }
        }
      }
      if (!m.blocks.empty()) file_queue.push_back(std::move(m));
    };
    add_dlg("DIALOGUE/dialogue_patterns.hbin", [](const auto&) { return true; }, true);
    add_dlg("DIALOGUE/greetings.hbin", [](const auto& d) { return d.conversation_id == "DLG-HG-001" || d.turn_id == 1; }, false);
    add_dlg("DIALOGUE/introductions.hbin", [](const auto& d) { return d.speaker_role == "assistant" && d.turn_id == 2; }, false);
    add_dlg("DIALOGUE/questions_answers.hbin", [](const auto& d) { return d.conversation_id == "DLG-EN-001"; }, false);
    add_dlg("DIALOGUE/follow_up_patterns.hbin", [](const auto& d) { return d.intent == "INT-FOLLOW-001"; }, false);
    add_dlg("DIALOGUE/turn_taking.hbin", [](const auto& d) { return d.turn_id >= 2; }, false);
    add_dlg("DIALOGUE/clarification_patterns.hbin", [](const auto& d) { return d.conversation_id == "DLG-HI-001"; }, false);
    add_dlg("DIALOGUE/conversational_transitions.hbin", [](const auto& d) { return !d.context_references.empty(); }, false);
    add_dlg("DIALOGUE/natural_responses.hbin", [](const auto& d) { return d.speaker_role == "assistant"; }, false);
    add_dlg("DIALOGUE/conversation_examples.hbin", [](const auto&) { return true; }, false);
  }

  // --- CONTEXT/ ---
  {
    auto add_ctx = [&](const std::string& rel, auto pred, bool primary_idx) {
      WrittenFileMeta m{rel, "CONTEXT", DbFileType::DbContext, {}, {}};
      for (const auto& c : bundle.context_rules) {
        if (pred(c)) {
          auto enc = HbinDatabaseCodec::EncodeContextKnowledge(c);
          if (enc.ok()) {
            m.blocks.push_back(std::move(enc.value));
            m.idx_specs.push_back({c.context_id, "CONTEXT", c.context_type, c.language,
                                   static_cast<std::uint16_t>(DbBlockType::ContextRuleEntry),
                                   primary_idx});
          }
        }
      }
      if (!m.blocks.empty()) file_queue.push_back(std::move(m));
    };
    add_ctx("CONTEXT/contextual_meanings.hbin", [](const auto&) { return true; }, true);
    add_ctx("CONTEXT/reference_resolution.hbin", [](const auto& c) { return c.context_type == "reference_resolution"; }, false);
    add_ctx("CONTEXT/pronoun_resolution.hbin", [](const auto& c) { return c.context_type == "pronoun_resolution"; }, false);
    add_ctx("CONTEXT/conversation_context.hbin", [](const auto& c) { return !c.prior_turn.empty(); }, false);
    add_ctx("CONTEXT/temporal_references.hbin", [](const auto& c) { return c.context_type == "temporal_references"; }, false);
    add_ctx("CONTEXT/ambiguity_resolution.hbin", [](const auto& c) { return c.context_type == "ambiguity_resolution" || !c.disambiguation_question.empty(); }, false);
    add_ctx("CONTEXT/topic_continuity.hbin", [](const auto& c) { return c.context_type == "reference_resolution" || c.context_type == "temporal_references"; }, false);
    add_ctx("CONTEXT/context_relationships.hbin", [](const auto&) { return true; }, false);
  }

  // --- MULTILINGUAL/ ---
  {
    auto add_ml = [&](const std::string& rel, auto pred, bool primary_idx) {
      WrittenFileMeta m{rel, "MULTILINGUAL", DbFileType::DbMultilingual, {}, {}};
      for (const auto& r : bundle.multilingual) {
        if (pred(r)) {
          auto enc = HbinDatabaseCodec::EncodeMultilingual(r);
          if (enc.ok()) {
            m.blocks.push_back(std::move(enc.value));
            m.idx_specs.push_back({r.multi_id, "MULTILINGUAL", r.concept_id, "multilingual",
                                   static_cast<std::uint16_t>(DbBlockType::MultilingualEntry),
                                   primary_idx});
          }
        }
      }
      if (!m.blocks.empty()) file_queue.push_back(std::move(m));
    };
    add_ml("MULTILINGUAL/language_registry.hbin", [](const auto& r) { return r.record_kind == "language"; }, false);
    add_ml("MULTILINGUAL/language_detection.hbin", [](const auto& r) { return r.record_kind == "detection"; }, false);
    add_ml("MULTILINGUAL/english_hindi_mapping.hbin", [](const auto&) { return true; }, true);
    add_ml("MULTILINGUAL/hinglish_patterns.hbin", [](const auto& r) { return r.record_kind == "hinglish_pattern"; }, false);
    add_ml("MULTILINGUAL/code_switching.hbin", [](const auto& r) { return r.record_kind == "code_switch"; }, false);
    add_ml("MULTILINGUAL/transliteration.hbin", [](const auto& r) { return r.record_kind == "transliteration"; }, false);
    add_ml("MULTILINGUAL/translation_equivalence.hbin", [](const auto& r) { return r.record_kind == "equivalence"; }, false);
    add_ml("MULTILINGUAL/language_specific_grammar.hbin", [](const auto& r) { return r.record_kind == "language_specific_grammar"; }, false);
  }

  // --- PRAGMATICS/ ---
  {
    auto add_prg = [&](const std::string& rel, auto pred, bool primary_idx) {
      WrittenFileMeta m{rel, "PRAGMATICS", DbFileType::DbPragmatics, {}, {}};
      for (const auto& r : bundle.pragmatics) {
        if (pred(r)) {
          auto enc = HbinDatabaseCodec::EncodePragmatics(r);
          if (enc.ok()) {
            m.blocks.push_back(std::move(enc.value));
            m.idx_specs.push_back({r.prag_id, "PRAGMATICS", r.category, r.language,
                                   static_cast<std::uint16_t>(DbBlockType::PragmaticEntry),
                                   primary_idx});
          }
        }
      }
      if (!m.blocks.empty()) file_queue.push_back(std::move(m));
    };
    add_prg("PRAGMATICS/politeness.hbin", [](const auto& r) { return r.category == "politeness"; }, false);
    add_prg("PRAGMATICS/conversational_tone.hbin", [](const auto& r) { return r.category == "politeness" || r.category == "sarcasm_and_irony"; }, false);
    add_prg("PRAGMATICS/implied_meanings.hbin", [](const auto& r) { return r.category != "politeness"; }, false);
    add_prg("PRAGMATICS/indirect_requests.hbin", [](const auto& r) { return r.category == "indirect_request"; }, false);
    add_prg("PRAGMATICS/conversational_expectations.hbin", [](const auto&) { return true; }, false);
    add_prg("PRAGMATICS/sarcasm_and_irony.hbin", [](const auto& r) { return r.category == "sarcasm_and_irony"; }, false);
    add_prg("PRAGMATICS/discourse_relations.hbin", [](const auto&) { return true; }, true);
  }

  // --- RESPONSE/ ---
  {
    auto add_rsp = [&](const std::string& rel, auto pred, bool primary_idx) {
      WrittenFileMeta m{rel, "RESPONSE", DbFileType::DbResponse, {}, {}};
      for (const auto& r : bundle.response_knowledge) {
        if (pred(r)) {
          auto enc = HbinDatabaseCodec::EncodeResponseKnowledge(r);
          if (enc.ok()) {
            m.blocks.push_back(std::move(enc.value));
            m.idx_specs.push_back({r.resp_id, "RESPONSE", r.intent, r.language,
                                   static_cast<std::uint16_t>(DbBlockType::ResponseKnowledgeEntry),
                                   primary_idx});
          }
        }
      }
      if (!m.blocks.empty()) file_queue.push_back(std::move(m));
    };
    add_rsp("RESPONSE/response_construction.hbin", [](const auto&) { return true; }, true);
    add_rsp("RESPONSE/grammar_generation.hbin", [](const auto& r) { return !r.coherence_rule.empty(); }, false);
    add_rsp("RESPONSE/response_templates.hbin", [](const auto& r) { return !r.pattern.empty(); }, false);
    add_rsp("RESPONSE/response_variation.hbin", [](const auto& r) { return r.category == "variation"; }, false);
    add_rsp("RESPONSE/answer_relevance.hbin", [](const auto& r) { return !r.intent.empty(); }, false);
    add_rsp("RESPONSE/response_validation.hbin", [](const auto& r) { return !r.coherence_rule.empty(); }, false);
    add_rsp("RESPONSE/uncertainty_expressions.hbin", [](const auto& r) { return r.category == "uncertainty"; }, false);
  }

  // --- TRAINING_DATA/ ---
  {
    auto encode_samples = [&](const std::string& rel, const std::vector<database::DatasetSampleRecord>& vec,
                              const std::string& split_filter, bool primary_idx) {
      WrittenFileMeta m{rel, "TRAINING_DATA", DbFileType::DbTrainingShard, {}, {}};
      for (const auto& s : vec) {
        if (split_filter.empty() || s.split == split_filter) {
          auto enc = HbinDatabaseCodec::EncodeDatasetSample(s);
          if (enc.ok()) {
            m.blocks.push_back(std::move(enc.value));
            m.idx_specs.push_back({s.sample_id, "TRAINING_DATA", s.split, s.language,
                                   static_cast<std::uint16_t>(DbBlockType::DatasetSampleEntry),
                                   primary_idx});
          }
        }
      }
      if (!m.blocks.empty()) file_queue.push_back(std::move(m));
    };
    encode_samples("TRAINING_DATA/RAW/raw_corpus.hbin", raw_corpus_snapshot, "", false);
    encode_samples("TRAINING_DATA/CLEANED/cleaned_corpus.hbin", cleaned_corpus_snapshot, "", false);
    encode_samples("TRAINING_DATA/NORMALIZED/normalized_corpus.hbin", bundle.corpus_samples, "", false);
    encode_samples("TRAINING_DATA/ANNOTATED/annotated_corpus.hbin", bundle.corpus_samples, "", false);
    encode_samples("TRAINING_DATA/TRAIN/train_shard_000.hbin", bundle.corpus_samples, "train", true);
    encode_samples("TRAINING_DATA/VALIDATION/validation_shard_000.hbin", bundle.corpus_samples, "validation", true);
    encode_samples("TRAINING_DATA/TEST/test_shard_000.hbin", bundle.corpus_samples, "test", true);

    for (const auto& s : bundle.corpus_samples) {
      if (s.split == "train") ++report.train_samples;
      else if (s.split == "validation") ++report.validation_samples;
      else if (s.split == "test") ++report.test_samples;
    }

    // Export tokenizer training corpus lines
    tokenizer::Tokenizer tok;
    std::ofstream tok_out(output_conversational_root / "TRAINING_DATA" / "TRAIN" / "tokenizer_training.txt");
    for (const auto& s : bundle.corpus_samples) {
      if (s.split == "train") {
        tok_out << tok.ExportTrainingCorpusLine(s.input_text) << "\n";
        tok_out << tok.ExportTrainingCorpusLine(s.target_response) << "\n";
      }
    }

    // Provenance file
    WrittenFileMeta prov_m{"TRAINING_DATA/DATASET_PROVENANCE.hbin", "TRAINING_DATA", DbFileType::DbTrainingShard, {}, {}};
    for (const auto& p : bundle.provenance) {
      auto enc = HbinDatabaseCodec::EncodeProvenance(p);
      if (enc.ok()) prov_m.blocks.push_back(std::move(enc.value));
    }
    file_queue.push_back(std::move(prov_m));
  }

  // --- CORE/ entities & relations ---
  {
    WrittenFileMeta ent_m{"CORE/entity_registry.hbin", "CORE", DbFileType::DbCore, {}, {}};
    for (const auto& s : bundle.semantics) {
      if (!s.concept_id.empty()) {
        auto enc = HbinDatabaseCodec::EncodeSemantic(s);
        if (enc.ok()) ent_m.blocks.push_back(std::move(enc.value));
      }
    }
    file_queue.push_back(std::move(ent_m));

    WrittenFileMeta rel_m{"CORE/relation_registry.hbin", "CORE", DbFileType::DbCore, {}, {}};
    for (const auto& r : bundle.multilingual) {
      auto enc = HbinDatabaseCodec::EncodeMultilingual(r);
      if (enc.ok()) rel_m.blocks.push_back(std::move(enc.value));
    }
    file_queue.push_back(std::move(rel_m));
  }

  // Write domain data files first and collect manifests, integrity digests, and index entries
  std::vector<DbManifestEntry> manifests;
  std::vector<DbIntegrityEntry> integrities;
  std::vector<DbIndexEntry> all_indices;
  for (const auto& wf : file_queue) {
    if (auto st = ComputeIntegrityAndWrite(output_conversational_root, wf, manifests, integrities,
                                           all_indices, report.hbin_files_written);
        !st.ok()) {
      return core::Result<PipelineReport>::Error(st.code, st.message);
    }
  }
  report.total_indexed_records = static_cast<std::uint32_t>(all_indices.size());

  // --- Write TRAINING_DATA/DATASET_MANIFEST.hbin & DATASET_STATISTICS.hbin ---
  {
    WrittenFileMeta dm{"TRAINING_DATA/DATASET_MANIFEST.hbin", "TRAINING_DATA", DbFileType::DbTrainingShard, {}, {}};
    for (const auto& m : manifests) {
      if (m.domain == "TRAINING_DATA") {
        auto enc = HbinDatabaseCodec::EncodeManifestEntry(m);
        if (enc.ok()) dm.blocks.push_back(std::move(enc.value));
      }
    }
    if (auto st = ComputeIntegrityAndWrite(output_conversational_root, dm, manifests, integrities,
                                           all_indices, report.hbin_files_written);
        !st.ok()) {
      return core::Result<PipelineReport>::Error(st.code, st.message);
    }

    database::DbVersionInfo ds_stat{};
    ds_stat.db_id = "FRIDAY-TRAINING-CORPUS";
    ds_stat.db_version = "1.0.0";
    ds_stat.total_files = 7;
    ds_stat.total_records = report.train_samples + report.validation_samples + report.test_samples;
    ds_stat.created_date = "2026-12-12";
    WrittenFileMeta ds{"TRAINING_DATA/DATASET_STATISTICS.hbin", "TRAINING_DATA", DbFileType::DbTrainingShard, {}, {}};
    auto stat_blk = HbinDatabaseCodec::EncodeVersionInfo(ds_stat);
    if (stat_blk.ok()) ds.blocks.push_back(std::move(stat_blk.value));
    if (auto st = ComputeIntegrityAndWrite(output_conversational_root, ds, manifests, integrities,
                                           all_indices, report.hbin_files_written);
        !st.ok()) {
      return core::Result<PipelineReport>::Error(st.code, st.message);
    }
  }

  // --- Write INDEX/*.hbin ---
  {
    auto write_index_file = [&](const std::string& rel, auto pred) -> core::Status {
      WrittenFileMeta im{rel, "INDEX", DbFileType::DbIndex, {}, {}};
      for (const auto& ie : all_indices) {
        if (pred(ie)) {
          auto enc = HbinDatabaseCodec::EncodeIndexEntry(ie);
          if (enc.ok()) im.blocks.push_back(std::move(enc.value));
        }
      }
      if (im.blocks.empty()) {
        // Every domain index carries at least one anchor entry so zero files are empty
        if (!all_indices.empty()) {
          auto enc = HbinDatabaseCodec::EncodeIndexEntry(all_indices.front());
          if (enc.ok()) im.blocks.push_back(std::move(enc.value));
        }
      }
      return ComputeIntegrityAndWrite(output_conversational_root, im, manifests, integrities,
                                      all_indices, report.hbin_files_written);
    };
    if (auto st = write_index_file("INDEX/global_word_index.hbin", [](const auto&) { return true; }); !st.ok()) return core::Result<PipelineReport>::Error(st.code, st.message);
    if (auto st = write_index_file("INDEX/vocabulary_index.hbin", [](const auto& e) { return e.domain == "VOCABULARY"; }); !st.ok()) return core::Result<PipelineReport>::Error(st.code, st.message);
    if (auto st = write_index_file("INDEX/morphology_index.hbin", [](const auto& e) { return e.domain == "MORPHOLOGY"; }); !st.ok()) return core::Result<PipelineReport>::Error(st.code, st.message);
    if (auto st = write_index_file("INDEX/grammar_index.hbin", [](const auto& e) { return e.domain == "GRAMMAR"; }); !st.ok()) return core::Result<PipelineReport>::Error(st.code, st.message);
    if (auto st = write_index_file("INDEX/semantic_index.hbin", [](const auto& e) { return e.domain == "SEMANTICS"; }); !st.ok()) return core::Result<PipelineReport>::Error(st.code, st.message);
    if (auto st = write_index_file("INDEX/intent_index.hbin", [](const auto& e) { return e.domain == "INTENT"; }); !st.ok()) return core::Result<PipelineReport>::Error(st.code, st.message);
    if (auto st = write_index_file("INDEX/dialogue_index.hbin", [](const auto& e) { return e.domain == "DIALOGUE"; }); !st.ok()) return core::Result<PipelineReport>::Error(st.code, st.message);
    if (auto st = write_index_file("INDEX/language_index.hbin", [](const auto& e) { return e.domain == "MULTILINGUAL"; }); !st.ok()) return core::Result<PipelineReport>::Error(st.code, st.message);
    if (auto st = write_index_file("INDEX/concept_index.hbin", [](const auto& e) { return e.domain == "SEMANTICS" || e.domain == "MULTILINGUAL"; }); !st.ok()) return core::Result<PipelineReport>::Error(st.code, st.message);

    auto lookup_meta = BuildVocabLookupIndexMeta(bundle.vocabulary, report.vocab_lookup_keys);
    if (!lookup_meta.ok()) {
      return core::Result<PipelineReport>::Error(lookup_meta.status.code,
                                                 lookup_meta.status.message);
    }
    if (auto st = ComputeIntegrityAndWrite(output_conversational_root, lookup_meta.value, manifests,
                                           integrities, all_indices, report.hbin_files_written);
        !st.ok()) {
      return core::Result<PipelineReport>::Error(st.code, st.message);
    }

    auto morph_lookup_meta =
        BuildMorphologyLookupIndexMeta(bundle.morphology, report.morphology_lookup_keys);
    if (!morph_lookup_meta.ok()) {
      return core::Result<PipelineReport>::Error(morph_lookup_meta.status.code,
                                                 morph_lookup_meta.status.message);
    }
    if (auto st = ComputeIntegrityAndWrite(output_conversational_root, morph_lookup_meta.value,
                                           manifests, integrities, all_indices,
                                           report.hbin_files_written);
        !st.ok()) {
      return core::Result<PipelineReport>::Error(st.code, st.message);
    }

    auto grammar_lookup_meta = BuildGrammarLookupIndexMeta(
        bundle.grammar, bundle.sentence_patterns, report.grammar_lookup_keys);
    if (!grammar_lookup_meta.ok()) {
      return core::Result<PipelineReport>::Error(grammar_lookup_meta.status.code,
                                                 grammar_lookup_meta.status.message);
    }
    if (auto st = ComputeIntegrityAndWrite(output_conversational_root, grammar_lookup_meta.value,
                                           manifests, integrities, all_indices,
                                           report.hbin_files_written);
        !st.ok()) {
      return core::Result<PipelineReport>::Error(st.code, st.message);
    }
  }

  // --- Write SYSTEM/*.hbin & remaining CORE/*.hbin ---
  database::DbVersionInfo vinfo{};
  vinfo.db_id = "FRIDAY-CONVERSATIONAL-DB";
  vinfo.db_version = "1.0.0";
  vinfo.db_version_packed = (1U << 16U);
  vinfo.hbin_schema_major = hbin::kSchemaMajor;
  vinfo.hbin_schema_minor = hbin::kSchemaMinor;
  vinfo.total_files = report.hbin_files_written + 8U;
  vinfo.total_records = report.total_indexed_records;
  vinfo.created_date = "2026-12-12";

  {
    WrittenFileMeta sv{"SYSTEM/schema_version.hbin", "SYSTEM", DbFileType::DbSystem, {}, {}};
    auto vb = HbinDatabaseCodec::EncodeVersionInfo(vinfo);
    if (vb.ok()) sv.blocks.push_back(vb.value);
    if (auto st = ComputeIntegrityAndWrite(output_conversational_root, sv, manifests, integrities,
                                           all_indices, report.hbin_files_written);
        !st.ok()) {
      return core::Result<PipelineReport>::Error(st.code, st.message);
    }

    WrittenFileMeta mg{"SYSTEM/migration_registry.hbin", "SYSTEM", DbFileType::DbSystem, {}, {}};
    if (vb.ok()) mg.blocks.push_back(vb.value);
    if (auto st = ComputeIntegrityAndWrite(output_conversational_root, mg, manifests, integrities,
                                           all_indices, report.hbin_files_written);
        !st.ok()) {
      return core::Result<PipelineReport>::Error(st.code, st.message);
    }

    WrittenFileMeta hl{"SYSTEM/database_health.hbin", "SYSTEM", DbFileType::DbSystem, {}, {}};
    if (vb.ok()) hl.blocks.push_back(vb.value);
    if (auto st = ComputeIntegrityAndWrite(output_conversational_root, hl, manifests, integrities,
                                           all_indices, report.hbin_files_written);
        !st.ok()) {
      return core::Result<PipelineReport>::Error(st.code, st.message);
    }

    WrittenFileMeta cv{"CORE/database_version.hbin", "CORE", DbFileType::DbCore, {}, {}};
    if (vb.ok()) cv.blocks.push_back(vb.value);
    if (auto st = ComputeIntegrityAndWrite(output_conversational_root, cv, manifests, integrities,
                                           all_indices, report.hbin_files_written);
        !st.ok()) {
      return core::Result<PipelineReport>::Error(st.code, st.message);
    }

    WrittenFileMeta cs{"CORE/database_schema.hbin", "CORE", DbFileType::DbCore, {}, {}};
    for (const auto& m : manifests) {
      auto mb = HbinDatabaseCodec::EncodeManifestEntry(m);
      if (mb.ok()) cs.blocks.push_back(std::move(mb.value));
    }
    if (auto st = ComputeIntegrityAndWrite(output_conversational_root, cs, manifests, integrities,
                                           all_indices, report.hbin_files_written);
        !st.ok()) {
      return core::Result<PipelineReport>::Error(st.code, st.message);
    }

    WrittenFileMeta cm{"CORE/database_manifest.hbin", "CORE", DbFileType::DbCore, {}, {}};
    for (const auto& m : manifests) {
      auto mb = HbinDatabaseCodec::EncodeManifestEntry(m);
      if (mb.ok()) cm.blocks.push_back(std::move(mb.value));
    }
    if (auto st = ComputeIntegrityAndWrite(output_conversational_root, cm, manifests, integrities,
                                           all_indices, report.hbin_files_written);
        !st.ok()) {
      return core::Result<PipelineReport>::Error(st.code, st.message);
    }

    // SYSTEM/integrity_registry.hbin + CORE/database_integrity.hbin written last
    WrittenFileMeta sr{"SYSTEM/integrity_registry.hbin", "SYSTEM", DbFileType::DbSystem, {}, {}};
    for (const auto& ie : integrities) {
      auto ib = HbinDatabaseCodec::EncodeIntegrityEntry(ie);
      if (ib.ok()) sr.blocks.push_back(std::move(ib.value));
    }
    if (auto st = ComputeIntegrityAndWrite(output_conversational_root, sr, manifests, integrities,
                                           all_indices, report.hbin_files_written);
        !st.ok()) {
      return core::Result<PipelineReport>::Error(st.code, st.message);
    }

    WrittenFileMeta ci{"CORE/database_integrity.hbin", "CORE", DbFileType::DbCore, {}, {}};
    for (const auto& ie : integrities) {
      auto ib = HbinDatabaseCodec::EncodeIntegrityEntry(ie);
      if (ib.ok()) ci.blocks.push_back(std::move(ib.value));
    }
    if (auto st = ComputeIntegrityAndWrite(output_conversational_root, ci, manifests, integrities,
                                           all_indices, report.hbin_files_written);
        !st.ok()) {
      return core::Result<PipelineReport>::Error(st.code, st.message);
    }
  }

  return core::Result<PipelineReport>::Ok(report);
}

core::Result<VocabValidationReport> DatasetPipeline::IncrementalImportVocabulary(
    const std::filesystem::path& source_root,
    const std::filesystem::path& conversational_root,
    const std::vector<database::LexicalRecord>& new_records,
    const std::string& tx_id) {
  if (!std::filesystem::exists(conversational_root / "CORE" / "database_integrity.hbin")) {
    return core::Result<VocabValidationReport>::Error(
        core::ErrorCode::NotFound, "Existing conversational database not initialized");
  }

  // Load provenance records from TRAINING_DATA/DATASET_PROVENANCE.hbin and/or source_root
  std::vector<database::ProvenanceRecord> provenance;
  {
    auto prov_blks = database::HbinDatabaseReader::ReadAllBlocks(
        conversational_root / "TRAINING_DATA" / "DATASET_PROVENANCE.hbin");
    if (prov_blks.ok()) {
      for (const auto& b : prov_blks.value) {
        auto dec = HbinDatabaseCodec::DecodeProvenance(b);
        if (dec.ok()) provenance.push_back(std::move(dec.value));
      }
    }
    if (provenance.empty() && !source_root.empty()) {
      auto src_imp = DatasetImporter::ImportSourceDirectory(source_root);
      if (src_imp.ok()) provenance = std::move(src_imp.value.provenance);
    }
  }

  // Create transaction WAL + snapshot backup BEFORE any mutations
  database::TransactionManager tx(conversational_root / "TRANSACTIONS" / "database.wal");
  if (auto st = tx.Begin(tx_id, "VOCABULARY"); !st.ok()) {
    return core::Result<VocabValidationReport>::Error(st.code, st.message);
  }

  const auto backup_dir = conversational_root / "BACKUP" / ("snapshot_" + tx_id);
  std::error_code ec;
  std::filesystem::remove_all(backup_dir, ec);
  std::filesystem::create_directories(backup_dir, ec);
  for (const char* sub : {"VOCABULARY", "INDEX", "CORE", "SYSTEM"}) {
    if (std::filesystem::exists(conversational_root / sub, ec)) {
      std::filesystem::copy(conversational_root / sub, backup_dir / sub,
                            std::filesystem::copy_options::recursive |
                                std::filesystem::copy_options::overwrite_existing,
                            ec);
      if (ec) {
        (void)tx.Rollback(tx_id);
        return core::Result<VocabValidationReport>::Error(
            core::ErrorCode::IoError, "Failed to create vocabulary backup snapshot");
      }
    }
  }

  auto restore_backup = [&]() {
    std::error_code rec_ec;
    for (const char* sub : {"VOCABULARY", "INDEX", "CORE", "SYSTEM"}) {
      if (std::filesystem::exists(backup_dir / sub, rec_ec)) {
        std::filesystem::remove_all(conversational_root / sub, rec_ec);
        std::filesystem::copy(backup_dir / sub, conversational_root / sub,
                              std::filesystem::copy_options::recursive |
                                  std::filesystem::copy_options::overwrite_existing,
                              rec_ec);
      }
    }
    (void)tx.Rollback(tx_id);
  };

  // Validate new records independently first so validation report reflects the batch accurately
  auto batch = new_records;
  auto batch_report = DatasetValidator::ValidateAndCleanVocabulary(batch, provenance);
  if (batch.empty()) {
    restore_backup();
    return core::Result<VocabValidationReport>::Error(
        core::ErrorCode::InvalidArgument,
        "Incremental vocabulary batch rejected: zero valid records");
  }

  // Load existing vocabulary from primary language files
  std::vector<database::LexicalRecord> combined;
  for (const char* lang_file :
       {"english_words.hbin", "hindi_words.hbin", "hinglish_words.hbin"}) {
    const auto fpath = conversational_root / "VOCABULARY" / lang_file;
    if (!std::filesystem::exists(fpath, ec)) continue;
    auto blocks = database::HbinDatabaseReader::ReadAllBlocks(fpath, 32U * 1024U * 1024U);
    if (!blocks.ok()) {
      restore_backup();
      return core::Result<VocabValidationReport>::Error(blocks.status.code,
                                                        blocks.status.message);
    }
    for (const auto& blk : blocks.value) {
      auto dec = HbinDatabaseCodec::DecodeLexical(blk);
      if (!dec.ok()) {
        restore_backup();
        return core::Result<VocabValidationReport>::Error(dec.status.code, dec.status.message);
      }
      combined.push_back(std::move(dec.value));
    }
  }

  const std::size_t existing_count = combined.size();
  for (auto& rec : batch) {
    combined.push_back(std::move(rec));
  }
  auto merged_report = DatasetValidator::ValidateAndCleanVocabulary(combined, provenance);
  batch_report.duplicates_removed += merged_report.duplicates_removed;

  // Load non-vocabulary existing indices, manifests, and integrities to preserve untouched domains
  std::vector<DbIndexEntry> preserved_indices;
  {
    auto idx_blks = database::HbinDatabaseReader::ReadAllBlocks(
        conversational_root / "INDEX" / "global_word_index.hbin", 32U * 1024U * 1024U);
    if (!idx_blks.ok()) {
      restore_backup();
      return core::Result<VocabValidationReport>::Error(idx_blks.status.code,
                                                        idx_blks.status.message);
    }
    for (const auto& blk : idx_blks.value) {
      auto dec = HbinDatabaseCodec::DecodeIndexEntry(blk);
      if (dec.ok() && dec.value.domain != "VOCABULARY") {
        preserved_indices.push_back(std::move(dec.value));
      }
    }
  }

  auto is_rebuilt_rel = [](const std::string& rel) {
    return rel.rfind("VOCABULARY/", 0) == 0 ||
           rel == "INDEX/global_word_index.hbin" ||
           rel == "INDEX/vocabulary_index.hbin" ||
           rel == "INDEX/vocabulary_lookup_index.hbin" ||
           rel == "SYSTEM/schema_version.hbin" ||
           rel == "SYSTEM/migration_registry.hbin" ||
           rel == "SYSTEM/database_health.hbin" ||
           rel == "SYSTEM/integrity_registry.hbin" ||
           rel == "CORE/database_version.hbin" ||
           rel == "CORE/database_schema.hbin" ||
           rel == "CORE/database_manifest.hbin" ||
           rel == "CORE/database_integrity.hbin";
  };

  std::vector<DbManifestEntry> manifests;
  {
    auto man_blks = database::HbinDatabaseReader::ReadAllBlocks(
        conversational_root / "CORE" / "database_manifest.hbin");
    if (man_blks.ok()) {
      for (const auto& blk : man_blks.value) {
        auto dec = HbinDatabaseCodec::DecodeManifestEntry(blk);
        if (dec.ok() && !is_rebuilt_rel(dec.value.relative_path)) {
          manifests.push_back(std::move(dec.value));
        }
      }
    }
  }

  std::vector<DbIntegrityEntry> integrities;
  {
    auto int_blks = database::HbinDatabaseReader::ReadAllBlocks(
        conversational_root / "CORE" / "database_integrity.hbin");
    if (!int_blks.ok()) {
      restore_backup();
      return core::Result<VocabValidationReport>::Error(int_blks.status.code,
                                                        int_blks.status.message);
    }
    for (const auto& blk : int_blks.value) {
      auto dec = HbinDatabaseCodec::DecodeIntegrityEntry(blk);
      if (dec.ok() && !is_rebuilt_rel(dec.value.relative_path)) {
        integrities.push_back(std::move(dec.value));
      }
    }
  }

  // Clear old VOCABULARY/*.hbin before regenerating cleanly
  for (const auto& entry : std::filesystem::directory_iterator(conversational_root / "VOCABULARY", ec)) {
    if (entry.path().extension() == ".hbin") {
      std::filesystem::remove(entry.path(), ec);
    }
  }

  std::vector<WrittenFileMeta> vocab_queue;
  AppendVocabularyFileQueue(combined, vocab_queue);

  std::vector<DbIndexEntry> all_indices = std::move(preserved_indices);
  std::uint32_t files_written_tmp = 0;
  for (const auto& wf : vocab_queue) {
    if (auto st = ComputeIntegrityAndWrite(conversational_root, wf, manifests, integrities,
                                           all_indices, files_written_tmp);
        !st.ok()) {
      restore_backup();
      return core::Result<VocabValidationReport>::Error(st.code, st.message);
    }
  }

  // Rewrite global_word_index.hbin, vocabulary_index.hbin, vocabulary_lookup_index.hbin
  auto write_idx_file = [&](const std::string& rel, auto pred) -> core::Status {
    WrittenFileMeta im{rel, "INDEX", DbFileType::DbIndex, {}, {}};
    for (const auto& ie : all_indices) {
      if (pred(ie)) {
        auto enc = HbinDatabaseCodec::EncodeIndexEntry(ie);
        if (enc.ok()) im.blocks.push_back(std::move(enc.value));
      }
    }
    return ComputeIntegrityAndWrite(conversational_root, im, manifests, integrities,
                                    all_indices, files_written_tmp);
  };
  if (auto st = write_idx_file("INDEX/global_word_index.hbin", [](const auto&) { return true; });
      !st.ok()) {
    restore_backup();
    return core::Result<VocabValidationReport>::Error(st.code, st.message);
  }
  if (auto st = write_idx_file("INDEX/vocabulary_index.hbin",
                               [](const auto& e) { return e.domain == "VOCABULARY"; });
      !st.ok()) {
    restore_backup();
    return core::Result<VocabValidationReport>::Error(st.code, st.message);
  }
  std::uint32_t lookup_keys = 0;
  auto lookup_meta = BuildVocabLookupIndexMeta(combined, lookup_keys);
  if (!lookup_meta.ok() ||
      !ComputeIntegrityAndWrite(conversational_root, lookup_meta.value, manifests, integrities,
                                all_indices, files_written_tmp)
           .ok()) {
    restore_backup();
    return core::Result<VocabValidationReport>::Error(core::ErrorCode::IoError,
                                                      "Failed writing vocabulary_lookup_index.hbin");
  }

  database::DbVersionInfo vinfo{};
  vinfo.db_id = "FRIDAY-CONVERSATIONAL-DB";
  vinfo.db_version = "1.0.0";
  vinfo.db_version_packed = (1U << 16U);
  vinfo.hbin_schema_major = hbin::kSchemaMajor;
  vinfo.hbin_schema_minor = hbin::kSchemaMinor;
  vinfo.total_files = static_cast<std::uint32_t>(integrities.size() + 1U);
  vinfo.total_records = static_cast<std::uint32_t>(all_indices.size());
  vinfo.created_date = "2026-12-12";
  auto vb = HbinDatabaseCodec::EncodeVersionInfo(vinfo);

  for (const auto& [rel, dom, ft] : std::vector<std::tuple<std::string, std::string, DbFileType>>{
           {"SYSTEM/schema_version.hbin", "SYSTEM", DbFileType::DbSystem},
           {"SYSTEM/migration_registry.hbin", "SYSTEM", DbFileType::DbSystem},
           {"SYSTEM/database_health.hbin", "SYSTEM", DbFileType::DbSystem},
           {"CORE/database_version.hbin", "CORE", DbFileType::DbCore}}) {
    WrittenFileMeta wm{rel, dom, ft, {}, {}};
    if (vb.ok()) wm.blocks.push_back(vb.value);
    if (auto st = ComputeIntegrityAndWrite(conversational_root, wm, manifests, integrities,
                                           all_indices, files_written_tmp);
        !st.ok()) {
      restore_backup();
      return core::Result<VocabValidationReport>::Error(st.code, st.message);
    }
  }

  for (const auto& [rel, dom] : std::vector<std::pair<std::string, std::string>>{
           {"CORE/database_schema.hbin", "CORE"},
           {"CORE/database_manifest.hbin", "CORE"}}) {
    WrittenFileMeta wm{rel, dom, DbFileType::DbCore, {}, {}};
    for (const auto& m : manifests) {
      auto mb = HbinDatabaseCodec::EncodeManifestEntry(m);
      if (mb.ok()) wm.blocks.push_back(std::move(mb.value));
    }
    if (auto st = ComputeIntegrityAndWrite(conversational_root, wm, manifests, integrities,
                                           all_indices, files_written_tmp);
        !st.ok()) {
      restore_backup();
      return core::Result<VocabValidationReport>::Error(st.code, st.message);
    }
  }

  {
    WrittenFileMeta sr{"SYSTEM/integrity_registry.hbin", "SYSTEM", DbFileType::DbSystem, {}, {}};
    for (const auto& ie : integrities) {
      auto ib = HbinDatabaseCodec::EncodeIntegrityEntry(ie);
      if (ib.ok()) sr.blocks.push_back(std::move(ib.value));
    }
    if (auto st = ComputeIntegrityAndWrite(conversational_root, sr, manifests, integrities,
                                           all_indices, files_written_tmp);
        !st.ok()) {
      restore_backup();
      return core::Result<VocabValidationReport>::Error(st.code, st.message);
    }

    WrittenFileMeta ci{"CORE/database_integrity.hbin", "CORE", DbFileType::DbCore, {}, {}};
    for (const auto& ie : integrities) {
      auto ib = HbinDatabaseCodec::EncodeIntegrityEntry(ie);
      if (ib.ok()) ci.blocks.push_back(std::move(ib.value));
    }
    if (auto st = ComputeIntegrityAndWrite(conversational_root, ci, manifests, integrities,
                                           all_indices, files_written_tmp);
        !st.ok()) {
      restore_backup();
      return core::Result<VocabValidationReport>::Error(st.code, st.message);
    }
  }

  (void)tx.Commit(tx_id);
  batch_report.accepted = static_cast<std::uint32_t>(combined.size() - existing_count);
  return core::Result<VocabValidationReport>::Ok(std::move(batch_report));
}

core::Result<VocabValidationReport> DatasetPipeline::ImportVocabularyBatch(
    const std::filesystem::path& jsonl_path,
    const std::filesystem::path& source_root,
    const std::filesystem::path& conversational_root,
    const std::string& tx_id) {
  auto parsed = DatasetImporter::ImportVocabularyJsonlFile(jsonl_path);
  if (!parsed.ok()) {
    return core::Result<VocabValidationReport>::Error(parsed.status.code, parsed.status.message);
  }
  return IncrementalImportVocabulary(source_root, conversational_root, parsed.value, tx_id);
}

core::Result<MorphologyValidationReport> DatasetPipeline::IncrementalImportMorphology(
    const std::filesystem::path& source_root,
    const std::filesystem::path& conversational_root,
    const std::vector<database::MorphologyRecord>& new_records,
    const std::string& tx_id) {
  if (!std::filesystem::exists(conversational_root / "CORE" / "database_integrity.hbin")) {
    return core::Result<MorphologyValidationReport>::Error(
        core::ErrorCode::NotFound, "Existing conversational database not initialized");
  }

  std::vector<database::ProvenanceRecord> provenance;
  {
    auto prov_blks = database::HbinDatabaseReader::ReadAllBlocks(
        conversational_root / "TRAINING_DATA" / "DATASET_PROVENANCE.hbin");
    if (prov_blks.ok()) {
      for (const auto& b : prov_blks.value) {
        auto dec = HbinDatabaseCodec::DecodeProvenance(b);
        if (dec.ok()) provenance.push_back(std::move(dec.value));
      }
    }
    if (provenance.empty() && !source_root.empty()) {
      auto src_imp = DatasetImporter::ImportSourceDirectory(source_root);
      if (src_imp.ok()) provenance = std::move(src_imp.value.provenance);
    }
  }

  // Load existing vocabulary for base_word_id / related_word_ids foreign-key validation
  std::error_code ec;
  std::vector<database::LexicalRecord> vocabulary;
  for (const char* lang_file :
       {"english_words.hbin", "hindi_words.hbin", "hinglish_words.hbin"}) {
    const auto fpath = conversational_root / "VOCABULARY" / lang_file;
    if (!std::filesystem::exists(fpath, ec)) continue;
    auto blocks = database::HbinDatabaseReader::ReadAllBlocks(fpath, 32U * 1024U * 1024U);
    if (blocks.ok()) {
      for (const auto& blk : blocks.value) {
        auto dec = HbinDatabaseCodec::DecodeLexical(blk);
        if (dec.ok()) vocabulary.push_back(std::move(dec.value));
      }
    }
  }

  // Create transaction WAL + snapshot backup BEFORE any mutations
  database::TransactionManager tx(conversational_root / "TRANSACTIONS" / "database.wal");
  if (auto st = tx.Begin(tx_id, "MORPHOLOGY"); !st.ok()) {
    return core::Result<MorphologyValidationReport>::Error(st.code, st.message);
  }

  const auto backup_dir = conversational_root / "BACKUP" / ("snapshot_" + tx_id);
  std::filesystem::remove_all(backup_dir, ec);
  std::filesystem::create_directories(backup_dir, ec);
  for (const char* sub : {"MORPHOLOGY", "INDEX", "CORE", "SYSTEM"}) {
    if (std::filesystem::exists(conversational_root / sub, ec)) {
      std::filesystem::copy(conversational_root / sub, backup_dir / sub,
                            std::filesystem::copy_options::recursive |
                                std::filesystem::copy_options::overwrite_existing,
                            ec);
      if (ec) {
        (void)tx.Rollback(tx_id);
        return core::Result<MorphologyValidationReport>::Error(
            core::ErrorCode::IoError, "Failed to create morphology backup snapshot");
      }
    }
  }

  auto restore_backup = [&]() {
    std::error_code rec_ec;
    for (const char* sub : {"MORPHOLOGY", "INDEX", "CORE", "SYSTEM"}) {
      if (std::filesystem::exists(backup_dir / sub, rec_ec)) {
        std::filesystem::remove_all(conversational_root / sub, rec_ec);
        std::filesystem::copy(backup_dir / sub, conversational_root / sub,
                              std::filesystem::copy_options::recursive |
                                  std::filesystem::copy_options::overwrite_existing,
                              rec_ec);
      }
    }
    (void)tx.Rollback(tx_id);
  };

  // Validate incoming batch independently
  auto batch = new_records;
  auto batch_report = DatasetValidator::ValidateAndCleanMorphology(batch, vocabulary, provenance);
  if (batch.empty()) {
    restore_backup();
    return core::Result<MorphologyValidationReport>::Error(
        core::ErrorCode::InvalidArgument,
        "Incremental morphology batch rejected: zero valid records");
  }

  // Load existing morphology records from all 9 MORPHOLOGY/*.hbin category files
  std::vector<database::MorphologyRecord> combined;
  for (const char* morph_file : {
           "roots.hbin", "prefixes.hbin", "suffixes.hbin", "inflections.hbin",
           "derivations.hbin", "compounds.hbin", "word_formation.hbin",
           "conjugations.hbin", "declensions.hbin"}) {
    const auto fpath = conversational_root / "MORPHOLOGY" / morph_file;
    if (!std::filesystem::exists(fpath, ec)) continue;
    auto blocks = database::HbinDatabaseReader::ReadAllBlocks(fpath, 32U * 1024U * 1024U);
    if (!blocks.ok()) {
      restore_backup();
      return core::Result<MorphologyValidationReport>::Error(blocks.status.code,
                                                             blocks.status.message);
    }
    for (const auto& blk : blocks.value) {
      auto dec = HbinDatabaseCodec::DecodeMorphology(blk);
      if (!dec.ok()) {
        restore_backup();
        return core::Result<MorphologyValidationReport>::Error(dec.status.code,
                                                               dec.status.message);
      }
      combined.push_back(std::move(dec.value));
    }
  }

  const std::size_t existing_count = combined.size();
  for (auto& rec : batch) {
    combined.push_back(std::move(rec));
  }
  auto merged_report =
      DatasetValidator::ValidateAndCleanMorphology(combined, vocabulary, provenance);
  batch_report.duplicates_removed += merged_report.duplicates_removed;
  batch_report.circular_references += merged_report.circular_references;
  batch_report.broken_references += merged_report.broken_references;
  (void)existing_count;

  // Load non-morphology existing indices, manifests, and integrities
  std::vector<DbIndexEntry> preserved_indices;
  {
    auto idx_blks = database::HbinDatabaseReader::ReadAllBlocks(
        conversational_root / "INDEX" / "global_word_index.hbin", 32U * 1024U * 1024U);
    if (!idx_blks.ok()) {
      restore_backup();
      return core::Result<MorphologyValidationReport>::Error(idx_blks.status.code,
                                                             idx_blks.status.message);
    }
    for (const auto& blk : idx_blks.value) {
      auto dec = HbinDatabaseCodec::DecodeIndexEntry(blk);
      if (dec.ok() && dec.value.domain != "MORPHOLOGY") {
        preserved_indices.push_back(std::move(dec.value));
      }
    }
  }

  auto is_rebuilt_rel = [](const std::string& rel) {
    return rel.rfind("MORPHOLOGY/", 0) == 0 ||
           rel == "INDEX/global_word_index.hbin" ||
           rel == "INDEX/morphology_index.hbin" ||
           rel == "INDEX/morphology_lookup_index.hbin" ||
           rel == "SYSTEM/schema_version.hbin" ||
           rel == "SYSTEM/migration_registry.hbin" ||
           rel == "SYSTEM/database_health.hbin" ||
           rel == "SYSTEM/integrity_registry.hbin" ||
           rel == "CORE/database_version.hbin" ||
           rel == "CORE/database_schema.hbin" ||
           rel == "CORE/database_manifest.hbin" ||
           rel == "CORE/database_integrity.hbin";
  };

  std::vector<DbManifestEntry> manifests;
  {
    auto man_blks = database::HbinDatabaseReader::ReadAllBlocks(
        conversational_root / "CORE" / "database_manifest.hbin");
    if (man_blks.ok()) {
      for (const auto& blk : man_blks.value) {
        auto dec = HbinDatabaseCodec::DecodeManifestEntry(blk);
        if (dec.ok() && !is_rebuilt_rel(dec.value.relative_path)) {
          manifests.push_back(std::move(dec.value));
        }
      }
    }
  }

  std::vector<DbIntegrityEntry> integrities;
  {
    auto int_blks = database::HbinDatabaseReader::ReadAllBlocks(
        conversational_root / "CORE" / "database_integrity.hbin");
    if (!int_blks.ok()) {
      restore_backup();
      return core::Result<MorphologyValidationReport>::Error(int_blks.status.code,
                                                             int_blks.status.message);
    }
    for (const auto& blk : int_blks.value) {
      auto dec = HbinDatabaseCodec::DecodeIntegrityEntry(blk);
      if (dec.ok() && !is_rebuilt_rel(dec.value.relative_path)) {
        integrities.push_back(std::move(dec.value));
      }
    }
  }

  for (const auto& entry :
       std::filesystem::directory_iterator(conversational_root / "MORPHOLOGY", ec)) {
    if (entry.path().extension() == ".hbin") {
      std::filesystem::remove(entry.path(), ec);
    }
  }

  std::vector<WrittenFileMeta> morph_queue;
  AppendMorphologyFileQueue(combined, morph_queue);

  std::vector<DbIndexEntry> all_indices = std::move(preserved_indices);
  std::uint32_t files_written_tmp = 0;
  for (const auto& wf : morph_queue) {
    if (auto st = ComputeIntegrityAndWrite(conversational_root, wf, manifests, integrities,
                                           all_indices, files_written_tmp);
        !st.ok()) {
      restore_backup();
      return core::Result<MorphologyValidationReport>::Error(st.code, st.message);
    }
  }

  auto write_idx_file = [&](const std::string& rel, auto pred) -> core::Status {
    WrittenFileMeta im{rel, "INDEX", DbFileType::DbIndex, {}, {}};
    for (const auto& ie : all_indices) {
      if (pred(ie)) {
        auto enc = HbinDatabaseCodec::EncodeIndexEntry(ie);
        if (enc.ok()) im.blocks.push_back(std::move(enc.value));
      }
    }
    return ComputeIntegrityAndWrite(conversational_root, im, manifests, integrities,
                                    all_indices, files_written_tmp);
  };
  if (auto st = write_idx_file("INDEX/global_word_index.hbin", [](const auto&) { return true; });
      !st.ok()) {
    restore_backup();
    return core::Result<MorphologyValidationReport>::Error(st.code, st.message);
  }
  if (auto st = write_idx_file("INDEX/morphology_index.hbin",
                               [](const auto& e) { return e.domain == "MORPHOLOGY"; });
      !st.ok()) {
    restore_backup();
    return core::Result<MorphologyValidationReport>::Error(st.code, st.message);
  }
  std::uint32_t lookup_keys = 0;
  auto lookup_meta = BuildMorphologyLookupIndexMeta(combined, lookup_keys);
  if (!lookup_meta.ok() ||
      !ComputeIntegrityAndWrite(conversational_root, lookup_meta.value, manifests, integrities,
                                all_indices, files_written_tmp)
           .ok()) {
    restore_backup();
    return core::Result<MorphologyValidationReport>::Error(
        core::ErrorCode::IoError, "Failed writing morphology_lookup_index.hbin");
  }

  database::DbVersionInfo vinfo{};
  vinfo.db_id = "FRIDAY-CONVERSATIONAL-DB";
  vinfo.db_version = "1.0.0";
  vinfo.db_version_packed = (1U << 16U);
  vinfo.hbin_schema_major = hbin::kSchemaMajor;
  vinfo.hbin_schema_minor = hbin::kSchemaMinor;
  vinfo.total_files = static_cast<std::uint32_t>(integrities.size() + 1U);
  vinfo.total_records = static_cast<std::uint32_t>(all_indices.size());
  vinfo.created_date = "2026-12-12";
  auto vb = HbinDatabaseCodec::EncodeVersionInfo(vinfo);

  for (const auto& [rel, dom, ft] : std::vector<std::tuple<std::string, std::string, DbFileType>>{
           {"SYSTEM/schema_version.hbin", "SYSTEM", DbFileType::DbSystem},
           {"SYSTEM/migration_registry.hbin", "SYSTEM", DbFileType::DbSystem},
           {"SYSTEM/database_health.hbin", "SYSTEM", DbFileType::DbSystem},
           {"CORE/database_version.hbin", "CORE", DbFileType::DbCore}}) {
    WrittenFileMeta wm{rel, dom, ft, {}, {}};
    if (vb.ok()) wm.blocks.push_back(vb.value);
    if (auto st = ComputeIntegrityAndWrite(conversational_root, wm, manifests, integrities,
                                           all_indices, files_written_tmp);
        !st.ok()) {
      restore_backup();
      return core::Result<MorphologyValidationReport>::Error(st.code, st.message);
    }
  }

  for (const auto& [rel, dom] : std::vector<std::pair<std::string, std::string>>{
           {"CORE/database_schema.hbin", "CORE"},
           {"CORE/database_manifest.hbin", "CORE"}}) {
    WrittenFileMeta wm{rel, dom, DbFileType::DbCore, {}, {}};
    for (const auto& m : manifests) {
      auto mb = HbinDatabaseCodec::EncodeManifestEntry(m);
      if (mb.ok()) wm.blocks.push_back(std::move(mb.value));
    }
    if (auto st = ComputeIntegrityAndWrite(conversational_root, wm, manifests, integrities,
                                           all_indices, files_written_tmp);
        !st.ok()) {
      restore_backup();
      return core::Result<MorphologyValidationReport>::Error(st.code, st.message);
    }
  }

  {
    WrittenFileMeta sr{"SYSTEM/integrity_registry.hbin", "SYSTEM", DbFileType::DbSystem, {}, {}};
    for (const auto& ie : integrities) {
      auto ib = HbinDatabaseCodec::EncodeIntegrityEntry(ie);
      if (ib.ok()) sr.blocks.push_back(std::move(ib.value));
    }
    if (auto st = ComputeIntegrityAndWrite(conversational_root, sr, manifests, integrities,
                                           all_indices, files_written_tmp);
        !st.ok()) {
      restore_backup();
      return core::Result<MorphologyValidationReport>::Error(st.code, st.message);
    }

    WrittenFileMeta ci{"CORE/database_integrity.hbin", "CORE", DbFileType::DbCore, {}, {}};
    for (const auto& ie : integrities) {
      auto ib = HbinDatabaseCodec::EncodeIntegrityEntry(ie);
      if (ib.ok()) ci.blocks.push_back(std::move(ib.value));
    }
    if (auto st = ComputeIntegrityAndWrite(conversational_root, ci, manifests, integrities,
                                           all_indices, files_written_tmp);
        !st.ok()) {
      restore_backup();
      return core::Result<MorphologyValidationReport>::Error(st.code, st.message);
    }
  }

  (void)tx.Commit(tx_id);
  batch_report.accepted = static_cast<std::uint32_t>(combined.size() - existing_count);
  return core::Result<MorphologyValidationReport>::Ok(std::move(batch_report));
}

core::Result<MorphologyValidationReport> DatasetPipeline::ImportMorphologyBatch(
    const std::filesystem::path& jsonl_path,
    const std::filesystem::path& source_root,
    const std::filesystem::path& conversational_root,
    const std::string& tx_id) {
  auto parsed = DatasetImporter::ImportMorphologyJsonlFile(jsonl_path);
  if (!parsed.ok()) {
    return core::Result<MorphologyValidationReport>::Error(
        parsed.status.code, parsed.status.message);
  }
  return IncrementalImportMorphology(source_root, conversational_root, parsed.value, tx_id);
}

core::Result<GrammarValidationReport> DatasetPipeline::IncrementalImportGrammar(
    const std::filesystem::path& source_root,
    const std::filesystem::path& conversational_root,
    const std::vector<database::GrammarRecord>& new_rules,
    const std::vector<database::SentencePatternRecord>& new_patterns,
    const std::string& tx_id) {
  if (!std::filesystem::exists(conversational_root / "CORE" / "database_integrity.hbin")) {
    return core::Result<GrammarValidationReport>::Error(
        core::ErrorCode::NotFound, "Existing conversational database not initialized");
  }

  std::vector<database::ProvenanceRecord> provenance;
  {
    auto prov_blks = database::HbinDatabaseReader::ReadAllBlocks(
        conversational_root / "TRAINING_DATA" / "DATASET_PROVENANCE.hbin");
    if (prov_blks.ok()) {
      for (const auto& b : prov_blks.value) {
        auto dec = HbinDatabaseCodec::DecodeProvenance(b);
        if (dec.ok()) provenance.push_back(std::move(dec.value));
      }
    }
    if (provenance.empty() && !source_root.empty()) {
      auto src_imp = DatasetImporter::ImportSourceDirectory(source_root);
      if (src_imp.ok()) provenance = std::move(src_imp.value.provenance);
    }
  }

  // Load existing vocabulary & morphology for foreign-key validation
  std::error_code ec;
  std::vector<database::LexicalRecord> vocabulary;
  for (const char* lang_file :
       {"english_words.hbin", "hindi_words.hbin", "hinglish_words.hbin"}) {
    const auto fpath = conversational_root / "VOCABULARY" / lang_file;
    if (!std::filesystem::exists(fpath, ec)) continue;
    auto blocks = database::HbinDatabaseReader::ReadAllBlocks(fpath, 32U * 1024U * 1024U);
    if (blocks.ok()) {
      for (const auto& blk : blocks.value) {
        auto dec = HbinDatabaseCodec::DecodeLexical(blk);
        if (dec.ok()) vocabulary.push_back(std::move(dec.value));
      }
    }
  }

  std::vector<database::MorphologyRecord> morphology;
  for (const char* morph_file : {
           "roots.hbin", "prefixes.hbin", "suffixes.hbin", "inflections.hbin",
           "derivations.hbin", "compounds.hbin", "word_formation.hbin",
           "conjugations.hbin", "declensions.hbin"}) {
    const auto fpath = conversational_root / "MORPHOLOGY" / morph_file;
    if (!std::filesystem::exists(fpath, ec)) continue;
    auto blocks = database::HbinDatabaseReader::ReadAllBlocks(fpath, 32U * 1024U * 1024U);
    if (blocks.ok()) {
      for (const auto& blk : blocks.value) {
        auto dec = HbinDatabaseCodec::DecodeMorphology(blk);
        if (dec.ok()) morphology.push_back(std::move(dec.value));
      }
    }
  }

  // Begin WAL transaction & snapshot backup BEFORE any mutations
  database::TransactionManager tx(conversational_root / "TRANSACTIONS" / "database.wal");
  if (auto st = tx.Begin(tx_id, "GRAMMAR"); !st.ok()) {
    return core::Result<GrammarValidationReport>::Error(st.code, st.message);
  }

  const auto backup_dir = conversational_root / "BACKUP" / ("snapshot_" + tx_id);
  std::filesystem::remove_all(backup_dir, ec);
  std::filesystem::create_directories(backup_dir, ec);
  for (const char* sub : {"GRAMMAR", "SENTENCE", "INDEX", "CORE", "SYSTEM"}) {
    if (std::filesystem::exists(conversational_root / sub, ec)) {
      std::filesystem::copy(conversational_root / sub, backup_dir / sub,
                            std::filesystem::copy_options::recursive |
                                std::filesystem::copy_options::overwrite_existing,
                            ec);
      if (ec) {
        (void)tx.Rollback(tx_id);
        return core::Result<GrammarValidationReport>::Error(
            core::ErrorCode::IoError, "Failed to create grammar backup snapshot");
      }
    }
  }

  auto restore_backup = [&]() {
    std::error_code rec_ec;
    for (const char* sub : {"GRAMMAR", "SENTENCE", "INDEX", "CORE", "SYSTEM"}) {
      if (std::filesystem::exists(backup_dir / sub, rec_ec)) {
        std::filesystem::remove_all(conversational_root / sub, rec_ec);
        std::filesystem::copy(backup_dir / sub, conversational_root / sub,
                              std::filesystem::copy_options::recursive |
                                  std::filesystem::copy_options::overwrite_existing,
                              rec_ec);
      }
    }
    (void)tx.Rollback(tx_id);
  };

  // Validate incoming rules & patterns independently first
  auto rule_batch = new_rules;
  auto pat_batch = new_patterns;
  GrammarValidationReport batch_report{};
  if (!rule_batch.empty()) {
    batch_report = DatasetValidator::ValidateAndCleanGrammar(
        rule_batch, vocabulary, morphology, provenance);
  }
  if (!pat_batch.empty()) {
    // Pass combined existing+new rules or rule_batch for checking related_grammar_ids later;
    // first check fields/utf8/schema/provenance on pat_batch
  }
  if (rule_batch.empty() && pat_batch.empty()) {
    restore_backup();
    return core::Result<GrammarValidationReport>::Error(
        core::ErrorCode::InvalidArgument,
        "Incremental grammar batch rejected: zero valid records");
  }

  // Load existing GRAMMAR/*.hbin rules
  std::vector<database::GrammarRecord> combined_rules;
  for (const auto& entry :
       std::filesystem::directory_iterator(conversational_root / "GRAMMAR", ec)) {
    if (entry.path().extension() != ".hbin") continue;
    auto blocks = database::HbinDatabaseReader::ReadAllBlocks(entry.path(), 32U * 1024U * 1024U);
    if (!blocks.ok()) {
      restore_backup();
      return core::Result<GrammarValidationReport>::Error(blocks.status.code,
                                                          blocks.status.message);
    }
    for (const auto& blk : blocks.value) {
      auto dec = HbinDatabaseCodec::DecodeGrammar(blk);
      if (!dec.ok()) {
        restore_backup();
        return core::Result<GrammarValidationReport>::Error(dec.status.code, dec.status.message);
      }
      combined_rules.push_back(std::move(dec.value));
    }
  }
  const std::size_t existing_rule_count = combined_rules.size();
  for (auto& r : rule_batch) combined_rules.push_back(std::move(r));
  auto merged_rule_report = DatasetValidator::ValidateAndCleanGrammar(
      combined_rules, vocabulary, morphology, provenance);
  batch_report.duplicates_removed += merged_rule_report.duplicates_removed;
  batch_report.conflicting_rules += merged_rule_report.conflicting_rules;
  batch_report.broken_references += merged_rule_report.broken_references;
  batch_report.circular_references += merged_rule_report.circular_references;

  // Load existing SENTENCE/sentence_patterns.hbin
  std::vector<database::SentencePatternRecord> combined_patterns;
  {
    const auto sp_path = conversational_root / "SENTENCE" / "sentence_patterns.hbin";
    if (std::filesystem::exists(sp_path, ec)) {
      auto blocks = database::HbinDatabaseReader::ReadAllBlocks(sp_path, 32U * 1024U * 1024U);
      if (!blocks.ok()) {
        restore_backup();
        return core::Result<GrammarValidationReport>::Error(blocks.status.code,
                                                            blocks.status.message);
      }
      for (const auto& blk : blocks.value) {
        auto dec = HbinDatabaseCodec::DecodeSentencePattern(blk);
        if (!dec.ok()) {
          restore_backup();
          return core::Result<GrammarValidationReport>::Error(dec.status.code,
                                                              dec.status.message);
        }
        combined_patterns.push_back(std::move(dec.value));
      }
    }
  }
  const std::size_t existing_pat_count = combined_patterns.size();
  if (!pat_batch.empty()) {
    auto pat_report = DatasetValidator::ValidateAndCleanSentencePatterns(
        pat_batch, combined_rules, provenance);
    batch_report.total_input += pat_report.total_input;
    batch_report.rejected += pat_report.rejected;
    batch_report.duplicates_removed += pat_report.duplicates_removed;
    batch_report.broken_references += pat_report.broken_references;
    batch_report.rejected_records.insert(batch_report.rejected_records.end(),
                                         pat_report.rejected_records.begin(),
                                         pat_report.rejected_records.end());
    if (pat_batch.empty() && new_rules.empty()) {
      restore_backup();
      return core::Result<GrammarValidationReport>::Error(
          core::ErrorCode::InvalidArgument,
          "Incremental sentence pattern batch rejected: zero valid patterns");
    }
    for (auto& p : pat_batch) combined_patterns.push_back(std::move(p));
    auto merged_pat_report = DatasetValidator::ValidateAndCleanSentencePatterns(
        combined_patterns, combined_rules, provenance);
    batch_report.duplicates_removed += merged_pat_report.duplicates_removed;
  }

  // Load preserved indices, manifests, and integrities for untouched domains
  const bool rebuild_sentence = !pat_batch.empty();
  std::vector<DbIndexEntry> preserved_indices;
  {
    auto idx_blks = database::HbinDatabaseReader::ReadAllBlocks(
        conversational_root / "INDEX" / "global_word_index.hbin", 32U * 1024U * 1024U);
    if (!idx_blks.ok()) {
      restore_backup();
      return core::Result<GrammarValidationReport>::Error(idx_blks.status.code,
                                                          idx_blks.status.message);
    }
    for (const auto& blk : idx_blks.value) {
      auto dec = HbinDatabaseCodec::DecodeIndexEntry(blk);
      if (dec.ok() && dec.value.domain != "GRAMMAR" &&
          (!rebuild_sentence || dec.value.domain != "SENTENCE")) {
        preserved_indices.push_back(std::move(dec.value));
      }
    }
  }

  auto is_rebuilt_rel = [&](const std::string& rel) {
    return rel.rfind("GRAMMAR/", 0) == 0 ||
           (rebuild_sentence && rel.rfind("SENTENCE/", 0) == 0) ||
           rel == "INDEX/global_word_index.hbin" ||
           rel == "INDEX/grammar_index.hbin" ||
           rel == "INDEX/grammar_lookup_index.hbin" ||
           rel == "SYSTEM/schema_version.hbin" ||
           rel == "SYSTEM/migration_registry.hbin" ||
           rel == "SYSTEM/database_health.hbin" ||
           rel == "SYSTEM/integrity_registry.hbin" ||
           rel == "CORE/database_version.hbin" ||
           rel == "CORE/database_schema.hbin" ||
           rel == "CORE/database_manifest.hbin" ||
           rel == "CORE/database_integrity.hbin";
  };

  std::vector<DbManifestEntry> manifests;
  {
    auto man_blks = database::HbinDatabaseReader::ReadAllBlocks(
        conversational_root / "CORE" / "database_manifest.hbin");
    if (man_blks.ok()) {
      for (const auto& blk : man_blks.value) {
        auto dec = HbinDatabaseCodec::DecodeManifestEntry(blk);
        if (dec.ok() && !is_rebuilt_rel(dec.value.relative_path)) {
          manifests.push_back(std::move(dec.value));
        }
      }
    }
  }

  std::vector<DbIntegrityEntry> integrities;
  {
    auto int_blks = database::HbinDatabaseReader::ReadAllBlocks(
        conversational_root / "CORE" / "database_integrity.hbin");
    if (!int_blks.ok()) {
      restore_backup();
      return core::Result<GrammarValidationReport>::Error(int_blks.status.code,
                                                          int_blks.status.message);
    }
    for (const auto& blk : int_blks.value) {
      auto dec = HbinDatabaseCodec::DecodeIntegrityEntry(blk);
      if (dec.ok() && !is_rebuilt_rel(dec.value.relative_path)) {
        integrities.push_back(std::move(dec.value));
      }
    }
  }

  for (const auto& entry :
       std::filesystem::directory_iterator(conversational_root / "GRAMMAR", ec)) {
    if (entry.path().extension() == ".hbin") std::filesystem::remove(entry.path(), ec);
  }
  if (rebuild_sentence) {
    for (const auto& entry :
         std::filesystem::directory_iterator(conversational_root / "SENTENCE", ec)) {
      if (entry.path().extension() == ".hbin") std::filesystem::remove(entry.path(), ec);
    }
  }

  std::vector<WrittenFileMeta> grammar_queue;
  AppendGrammarFileQueue(combined_rules, grammar_queue);
  if (rebuild_sentence) {
    AppendSentencePatternFileQueue(combined_patterns, grammar_queue);
  }

  std::vector<DbIndexEntry> all_indices = std::move(preserved_indices);
  std::uint32_t files_written_tmp = 0;
  for (const auto& wf : grammar_queue) {
    if (auto st = ComputeIntegrityAndWrite(conversational_root, wf, manifests, integrities,
                                           all_indices, files_written_tmp);
        !st.ok()) {
      restore_backup();
      return core::Result<GrammarValidationReport>::Error(st.code, st.message);
    }
  }

  auto write_idx_file = [&](const std::string& rel, auto pred) -> core::Status {
    WrittenFileMeta im{rel, "INDEX", DbFileType::DbIndex, {}, {}};
    for (const auto& ie : all_indices) {
      if (pred(ie)) {
        auto enc = HbinDatabaseCodec::EncodeIndexEntry(ie);
        if (enc.ok()) im.blocks.push_back(std::move(enc.value));
      }
    }
    return ComputeIntegrityAndWrite(conversational_root, im, manifests, integrities,
                                    all_indices, files_written_tmp);
  };
  if (auto st = write_idx_file("INDEX/global_word_index.hbin", [](const auto&) { return true; });
      !st.ok()) {
    restore_backup();
    return core::Result<GrammarValidationReport>::Error(st.code, st.message);
  }
  if (auto st = write_idx_file("INDEX/grammar_index.hbin",
                               [](const auto& e) { return e.domain == "GRAMMAR"; });
      !st.ok()) {
    restore_backup();
    return core::Result<GrammarValidationReport>::Error(st.code, st.message);
  }
  std::uint32_t lookup_keys = 0;
  auto lookup_meta = BuildGrammarLookupIndexMeta(combined_rules, combined_patterns, lookup_keys);
  if (!lookup_meta.ok() ||
      !ComputeIntegrityAndWrite(conversational_root, lookup_meta.value, manifests, integrities,
                                all_indices, files_written_tmp)
           .ok()) {
    restore_backup();
    return core::Result<GrammarValidationReport>::Error(
        core::ErrorCode::IoError, "Failed writing grammar_lookup_index.hbin");
  }

  database::DbVersionInfo vinfo{};
  vinfo.db_id = "FRIDAY-CONVERSATIONAL-DB";
  vinfo.db_version = "1.0.0";
  vinfo.db_version_packed = (1U << 16U);
  vinfo.hbin_schema_major = hbin::kSchemaMajor;
  vinfo.hbin_schema_minor = hbin::kSchemaMinor;
  vinfo.total_files = static_cast<std::uint32_t>(integrities.size() + 1U);
  vinfo.total_records = static_cast<std::uint32_t>(all_indices.size());
  vinfo.created_date = "2026-12-12";
  auto vb = HbinDatabaseCodec::EncodeVersionInfo(vinfo);

  for (const auto& [rel, dom, ft] : std::vector<std::tuple<std::string, std::string, DbFileType>>{
           {"SYSTEM/schema_version.hbin", "SYSTEM", DbFileType::DbSystem},
           {"SYSTEM/migration_registry.hbin", "SYSTEM", DbFileType::DbSystem},
           {"SYSTEM/database_health.hbin", "SYSTEM", DbFileType::DbSystem},
           {"CORE/database_version.hbin", "CORE", DbFileType::DbCore}}) {
    WrittenFileMeta wm{rel, dom, ft, {}, {}};
    if (vb.ok()) wm.blocks.push_back(vb.value);
    if (auto st = ComputeIntegrityAndWrite(conversational_root, wm, manifests, integrities,
                                           all_indices, files_written_tmp);
        !st.ok()) {
      restore_backup();
      return core::Result<GrammarValidationReport>::Error(st.code, st.message);
    }
  }

  for (const auto& [rel, dom] : std::vector<std::pair<std::string, std::string>>{
           {"CORE/database_schema.hbin", "CORE"},
           {"CORE/database_manifest.hbin", "CORE"}}) {
    WrittenFileMeta wm{rel, dom, DbFileType::DbCore, {}, {}};
    for (const auto& m : manifests) {
      auto mb = HbinDatabaseCodec::EncodeManifestEntry(m);
      if (mb.ok()) wm.blocks.push_back(std::move(mb.value));
    }
    if (auto st = ComputeIntegrityAndWrite(conversational_root, wm, manifests, integrities,
                                           all_indices, files_written_tmp);
        !st.ok()) {
      restore_backup();
      return core::Result<GrammarValidationReport>::Error(st.code, st.message);
    }
  }

  {
    WrittenFileMeta sr{"SYSTEM/integrity_registry.hbin", "SYSTEM", DbFileType::DbSystem, {}, {}};
    for (const auto& ie : integrities) {
      auto ib = HbinDatabaseCodec::EncodeIntegrityEntry(ie);
      if (ib.ok()) sr.blocks.push_back(std::move(ib.value));
    }
    if (auto st = ComputeIntegrityAndWrite(conversational_root, sr, manifests, integrities,
                                           all_indices, files_written_tmp);
        !st.ok()) {
      restore_backup();
      return core::Result<GrammarValidationReport>::Error(st.code, st.message);
    }

    WrittenFileMeta ci{"CORE/database_integrity.hbin", "CORE", DbFileType::DbCore, {}, {}};
    for (const auto& ie : integrities) {
      auto ib = HbinDatabaseCodec::EncodeIntegrityEntry(ie);
      if (ib.ok()) ci.blocks.push_back(std::move(ib.value));
    }
    if (auto st = ComputeIntegrityAndWrite(conversational_root, ci, manifests, integrities,
                                           all_indices, files_written_tmp);
        !st.ok()) {
      restore_backup();
      return core::Result<GrammarValidationReport>::Error(st.code, st.message);
    }
  }

  (void)tx.Commit(tx_id);
  const std::size_t added_rules =
      combined_rules.size() > existing_rule_count ? combined_rules.size() - existing_rule_count : 0U;
  const std::size_t added_pats =
      combined_patterns.size() > existing_pat_count ? combined_patterns.size() - existing_pat_count : 0U;
  batch_report.accepted = static_cast<std::uint32_t>(added_rules + added_pats);
  return core::Result<GrammarValidationReport>::Ok(std::move(batch_report));
}

core::Result<GrammarValidationReport> DatasetPipeline::ImportGrammarBatch(
    const std::filesystem::path& jsonl_path,
    const std::filesystem::path& source_root,
    const std::filesystem::path& conversational_root,
    const std::string& tx_id) {
  auto parsed = DatasetImporter::ImportGrammarJsonlFile(jsonl_path);
  if (!parsed.ok()) {
    return core::Result<GrammarValidationReport>::Error(
        parsed.status.code, parsed.status.message);
  }
  return IncrementalImportGrammar(source_root, conversational_root, parsed.value, {}, tx_id);
}

}  // namespace friday::dataset_pipeline
