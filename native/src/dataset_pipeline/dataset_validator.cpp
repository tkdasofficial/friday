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

}  // namespace friday::dataset_pipeline
