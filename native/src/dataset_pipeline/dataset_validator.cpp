#include "friday/dataset_pipeline/dataset_pipeline.hpp"

#include <unordered_set>

#include "friday/tokenizer/unicode_processor.hpp"

namespace friday::dataset_pipeline {

core::Status DatasetValidator::ValidateProvenance(const SourceBundle& bundle) {
  std::unordered_set<std::string> known_sources;
  for (const auto& p : bundle.provenance) {
    if (p.source_id.empty() || p.license.empty() || p.retrieval_date.empty() ||
        p.version.empty()) {
      return core::Status::Error(core::ErrorCode::InvalidArgument,
                                 "Incomplete provenance metadata entry: " + p.source_id);
    }
    known_sources.insert(p.source_id);
  }

  auto check_source = [&](const std::string& sid, const std::string& rec_id) -> core::Status {
    if (sid.empty() || known_sources.find(sid) == known_sources.end()) {
      return core::Status::Error(core::ErrorCode::InvalidArgument,
                                 "Missing or unverified provenance '" + sid + "' on " + rec_id);
    }
    return core::Status::Ok();
  };

  for (const auto& r : bundle.characters) {
    if (auto st = check_source(r.source_id, r.char_id); !st.ok()) return st;
  }
  for (const auto& r : bundle.vocabulary) {
    if (auto st = check_source(r.source_id, r.word_id); !st.ok()) return st;
  }
  for (const auto& r : bundle.morphology) {
    if (auto st = check_source(r.source_id, r.morph_id); !st.ok()) return st;
  }
  for (const auto& r : bundle.grammar) {
    if (auto st = check_source(r.source_id, r.grammar_id); !st.ok()) return st;
  }
  for (const auto& r : bundle.semantics) {
    if (auto st = check_source(r.source_id, r.semantic_id); !st.ok()) return st;
  }
  for (const auto& r : bundle.intents) {
    if (auto st = check_source(r.source_id, r.intent_id); !st.ok()) return st;
  }
  for (const auto& r : bundle.dialogue_turns) {
    if (auto st = check_source(r.source_id, r.conversation_id); !st.ok()) return st;
  }
  for (const auto& r : bundle.corpus_samples) {
    if (auto st = check_source(r.source_id, r.sample_id); !st.ok()) return st;
    if (r.license.empty()) {
      return core::Status::Error(core::ErrorCode::InvalidArgument,
                                 "Missing license on corpus sample " + r.sample_id);
    }
  }
  return core::Status::Ok();
}

std::uint32_t DatasetValidator::CleanAndNormalize(SourceBundle& bundle) {
  std::uint32_t normalized_count = 0;
  for (auto& v : bundle.vocabulary) {
    if (v.original_word.empty()) v.original_word = v.canonical;
    if (v.canonical.empty()) v.canonical = v.original_word;
    v.canonical = tokenizer::UnicodeProcessor::Normalize(v.canonical).normalized_text;
    v.normalized = tokenizer::UnicodeProcessor::Normalize(v.canonical).normalized_text;
    if (v.romanized.empty() && !v.transliteration.empty()) v.romanized = v.transliteration;
    if (v.transliteration.empty() && !v.romanized.empty()) v.transliteration = v.romanized;
    if (v.primary_meaning.empty() && !v.senses.empty()) {
      v.primary_meaning = v.senses.front().definition;
    }
    ++normalized_count;
  }
  for (auto& d : bundle.dialogue_turns) {
    // Preserve original_text explicitly; update normalized_text via UnicodeProcessor!
    d.normalized_text = tokenizer::UnicodeProcessor::Normalize(d.original_text).normalized_text;
    ++normalized_count;
  }
  for (auto& s : bundle.corpus_samples) {
    s.input_text = tokenizer::UnicodeProcessor::Normalize(s.input_text).normalized_text;
    s.target_response = tokenizer::UnicodeProcessor::Normalize(s.target_response).normalized_text;
    ++normalized_count;
  }
  for (auto& m : bundle.morphology) {
    if (m.base_form.empty()) m.base_form = m.lemma;
    if (m.lemma.empty()) m.lemma = m.base_form;
    if (m.transformed_form.empty()) m.transformed_form = m.inflected_form;
    if (m.inflected_form.empty()) m.inflected_form = m.transformed_form;
    m.base_form = tokenizer::UnicodeProcessor::Normalize(m.base_form).normalized_text;
    m.lemma = tokenizer::UnicodeProcessor::Normalize(m.lemma).normalized_text;
    m.transformed_form = tokenizer::UnicodeProcessor::Normalize(m.transformed_form).normalized_text;
    m.inflected_form = m.transformed_form;
    m.normalized_form = m.inflected_form;
    ++normalized_count;
  }
  for (auto& g : bundle.grammar) {
    g.title = tokenizer::UnicodeProcessor::Normalize(g.title).normalized_text;
    g.rule_statement = tokenizer::UnicodeProcessor::Normalize(g.rule_statement).normalized_text;
    g.structure_pattern =
        tokenizer::UnicodeProcessor::Normalize(g.structure_pattern).normalized_text;
    g.positive_example =
        tokenizer::UnicodeProcessor::Normalize(g.positive_example).normalized_text;
    g.negative_example =
        tokenizer::UnicodeProcessor::Normalize(g.negative_example).normalized_text;
    g.correction_example =
        tokenizer::UnicodeProcessor::Normalize(g.correction_example).normalized_text;
    g.exception_note = tokenizer::UnicodeProcessor::Normalize(g.exception_note).normalized_text;
    for (auto& ex : g.positive_examples) {
      ex = tokenizer::UnicodeProcessor::Normalize(ex).normalized_text;
    }
    for (auto& ex : g.negative_examples) {
      ex = tokenizer::UnicodeProcessor::Normalize(ex).normalized_text;
    }
    for (auto& ex : g.exception_cases) {
      ex = tokenizer::UnicodeProcessor::Normalize(ex).normalized_text;
    }
    ++normalized_count;
  }
  for (auto& sp : bundle.sentence_patterns) {
    sp.pattern_template =
        tokenizer::UnicodeProcessor::Normalize(sp.pattern_template).normalized_text;
    sp.example = tokenizer::UnicodeProcessor::Normalize(sp.example).normalized_text;
    for (auto& ex : sp.examples) {
      ex = tokenizer::UnicodeProcessor::Normalize(ex).normalized_text;
    }
    ++normalized_count;
  }
  return normalized_count;
}

std::uint32_t DatasetValidator::DeduplicateCorpusAndVocab(SourceBundle& bundle) {
  std::uint32_t removed = 0;

  // Deduplicate vocabulary by (normalized, language) and word_id
  {
    std::unordered_set<std::string> seen_key;
    std::unordered_set<std::string> seen_id;
    std::vector<database::LexicalRecord> deduped;
    deduped.reserve(bundle.vocabulary.size());
    for (auto& v : bundle.vocabulary) {
      const std::string key =
          tokenizer::UnicodeProcessor::ToLowerAscii(v.normalized) + "|" + v.language;
      if (!seen_id.insert(v.word_id).second || !seen_key.insert(key).second) {
        ++removed;
      } else {
        deduped.push_back(std::move(v));
      }
    }
    bundle.vocabulary = std::move(deduped);
  }

  // Deduplicate corpus samples by normalized input + language
  {
    std::unordered_set<std::string> seen;
    std::vector<database::DatasetSampleRecord> deduped;
    deduped.reserve(bundle.corpus_samples.size());
    for (auto& s : bundle.corpus_samples) {
      const std::string norm_in =
          tokenizer::UnicodeProcessor::ToLowerAscii(
              tokenizer::UnicodeProcessor::Normalize(s.input_text).normalized_text);
      const std::string key = norm_in + "|" + s.language;
      if (seen.insert(key).second) {
        deduped.push_back(std::move(s));
      } else {
        ++removed;
      }
    }
    bundle.corpus_samples = std::move(deduped);
  }

  return removed;
}

core::Result<std::uint32_t> DatasetValidator::CheckAndFixTrainValTestLeakage(
    std::vector<database::DatasetSampleRecord>& samples) {
  // Ensures zero normalized-input overlap across train / validation / test splits.
  std::unordered_map<std::string, std::string> key_to_split;
  std::uint32_t conflicts = 0;

  for (auto& s : samples) {
    const std::string key =
        tokenizer::UnicodeProcessor::ToLowerAscii(
            tokenizer::UnicodeProcessor::Normalize(s.input_text).normalized_text);
    auto it = key_to_split.find(key);
    if (it != key_to_split.end() && it->second != s.split) {
      ++conflicts;
      // Keep canonical split consistent to eliminate train/val/test leakage
      s.split = it->second;
    } else if (it == key_to_split.end()) {
      key_to_split.emplace(key, s.split);
    }
  }
  return core::Result<std::uint32_t>::Ok(conflicts);
}

core::Status DatasetValidator::ValidateGrammarAndSemantics(const SourceBundle& bundle) {
  for (const auto& g : bundle.grammar) {
    if (g.grammar_id.empty() || g.language.empty() || g.rule_statement.empty()) {
      return core::Status::Error(core::ErrorCode::InvalidArgument,
                                 "Invalid grammar rule record: " + g.grammar_id);
    }
  }
  for (const auto& s : bundle.semantics) {
    if (s.semantic_id.empty() || s.source_term.empty() || s.concept_id.empty()) {
      return core::Status::Error(core::ErrorCode::InvalidArgument,
                                 "Invalid semantic record: " + s.semantic_id);
    }
  }
  return core::Status::Ok();
}

VocabValidationReport DatasetValidator::ValidateAndCleanVocabulary(
    std::vector<database::LexicalRecord>& records,
    const std::vector<database::ProvenanceRecord>& provenance) {
  VocabValidationReport report{};
  report.total_input = static_cast<std::uint32_t>(records.size());

  std::unordered_set<std::string> valid_sources;
  for (const auto& p : provenance) {
    if (!p.source_id.empty() && !p.license.empty()) {
      valid_sources.insert(p.source_id);
    }
  }

  std::unordered_set<std::string> seen_ids;
  std::unordered_set<std::string> seen_word_lang;
  std::vector<database::LexicalRecord> accepted;
  accepted.reserve(records.size());

  auto reject = [&](const database::LexicalRecord& r, const std::string& reason) {
    ++report.rejected;
    report.rejected_records.push_back(RejectedRecord{
        .word_id = r.word_id,
        .original_word = r.original_word.empty() ? r.canonical : r.original_word,
        .language = r.language,
        .reason = reason,
    });
  };

  auto has_bad_utf8_in_vec = [](const std::vector<std::string>& vec) {
    for (const auto& item : vec) {
      if (tokenizer::UnicodeProcessor::HasMalformedUnicode(item)) return true;
    }
    return false;
  };

  for (auto& r : records) {
    if (r.original_word.empty()) r.original_word = r.canonical;
    if (r.canonical.empty()) r.canonical = r.original_word;

    // 1. UTF-8 & malformed Unicode checks
    bool bad_utf8 =
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.word_id) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.original_word) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.canonical) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.normalized) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.native_script) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.romanized) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.pronunciation) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.ipa) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.primary_meaning) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.short_definition) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.detailed_definition) ||
        has_bad_utf8_in_vec(r.alternate_forms) ||
        has_bad_utf8_in_vec(r.inflected_forms) ||
        has_bad_utf8_in_vec(r.derived_forms) ||
        has_bad_utf8_in_vec(r.collocations);
    if (!bad_utf8) {
      for (const auto& s : r.senses) {
        if (tokenizer::UnicodeProcessor::HasMalformedUnicode(s.definition) ||
            tokenizer::UnicodeProcessor::HasMalformedUnicode(s.short_definition) ||
            tokenizer::UnicodeProcessor::HasMalformedUnicode(s.detailed_definition) ||
            tokenizer::UnicodeProcessor::HasMalformedUnicode(s.example) ||
            tokenizer::UnicodeProcessor::HasMalformedUnicode(s.example_translation) ||
            has_bad_utf8_in_vec(s.synonyms) ||
            has_bad_utf8_in_vec(s.antonyms)) {
          bad_utf8 = true;
          break;
        }
      }
    }
    if (bad_utf8) {
      reject(r, "INVALID_UTF8_OR_MALFORMED_UNICODE");
      continue;
    }

    // 2. Schema version & numeric ranges
    if (r.schema_version != 1U && r.schema_version != 2U) {
      reject(r, "UNSUPPORTED_SCHEMA_VERSION");
      continue;
    }
    if (r.confidence < 0.0F || r.confidence > 1.0F) {
      reject(r, "INVALID_CONFIDENCE_RANGE");
      continue;
    }

    // 3. Language identifier & mandatory fields
    const std::string lang = tokenizer::UnicodeProcessor::ToLowerAscii(r.language);
    if (lang != "en" && lang != "hi" && lang != "hinglish") {
      reject(r, "INVALID_LANGUAGE_IDENTIFIER");
      continue;
    }
    r.language = lang;

    if (r.word_id.empty() || r.canonical.empty() || r.pos.empty()) {
      reject(r, "MISSING_MANDATORY_FIELD");
      continue;
    }
    if (r.primary_meaning.empty() && r.senses.empty() && r.short_definition.empty()) {
      reject(r, "MISSING_MEANING_OR_SENSE");
      continue;
    }

    // 4. Provenance verification
    if (r.source_id.empty() ||
        (!valid_sources.empty() && valid_sources.find(r.source_id) == valid_sources.end())) {
      reject(r, "MISSING_OR_UNVERIFIED_PROVENANCE");
      continue;
    }

    // 5. Normalization (preserve original_word, normalize canonical & lookup key)
    r.canonical = tokenizer::UnicodeProcessor::Normalize(r.canonical).normalized_text;
    r.normalized = tokenizer::UnicodeProcessor::Normalize(r.canonical).normalized_text;
    if (r.normalized.empty()) {
      reject(r, "EMPTY_AFTER_NORMALIZATION");
      continue;
    }
    ++report.normalized_count;

    // 6. Script-language consistency
    const auto dom_script = tokenizer::UnicodeProcessor::DetectDominantScript(r.canonical);
    if (r.language == "hi" && dom_script != tokenizer::ScriptType::Devanagari &&
        dom_script != tokenizer::ScriptType::Mixed) {
      reject(r, "SCRIPT_LANGUAGE_MISMATCH_HI_REQUIRES_DEVANAGARI");
      continue;
    }
    if (r.language == "en" && dom_script != tokenizer::ScriptType::Latin) {
      reject(r, "SCRIPT_LANGUAGE_MISMATCH_EN_REQUIRES_LATIN");
      continue;
    }
    if (r.language == "hinglish" && dom_script != tokenizer::ScriptType::Latin &&
        dom_script != tokenizer::ScriptType::Mixed) {
      reject(r, "SCRIPT_LANGUAGE_MISMATCH_HINGLISH_REQUIRES_LATIN_OR_MIXED");
      continue;
    }
    if (r.script.empty()) {
      r.script = tokenizer::UnicodeProcessor::ScriptName(dom_script);
    }

    // 7. Deduplicate senses inside record & verify at least one valid meaning
    if (!r.senses.empty()) {
      std::unordered_set<std::string> seen_senses;
      std::vector<database::LexicalSense> dedup_senses;
      dedup_senses.reserve(r.senses.size());
      for (auto& s : r.senses) {
        if (s.definition.empty() && !s.short_definition.empty()) {
          s.definition = s.short_definition;
        }
        if (s.definition.empty()) continue;
        s.definition = tokenizer::UnicodeProcessor::Normalize(s.definition).normalized_text;
        const std::string skey =
            tokenizer::UnicodeProcessor::ToLowerAscii(s.definition) + "|" +
            tokenizer::UnicodeProcessor::ToLowerAscii(s.pos) + "|" +
            tokenizer::UnicodeProcessor::ToLowerAscii(s.context_domain);
        if (seen_senses.insert(skey).second) {
          if (s.sense_id.empty()) {
            s.sense_id = "S" + std::to_string(dedup_senses.size() + 1);
          }
          dedup_senses.push_back(std::move(s));
        } else {
          ++report.senses_deduplicated;
        }
      }
      r.senses = std::move(dedup_senses);
    }
    if (r.primary_meaning.empty() && !r.senses.empty()) {
      r.primary_meaning = r.senses.front().definition;
    }
    if (r.primary_meaning.empty() && r.short_definition.empty()) {
      reject(r, "EMPTY_SENSES_AND_PRIMARY_MEANING");
      continue;
    }
    if (r.romanized.empty() && !r.transliteration.empty()) r.romanized = r.transliteration;
    if (r.transliteration.empty() && !r.romanized.empty()) r.transliteration = r.romanized;
    if (r.verification_status.empty()) {
      r.verification_status = r.is_synthetic ? "synthetic_verified"
                            : (r.verified ? "verified" : "unverified");
    }

    // 8. Duplicate record checks (word_id AND (normalized_lower, language))
    if (!seen_ids.insert(r.word_id).second) {
      ++report.duplicates_removed;
      reject(r, "DUPLICATE_WORD_ID");
      continue;
    }
    const std::string norm_key =
        tokenizer::UnicodeProcessor::ToLowerAscii(r.normalized) + "|" + r.language;
    if (!seen_word_lang.insert(norm_key).second) {
      ++report.duplicates_removed;
      reject(r, "DUPLICATE_NORMALIZED_WORD_AND_LANGUAGE");
      continue;
    }

    r.schema_version = 2;
    accepted.push_back(std::move(r));
  }

  report.accepted = static_cast<std::uint32_t>(accepted.size());
  records = std::move(accepted);
  return report;
}

