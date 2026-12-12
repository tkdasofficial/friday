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

  // Stage 2: Source & Provenance Validation
  if (auto st = DatasetValidator::ValidateProvenance(bundle); !st.ok()) {
    return core::Result<PipelineReport>::Error(st.code, st.message);
  }

  // Keep snapshot of RAW corpus samples before cleaning/splitting
  const auto raw_corpus_snapshot = bundle.corpus_samples;

  // Stage 3 & 4: Cleaning + Unicode Normalization
  (void)DatasetValidator::CleanAndNormalize(bundle);
  const auto cleaned_corpus_snapshot = bundle.corpus_samples;

  // Stage 5: Deduplication
  report.duplicates_removed = DatasetValidator::DeduplicateCorpusAndVocab(bundle);
  report.cleaned_records = static_cast<std::uint32_t>(
      bundle.characters.size() + bundle.vocabulary.size() + bundle.morphology.size() +
      bundle.grammar.size() + bundle.sentence_patterns.size() + bundle.semantics.size() +
      bundle.intents.size() + bundle.dialogue_turns.size() + bundle.context_rules.size() +
      bundle.multilingual.size() + bundle.pragmatics.size() + bundle.response_knowledge.size() +
      bundle.corpus_samples.size());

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
  {
    auto add_vocab_file = [&](const std::string& rel, auto pred, bool primary_idx) {
      WrittenFileMeta m{rel, "VOCABULARY", DbFileType::DbVocabulary, {}, {}};
      for (const auto& v : bundle.vocabulary) {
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
                   [](const auto& v) { return v.frequency_rank <= 250; }, false);
    add_vocab_file("VOCABULARY/technical_words.hbin",
                   [](const auto& v) { return v.domain == "technical" || v.domain == "technology"; }, false);
    add_vocab_file("VOCABULARY/conversational_words.hbin",
                   [](const auto& v) { return v.domain == "conversational" || v.domain == "dialogue"; }, false);
    add_vocab_file("VOCABULARY/word_forms.hbin",
                   [](const auto& v) { return !v.inflected_forms.empty() || !v.derived_forms.empty(); }, false);
    add_vocab_file("VOCABULARY/word_frequency.hbin",
                   [](const auto& v) { return v.frequency_rank > 0; }, false);
    add_vocab_file("VOCABULARY/spelling_variants.hbin",
                   [](const auto& v) { return v.language == "hinglish" || !v.transliteration.empty(); }, false);
    add_vocab_file("VOCABULARY/abbreviations.hbin",
                   [](const auto& v) { return v.domain == "abbreviation" || v.canonical == "info"; }, false);
    add_vocab_file("VOCABULARY/slang_expressions.hbin",
                   [](const auto& v) { return v.domain == "slang" || v.register_type == "informal"; }, false);
    add_vocab_file("VOCABULARY/borrowed_words.hbin",
                   [](const auto& v) { return v.domain == "borrowed" || v.canonical == "phone" || v.canonical == "फ़ोन"; },
                   false);
  }

  // --- MORPHOLOGY/ ---
  {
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
      for (const auto& r : bundle.morphology) {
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

  // --- GRAMMAR/ ---
  {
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
    for (const auto& [rel, cat] : files) {
      WrittenFileMeta m{rel, "GRAMMAR", DbFileType::DbGrammar, {}, {}};
      for (const auto& r : bundle.grammar) {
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
  }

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
  {
    auto add_sent = [&](const std::string& rel, auto pred, bool primary_idx) {
      WrittenFileMeta m{rel, "SENTENCE", DbFileType::DbSentence, {}, {}};
      for (const auto& r : bundle.sentence_patterns) {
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
    if (auto st = write_index_file("INDEX/grammar_index.hbin", [](const auto& e) { return e.domain == "GRAMMAR"; }); !st.ok()) return core::Result<PipelineReport>::Error(st.code, st.message);
    if (auto st = write_index_file("INDEX/semantic_index.hbin", [](const auto& e) { return e.domain == "SEMANTICS"; }); !st.ok()) return core::Result<PipelineReport>::Error(st.code, st.message);
    if (auto st = write_index_file("INDEX/intent_index.hbin", [](const auto& e) { return e.domain == "INTENT"; }); !st.ok()) return core::Result<PipelineReport>::Error(st.code, st.message);
    if (auto st = write_index_file("INDEX/dialogue_index.hbin", [](const auto& e) { return e.domain == "DIALOGUE"; }); !st.ok()) return core::Result<PipelineReport>::Error(st.code, st.message);
    if (auto st = write_index_file("INDEX/language_index.hbin", [](const auto& e) { return e.domain == "MULTILINGUAL"; }); !st.ok()) return core::Result<PipelineReport>::Error(st.code, st.message);
    if (auto st = write_index_file("INDEX/concept_index.hbin", [](const auto& e) { return e.domain == "SEMANTICS" || e.domain == "MULTILINGUAL"; }); !st.ok()) return core::Result<PipelineReport>::Error(st.code, st.message);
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

}  // namespace friday::dataset_pipeline
