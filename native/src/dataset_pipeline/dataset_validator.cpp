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
    v.canonical = tokenizer::UnicodeProcessor::Normalize(v.canonical).normalized_text;
    v.normalized = tokenizer::UnicodeProcessor::Normalize(v.canonical).normalized_text;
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

  // Deduplicate vocabulary by (canonical, language)
  {
    std::unordered_set<std::string> seen;
    std::vector<database::LexicalRecord> deduped;
    deduped.reserve(bundle.vocabulary.size());
    for (auto& v : bundle.vocabulary) {
      const std::string key =
          tokenizer::UnicodeProcessor::ToLowerAscii(v.normalized) + "|" + v.language;
      if (seen.insert(key).second) {
        deduped.push_back(std::move(v));
      } else {
        ++removed;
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

}  // namespace friday::dataset_pipeline