MorphologyValidationReport DatasetValidator::ValidateAndCleanMorphology(
    std::vector<database::MorphologyRecord>& records,
    const std::vector<database::LexicalRecord>& vocabulary,
    const std::vector<database::ProvenanceRecord>& provenance) {
  MorphologyValidationReport report{};
  report.total_input = static_cast<std::uint32_t>(records.size());

  std::unordered_set<std::string> valid_sources;
  for (const auto& p : provenance) {
    if (!p.source_id.empty() && !p.license.empty()) {
      valid_sources.insert(p.source_id);
    }
  }

  std::unordered_set<std::string> valid_word_ids;
  valid_word_ids.reserve(vocabulary.size());
  for (const auto& v : vocabulary) {
    if (!v.word_id.empty()) {
      valid_word_ids.insert(v.word_id);
    }
  }

  auto reject = [&](const database::MorphologyRecord& r, const std::string& reason) {
    ++report.rejected;
    report.rejected_records.push_back(RejectedMorphologyRecord{
        .morph_id = r.morph_id,
        .base_form = r.base_form.empty() ? r.lemma : r.base_form,
        .inflected_form = r.inflected_form.empty() ? r.transformed_form : r.inflected_form,
        .language = r.language,
        .reason = reason,
    });
  };

  auto has_bad_utf8_in_vec = [](const std::vector<std::string>& vec) {
    for (const auto& item : vec) {
      if (tokenizer::UnicodeProcessor::HasMalformedUnicode(item)) return true;
    }
    return false;
  };

  auto is_valid_morph_type = [](const std::string& t) {
    return t == "root" || t == "prefix" || t == "suffix" || t == "inflection" ||
           t == "derivation" || t == "compound" || t == "word_formation" ||
           t == "conjugation" || t == "declension";
  };

  std::unordered_set<std::string> seen_ids;
  std::unordered_set<std::string> seen_semantic;
  std::vector<database::MorphologyRecord> preliminary;
  preliminary.reserve(records.size());

  for (auto& r : records) {
    if (r.base_form.empty()) r.base_form = r.lemma;
    if (r.lemma.empty()) r.lemma = r.base_form;
    if (r.transformed_form.empty()) r.transformed_form = r.inflected_form;
    if (r.inflected_form.empty()) r.inflected_form = r.transformed_form;

    // 1. UTF-8 / Malformed Unicode validation across all fields
    const bool bad_utf8 =
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.morph_id) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.language) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.morph_type) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.morpheme) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.base_form) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.transformed_form) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.grammatical_features) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.example) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.root_word) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.lemma) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.stem) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.inflected_form) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.normalized_form) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.romanized_form) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.prefix) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.suffix) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.derivation_info) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.transformation_rule) ||
        has_bad_utf8_in_vec(r.alternate_spellings) ||
        has_bad_utf8_in_vec(r.examples);
    if (bad_utf8) {
      reject(r, "INVALID_UTF8_OR_MALFORMED_UNICODE");
      continue;
    }

    // 2. Schema version & numeric range
    if (r.schema_version != 1U && r.schema_version != 2U) {
      reject(r, "UNSUPPORTED_SCHEMA_VERSION");
      continue;
    }
    if (r.confidence < 0.0F || r.confidence > 1.0F) {
      reject(r, "INVALID_CONFIDENCE_RANGE");
      continue;
    }

    // 3. Language & morph_type validation
    r.language = tokenizer::UnicodeProcessor::ToLowerAscii(r.language);
    if (r.language != "en" && r.language != "hi" && r.language != "hinglish") {
      reject(r, "INVALID_LANGUAGE_IDENTIFIER");
      continue;
    }
    r.morph_type = tokenizer::UnicodeProcessor::ToLowerAscii(r.morph_type);
    if (!is_valid_morph_type(r.morph_type)) {
      reject(r, "INVALID_MORPH_TYPE");
      continue;
    }

    // 4. Mandatory fields
    if (r.morph_id.empty() || r.base_form.empty() || r.transformed_form.empty()) {
      reject(r, "MISSING_MANDATORY_MORPHOLOGY_FIELD");
      continue;
    }

    // 5. Provenance verification
    if (r.source_id.empty() ||
        (!valid_sources.empty() && valid_sources.find(r.source_id) == valid_sources.end())) {
      reject(r, "MISSING_OR_UNVERIFIED_PROVENANCE");
      continue;
    }

    // 6. Unicode NFC normalization
    r.base_form = tokenizer::UnicodeProcessor::Normalize(r.base_form).normalized_text;
    r.lemma = tokenizer::UnicodeProcessor::Normalize(r.lemma).normalized_text;
    r.root_word = tokenizer::UnicodeProcessor::Normalize(
                      r.root_word.empty() ? r.lemma : r.root_word)
                      .normalized_text;
    r.stem = tokenizer::UnicodeProcessor::Normalize(r.stem.empty() ? r.root_word : r.stem)
                 .normalized_text;
    r.transformed_form = tokenizer::UnicodeProcessor::Normalize(r.transformed_form).normalized_text;
    r.inflected_form = r.transformed_form;
    r.normalized_form = r.inflected_form;
    if (r.base_form.empty() || r.inflected_form.empty()) {
      reject(r, "EMPTY_AFTER_NORMALIZATION");
      continue;
    }
    for (auto& alt : r.alternate_spellings) {
      alt = tokenizer::UnicodeProcessor::Normalize(alt).normalized_text;
    }
    if (r.example.empty() && !r.examples.empty()) r.example = r.examples.front();
    if (r.examples.empty() && !r.example.empty()) r.examples.push_back(r.example);
    if (r.verification_status.empty()) {
      r.verification_status = r.is_synthetic ? "synthetic_verified"
                            : (r.verified ? "verified" : "unverified");
    }
    ++report.normalized_count;

    // 7. Script consistency
    const auto dom_script = tokenizer::UnicodeProcessor::DetectDominantScript(r.inflected_form);
    if (r.language == "hi" && dom_script != tokenizer::ScriptType::Devanagari &&
        dom_script != tokenizer::ScriptType::Mixed) {
      reject(r, "SCRIPT_LANGUAGE_MISMATCH_HI_REQUIRES_DEVANAGARI");
      continue;
    }
    if (r.language == "en" && dom_script != tokenizer::ScriptType::Latin) {
      reject(r, "SCRIPT_LANGUAGE_MISMATCH_EN_REQUIRES_LATIN");
      continue;
    }
    if (r.language == "hinglish" && dom_script != tokenizer::ScriptType::Latin &&
        dom_script != tokenizer::ScriptType::Mixed) {
      reject(r, "SCRIPT_LANGUAGE_MISMATCH_HINGLISH_REQUIRES_LATIN_OR_MIXED");
      continue;
    }
    if (r.script.empty()) {
      r.script = tokenizer::UnicodeProcessor::ScriptName(dom_script);
    }

    // 8. Affix & Irregular consistency checks
    if ((r.morph_type == "prefix" && r.morpheme.empty() && r.prefix.empty()) ||
        (r.morph_type == "suffix" && r.morpheme.empty() && r.suffix.empty())) {
      reject(r, "MISSING_AFFIX_MORPHEME");
      continue;
    }
    if (r.is_irregular && tokenizer::UnicodeProcessor::ToLowerAscii(r.inflection_type) == "regular") {
      reject(r, "CONFLICTING_IRREGULAR_INDICATOR");
      continue;
    }

    // 9. Vocabulary foreign-key reference validation (when vocabulary provided)
    if (!valid_word_ids.empty()) {
      if (!r.base_word_id.empty() && valid_word_ids.find(r.base_word_id) == valid_word_ids.end()) {
        ++report.broken_references;
        reject(r, "BROKEN_BASE_WORD_ID_REFERENCE");
        continue;
      }
      bool bad_related = false;
      for (const auto& wid : r.related_word_ids) {
        if (!wid.empty() && valid_word_ids.find(wid) == valid_word_ids.end()) {
          bad_related = true;
          break;
        }
      }
      if (bad_related) {
        ++report.broken_references;
        reject(r, "BROKEN_RELATED_WORD_ID_REFERENCE");
        continue;
      }
    }

    // 10. Duplicate ID & duplicate morphological paradigm key checks
    if (!seen_ids.insert(r.morph_id).second) {
      ++report.duplicates_removed;
      reject(r, "DUPLICATE_MORPH_ID");
      continue;
    }
    const std::string sem_key =
        r.language + "|" + r.morph_type + "|" +
        tokenizer::UnicodeProcessor::ToLowerAscii(r.base_form) + "|" +
        tokenizer::UnicodeProcessor::ToLowerAscii(r.transformed_form) + "|" +
        tokenizer::UnicodeProcessor::ToLowerAscii(r.grammatical_features);
    if (!seen_semantic.insert(sem_key).second) {
      ++report.duplicates_removed;
      reject(r, "DUPLICATE_MORPHOLOGY_RECORD");
      continue;
    }

    r.schema_version = 2;
    preliminary.push_back(std::move(r));
  }

  // 11. Derivational / Affixal Circular Reference Detection (per language directed graph)
  // Edges are (base_form -> inflected_form) for derivation | prefix | suffix | word_formation.
  std::unordered_map<std::string, std::unordered_map<std::string, std::vector<std::size_t>>> adj;
  std::vector<bool> keep(preliminary.size(), true);

  for (std::size_t i = 0; i < preliminary.size(); ++i) {
    const auto& r = preliminary[i];
    if (r.morph_type != "derivation" && r.morph_type != "prefix" &&
        r.morph_type != "suffix" && r.morph_type != "word_formation") {
      continue;
    }
    const std::string u = tokenizer::UnicodeProcessor::ToLowerAscii(r.base_form);
    const std::string v = tokenizer::UnicodeProcessor::ToLowerAscii(r.inflected_form);
    if (u == v) {
      keep[i] = false;
      ++report.circular_references;
      reject(r, "CIRCULAR_TRANSFORMATION_REFERENCE");
      continue;
    }
    adj[r.language][u].push_back(i);
  }

  // DFS cycle detection marking closing edge(s) for rejection
  for (auto& [lang, graph] : adj) {
    (void)lang;
    std::unordered_map<std::string, int> color;  // 0=unvisited, 1=visiting, 2=done
    auto dfs = [&](auto& self, const std::string& u) -> void {
      color[u] = 1;
      auto it = graph.find(u);
      if (it != graph.end()) {
        for (const std::size_t rec_idx : it->second) {
          if (!keep[rec_idx]) continue;
          const std::string v =
              tokenizer::UnicodeProcessor::ToLowerAscii(preliminary[rec_idx].inflected_form);
          const int c = color[v];
          if (c == 1) {
            keep[rec_idx] = false;
            ++report.circular_references;
            reject(preliminary[rec_idx], "CIRCULAR_TRANSFORMATION_REFERENCE");
          } else if (c == 0) {
            self(self, v);
          }
        }
      }
      color[u] = 2;
    };
    for (const auto& [node, _] : graph) {
      if (color[node] == 0) {
        dfs(dfs, node);
      }
    }
  }

  std::vector<database::MorphologyRecord> accepted;
  accepted.reserve(preliminary.size());
  for (std::size_t i = 0; i < preliminary.size(); ++i) {
    if (keep[i]) {
      accepted.push_back(std::move(preliminary[i]));
    }
  }

  report.accepted = static_cast<std::uint32_t>(accepted.size());
  records = std::move(accepted);
  return report;
}

GrammarValidationReport DatasetValidator::ValidateAndCleanGrammar(
    std::vector<database::GrammarRecord>& records,
    const std::vector<database::LexicalRecord>& vocabulary,
    const std::vector<database::MorphologyRecord>& morphology,
    const std::vector<database::ProvenanceRecord>& provenance) {
  GrammarValidationReport report{};
  report.total_input = static_cast<std::uint32_t>(records.size());

  std::unordered_set<std::string> valid_sources;
  for (const auto& p : provenance) {
    if (!p.source_id.empty() && !p.license.empty()) {
      valid_sources.insert(p.source_id);
    }
  }

  std::unordered_set<std::string> valid_word_ids;
  valid_word_ids.reserve(vocabulary.size());
  for (const auto& v : vocabulary) {
    if (!v.word_id.empty()) valid_word_ids.insert(v.word_id);
  }

  std::unordered_set<std::string> valid_morph_ids;
  valid_morph_ids.reserve(morphology.size());
  for (const auto& m : morphology) {
    if (!m.morph_id.empty()) valid_morph_ids.insert(m.morph_id);
  }

  auto reject = [&](const database::GrammarRecord& r, const std::string& reason) {
    ++report.rejected;
    report.rejected_records.push_back(RejectedGrammarRecord{
        .record_id = r.grammar_id,
        .title_or_template = r.title,
        .language = r.language,
        .reason = reason,
    });
  };

  auto has_bad_utf8_in_vec = [](const std::vector<std::string>& vec) {
    for (const auto& item : vec) {
      if (tokenizer::UnicodeProcessor::HasMalformedUnicode(item)) return true;
    }
    return false;
  };

  auto norm_lower = [](const std::string& s) {
    return tokenizer::UnicodeProcessor::ToLowerAscii(
        tokenizer::UnicodeProcessor::Normalize(s).normalized_text);
  };

  std::unordered_set<std::string> seen_ids;
  std::unordered_set<std::string> seen_sem;
  // Track positive/negative examples per (lang|cat|subcat) to detect contradictory rules
  struct PolarityExamples {
    std::unordered_set<std::string> positives;
    std::unordered_set<std::string> negatives;
  };
  std::unordered_map<std::string, PolarityExamples> polarity_by_scope;
  std::vector<database::GrammarRecord> preliminary;
  preliminary.reserve(records.size());

  for (auto& r : records) {
    // 1. UTF-8 / malformed Unicode check across all string and vector fields
    const bool bad_utf8 =
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.grammar_id) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.language) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.category) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.subcategory) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.script) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.title) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.rule_statement) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.structure_pattern) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.word_order_constraints) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.agreement_conditions) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.positive_example) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.negative_example) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.correction_example) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(r.exception_note) ||
        has_bad_utf8_in_vec(r.applicable_pos) ||
        has_bad_utf8_in_vec(r.required_features) ||
        has_bad_utf8_in_vec(r.vocabulary_dependencies) ||
        has_bad_utf8_in_vec(r.morphology_dependencies) ||
        has_bad_utf8_in_vec(r.positive_examples) ||
        has_bad_utf8_in_vec(r.negative_examples) ||
        has_bad_utf8_in_vec(r.exception_cases) ||
        has_bad_utf8_in_vec(r.related_rule_ids);
    if (bad_utf8) {
      reject(r, "INVALID_UTF8_OR_MALFORMED_UNICODE");
      continue;
    }

    // 2. Schema version & confidence checks
    if (r.schema_version != 1U && r.schema_version != 2U) {
      reject(r, "UNSUPPORTED_SCHEMA_VERSION");
      continue;
    }
    if (r.confidence < 0.0F || r.confidence > 1.0F) {
      reject(r, "INVALID_CONFIDENCE_RANGE");
      continue;
    }

    // 3. Language & mandatory fields
    r.language = tokenizer::UnicodeProcessor::ToLowerAscii(r.language);
    if (r.language != "en" && r.language != "hi" && r.language != "hinglish") {
      reject(r, "INVALID_LANGUAGE_IDENTIFIER");
      continue;
    }
    r.category = tokenizer::UnicodeProcessor::ToLowerAscii(r.category);
    if (r.subcategory.empty()) r.subcategory = r.category;
    else r.subcategory = tokenizer::UnicodeProcessor::ToLowerAscii(r.subcategory);

    if (r.grammar_id.empty() || r.category.empty() || r.title.empty() || r.rule_statement.empty()) {
      reject(r, "MISSING_MANDATORY_GRAMMAR_FIELD");
      continue;
    }

    // 4. Provenance check
    if (r.source_id.empty() ||
        (!valid_sources.empty() && valid_sources.find(r.source_id) == valid_sources.end())) {
      reject(r, "MISSING_OR_UNVERIFIED_PROVENANCE");
      continue;
    }

    // 5. Normalization & defaults
    r.title = tokenizer::UnicodeProcessor::Normalize(r.title).normalized_text;
    r.rule_statement = tokenizer::UnicodeProcessor::Normalize(r.rule_statement).normalized_text;
    r.structure_pattern =
        tokenizer::UnicodeProcessor::Normalize(r.structure_pattern).normalized_text;
    r.positive_example =
        tokenizer::UnicodeProcessor::Normalize(r.positive_example).normalized_text;
    r.negative_example =
        tokenizer::UnicodeProcessor::Normalize(r.negative_example).normalized_text;
    r.correction_example =
        tokenizer::UnicodeProcessor::Normalize(r.correction_example).normalized_text;
    r.exception_note = tokenizer::UnicodeProcessor::Normalize(r.exception_note).normalized_text;
    for (auto& ex : r.positive_examples) {
      ex = tokenizer::UnicodeProcessor::Normalize(ex).normalized_text;
    }
    for (auto& ex : r.negative_examples) {
      ex = tokenizer::UnicodeProcessor::Normalize(ex).normalized_text;
    }
    for (auto& ex : r.exception_cases) {
      ex = tokenizer::UnicodeProcessor::Normalize(ex).normalized_text;
    }
    if (r.positive_example.empty() && !r.positive_examples.empty()) {
      r.positive_example = r.positive_examples.front();
    }
    if (r.positive_examples.empty() && !r.positive_example.empty()) {
      r.positive_examples.push_back(r.positive_example);
    }
    if (r.negative_example.empty() && !r.negative_examples.empty()) {
      r.negative_example = r.negative_examples.front();
    }
    if (r.negative_examples.empty() && !r.negative_example.empty()) {
      r.negative_examples.push_back(r.negative_example);
    }
    if (r.exception_note.empty() && !r.exception_cases.empty()) {
      r.exception_note = r.exception_cases.front();
    }
    if (r.exception_cases.empty() && !r.exception_note.empty()) {
      r.exception_cases.push_back(r.exception_note);
    }
    if (r.verification_status.empty()) {
      r.verification_status = r.is_synthetic ? "synthetic_verified"
                                             : (r.verified ? "verified" : "unverified");
    }
    ++report.normalized_count;

    // 6. Script-language validation on examples and title
    auto check_ex_script = [&](const std::string& text) -> bool {
      if (text.empty()) return true;
      const auto sc = tokenizer::UnicodeProcessor::DetectDominantScript(text);
      if (r.language == "en") {
        return sc == tokenizer::ScriptType::Latin;
      }
      if (r.language == "hi") {
        return sc == tokenizer::ScriptType::Devanagari || sc == tokenizer::ScriptType::Mixed;
      }
      // hinglish
      return sc == tokenizer::ScriptType::Latin || sc == tokenizer::ScriptType::Mixed;
    };
    bool script_ok = check_ex_script(r.positive_example);
    if (script_ok) {
      for (const auto& ex : r.positive_examples) {
        if (!check_ex_script(ex)) {
          script_ok = false;
          break;
        }
      }
    }
    if (script_ok && r.language == "en") {
      const auto title_sc = tokenizer::UnicodeProcessor::DetectDominantScript(r.title);
      if (title_sc == tokenizer::ScriptType::Devanagari ||
          title_sc == tokenizer::ScriptType::Mixed) {
        script_ok = false;
      }
    }
    if (!script_ok) {
      reject(r, "SCRIPT_LANGUAGE_MISMATCH");
      continue;
    }
    if (r.script.empty()) {
      r.script = (r.language == "hi") ? "Devanagari" : "Latin";
    }

    // 7. Conflicting positive vs negative example inside the same rule
    std::unordered_set<std::string> rule_pos_set;
    if (!r.positive_example.empty()) rule_pos_set.insert(norm_lower(r.positive_example));
    for (const auto& ex : r.positive_examples) {
      if (!ex.empty()) rule_pos_set.insert(norm_lower(ex));
    }
    std::unordered_set<std::string> rule_neg_set;
    if (!r.negative_example.empty()) rule_neg_set.insert(norm_lower(r.negative_example));
    for (const auto& ex : r.negative_examples) {
      if (!ex.empty()) rule_neg_set.insert(norm_lower(ex));
    }
    bool self_conflict = false;
    for (const auto& neg : rule_neg_set) {
      if (rule_pos_set.find(neg) != rule_pos_set.end()) {
        self_conflict = true;
        break;
      }
    }
    if (self_conflict) {
      reject(r, "CONFLICTING_POSITIVE_NEGATIVE_EXAMPLE");
      continue;
    }

    // 8. Foreign-key checks (LEX-* and MRP-*)
    if (!valid_word_ids.empty()) {
      bool broken_lex = false;
      for (const auto& wid : r.vocabulary_dependencies) {
        if (!wid.empty() && valid_word_ids.find(wid) == valid_word_ids.end()) {
          broken_lex = true;
          break;
        }
      }
      if (broken_lex) {
        ++report.broken_references;
        reject(r, "BROKEN_LEXICAL_REFERENCE");
        continue;
      }
    }
    if (!valid_morph_ids.empty()) {
      bool broken_mrp = false;
      for (const auto& mid : r.morphology_dependencies) {
        if (!mid.empty() && valid_morph_ids.find(mid) == valid_morph_ids.end()) {
          broken_mrp = true;
          break;
        }
      }
      if (broken_mrp) {
        ++report.broken_references;
        reject(r, "BROKEN_MORPHOLOGY_REFERENCE");
        continue;
      }
    }

    // 9. Duplicate ID & semantic duplicate checks
    if (!seen_ids.insert(r.grammar_id).second) {
      ++report.duplicates_removed;
      reject(r, "DUPLICATE_GRAMMAR_ID");
      continue;
    }
    const std::string sem_key = r.language + "|" + r.category + "|" + r.subcategory + "|" +
                                norm_lower(r.title) + "|" + norm_lower(r.structure_pattern);
    if (!seen_sem.insert(sem_key).second) {
      ++report.duplicates_removed;
      reject(r, "DUPLICATE_GRAMMAR_RULE");
      continue;
    }

    // 10. Cross-rule contradiction check within same (language|category|subcategory)
    const std::string scope_key = r.language + "|" + r.category + "|" + r.subcategory;
    auto& pol = polarity_by_scope[scope_key];
    bool cross_conflict = false;
    for (const auto& neg : rule_neg_set) {
      if (pol.positives.find(neg) != pol.positives.end()) {
        cross_conflict = true;
        break;
      }
    }
    if (!cross_conflict) {
      for (const auto& pos : rule_pos_set) {
        if (pol.negatives.find(pos) != pol.negatives.end()) {
          cross_conflict = true;
          break;
        }
      }
    }
    if (cross_conflict) {
      ++report.conflicting_rules;
      reject(r, "CONFLICTING_GRAMMAR_RULE");
      continue;
    }
    for (const auto& pos : rule_pos_set) pol.positives.insert(pos);
    for (const auto& neg : rule_neg_set) pol.negatives.insert(neg);

    r.schema_version = 2;
    preliminary.push_back(std::move(r));
  }

  // 11. Related grammar rule FK verification (resolves against surviving rules iteratively)
  std::vector<bool> keep(preliminary.size(), true);
  bool changed = true;
  while (changed) {
    changed = false;
    std::unordered_set<std::string> live_ids;
    for (std::size_t i = 0; i < preliminary.size(); ++i) {
      if (keep[i]) live_ids.insert(preliminary[i].grammar_id);
    }
    for (std::size_t i = 0; i < preliminary.size(); ++i) {
      if (!keep[i]) continue;
      for (const auto& rel_id : preliminary[i].related_rule_ids) {
        if (!rel_id.empty() && live_ids.find(rel_id) == live_ids.end()) {
          keep[i] = false;
          ++report.broken_references;
          reject(preliminary[i], "BROKEN_GRAMMAR_REFERENCE");
          changed = true;
          break;
        }
      }
    }
  }

  // 12. Circular related_rule_ids cycle detection (marks all nodes participating in any cycle)
  std::unordered_map<std::string, std::size_t> id_to_idx;
  for (std::size_t i = 0; i < preliminary.size(); ++i) {
    if (keep[i]) id_to_idx[preliminary[i].grammar_id] = i;
  }
  std::vector<bool> in_cycle(preliminary.size(), false);
  for (std::size_t start_idx = 0; start_idx < preliminary.size(); ++start_idx) {
    if (!keep[start_idx]) continue;
    const std::string& target_id = preliminary[start_idx].grammar_id;
    std::vector<std::string> stack = preliminary[start_idx].related_rule_ids;
    std::unordered_set<std::string> visited;
    while (!stack.empty()) {
      std::string cur = std::move(stack.back());
      stack.pop_back();
      if (cur == target_id) {
        in_cycle[start_idx] = true;
        break;
      }
      if (!visited.insert(cur).second) continue;
      auto it = id_to_idx.find(cur);
      if (it != id_to_idx.end() && keep[it->second]) {
        for (const auto& nxt : preliminary[it->second].related_rule_ids) {
          stack.push_back(nxt);
        }
      }
    }
  }
  for (std::size_t i = 0; i < preliminary.size(); ++i) {
    if (keep[i] && in_cycle[i]) {
      keep[i] = false;
      ++report.circular_references;
      reject(preliminary[i], "CIRCULAR_RELATED_RULE_REFERENCE");
    }
  }

  std::vector<database::GrammarRecord> accepted;
  accepted.reserve(preliminary.size());
  for (std::size_t i = 0; i < preliminary.size(); ++i) {
    if (keep[i]) {
      accepted.push_back(std::move(preliminary[i]));
    }
  }

  report.accepted = static_cast<std::uint32_t>(accepted.size());
  records = std::move(accepted);
  return report;
}

GrammarValidationReport DatasetValidator::ValidateAndCleanSentencePatterns(
    std::vector<database::SentencePatternRecord>& patterns,
    const std::vector<database::GrammarRecord>& grammar,
    const std::vector<database::ProvenanceRecord>& provenance) {
  GrammarValidationReport report{};
  report.total_input = static_cast<std::uint32_t>(patterns.size());

  std::unordered_set<std::string> valid_sources;
  for (const auto& p : provenance) {
    if (!p.source_id.empty() && !p.license.empty()) {
      valid_sources.insert(p.source_id);
    }
  }

  std::unordered_set<std::string> valid_grammar_ids;
  valid_grammar_ids.reserve(grammar.size());
  for (const auto& g : grammar) {
    if (!g.grammar_id.empty()) valid_grammar_ids.insert(g.grammar_id);
  }

  auto reject = [&](const database::SentencePatternRecord& p, const std::string& reason) {
    ++report.rejected;
    report.rejected_records.push_back(RejectedGrammarRecord{
        .record_id = p.pattern_id,
        .title_or_template = p.pattern_template,
        .language = p.language,
        .reason = reason,
    });
  };

  auto has_bad_utf8_in_vec = [](const std::vector<std::string>& vec) {
    for (const auto& item : vec) {
      if (tokenizer::UnicodeProcessor::HasMalformedUnicode(item)) return true;
    }
    return false;
  };

  auto norm_lower = [](const std::string& s) {
    return tokenizer::UnicodeProcessor::ToLowerAscii(
        tokenizer::UnicodeProcessor::Normalize(s).normalized_text);
  };

  std::unordered_set<std::string> seen_ids;
  std::unordered_set<std::string> seen_sem;
  std::vector<database::SentencePatternRecord> accepted;
  accepted.reserve(patterns.size());

  for (auto& p : patterns) {
    // 1. UTF-8 check
    const bool bad_utf8 =
        tokenizer::UnicodeProcessor::HasMalformedUnicode(p.pattern_id) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(p.language) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(p.script) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(p.sentence_type) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(p.pattern_template) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(p.word_order) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(p.clause_structure) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(p.subject_predicate_pattern) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(p.word_order_rules) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(p.dependency_notes) ||
        tokenizer::UnicodeProcessor::HasMalformedUnicode(p.example) ||
        has_bad_utf8_in_vec(p.phrase_structures) ||
        has_bad_utf8_in_vec(p.agreement_rules) ||
        has_bad_utf8_in_vec(p.related_grammar_ids) ||
        has_bad_utf8_in_vec(p.examples);
    if (bad_utf8) {
      reject(p, "INVALID_UTF8_OR_MALFORMED_UNICODE");
      continue;
    }

    // 2. Schema version & confidence
    if (p.schema_version != 1U && p.schema_version != 2U) {
      reject(p, "UNSUPPORTED_SCHEMA_VERSION");
      continue;
    }
    if (p.confidence < 0.0F || p.confidence > 1.0F) {
      reject(p, "INVALID_CONFIDENCE_RANGE");
      continue;
    }

    // 3. Language & mandatory fields
    p.language = tokenizer::UnicodeProcessor::ToLowerAscii(p.language);
    if (p.language != "en" && p.language != "hi" && p.language != "hinglish") {
      reject(p, "INVALID_LANGUAGE_IDENTIFIER");
      continue;
    }
    p.sentence_type = tokenizer::UnicodeProcessor::ToLowerAscii(p.sentence_type);
    if (p.pattern_id.empty() || p.sentence_type.empty() || p.pattern_template.empty() ||
        p.word_order.empty()) {
      reject(p, "MISSING_MANDATORY_PATTERN_FIELD");
      continue;
    }

    // 4. Provenance check
    if (p.source_id.empty() ||
        (!valid_sources.empty() && valid_sources.find(p.source_id) == valid_sources.end())) {
      reject(p, "MISSING_OR_UNVERIFIED_PROVENANCE");
      continue;
    }

    // 5. Normalization
    p.pattern_template =
        tokenizer::UnicodeProcessor::Normalize(p.pattern_template).normalized_text;
    p.example = tokenizer::UnicodeProcessor::Normalize(p.example).normalized_text;
    for (auto& ex : p.examples) {
      ex = tokenizer::UnicodeProcessor::Normalize(ex).normalized_text;
    }
    if (p.example.empty() && !p.examples.empty()) p.example = p.examples.front();
    if (p.examples.empty() && !p.example.empty()) p.examples.push_back(p.example);
    if (p.script.empty()) {
      p.script = (p.language == "hi") ? "Devanagari" : "Latin";
    }
    if (p.verification_status.empty()) {
      p.verification_status = p.is_synthetic ? "synthetic_verified" : "verified";
    }
    ++report.normalized_count;

    // 6. Related grammar rule FK verification
    if (!valid_grammar_ids.empty()) {
      bool broken_grm = false;
      for (const auto& gid : p.related_grammar_ids) {
        if (!gid.empty() && valid_grammar_ids.find(gid) == valid_grammar_ids.end()) {
          broken_grm = true;
          break;
        }
      }
      if (broken_grm) {
        ++report.broken_references;
        reject(p, "BROKEN_GRAMMAR_REFERENCE");
        continue;
      }
    }

    // 7. Duplicate checks
    if (!seen_ids.insert(p.pattern_id).second) {
      ++report.duplicates_removed;
      reject(p, "DUPLICATE_PATTERN_ID");
      continue;
    }
    const std::string sem_key = p.language + "|" + p.sentence_type + "|" +
                                tokenizer::UnicodeProcessor::ToLowerAscii(p.word_order) + "|" +
                                norm_lower(p.pattern_template);
    if (!seen_sem.insert(sem_key).second) {
      ++report.duplicates_removed;
      reject(p, "DUPLICATE_SENTENCE_PATTERN");
      continue;
    }

    p.schema_version = 2;
    accepted.push_back(std::move(p));
  }

  report.accepted = static_cast<std::uint32_t>(accepted.size());
  patterns = std::move(accepted);
  return report;
}

}  // namespace friday::dataset_pipeline
