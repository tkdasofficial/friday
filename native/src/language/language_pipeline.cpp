#include "friday/language/language_pipeline.hpp"

#include <unordered_set>

namespace friday::language {

LanguageUnderstandingPipeline::LanguageUnderstandingPipeline(database::DatabaseManager& db)
    : db_(db),
      alphabet_mgr_(db),
      vocab_mgr_(db),
      morph_mgr_(db),
      grammar_mgr_(db),
      semantic_mgr_(db),
      intent_mgr_(db),
      dialogue_mgr_(db),
      context_mgr_(db),
      multilingual_mgr_(db),
      response_mgr_(db) {}

core::Status LanguageUnderstandingPipeline::SyncTokenizerWithDatabase() {
  return tokenizer_.BuildFromDatabase(db_);
}

LanguageCode LanguageUnderstandingPipeline::DetectLanguageSpanAware(
    std::string_view normalized_text, const tokenizer::TokenizationResult& tok_res) const noexcept {
  bool has_en = false;
  bool has_hi = false;
  bool has_hg = false;
  for (const auto& t : tok_res.tokens) {
    if (t.span_language == "en") has_en = true;
    else if (t.span_language == "hi") has_hi = true;
    else if (t.span_language == "hinglish") has_hg = true;
  }
  if (has_hg || (has_hi && has_en)) return LanguageCode::Hinglish;
  if (has_hi) return LanguageCode::Hindi;
  if (has_en) return LanguageCode::English;
  return base_engine_.IdentifyLanguage(normalized_text);
}

core::Result<StructuredLanguageRepresentation> LanguageUnderstandingPipeline::Understand(
    std::string_view input_text, const std::vector<std::string>& prior_turns) {
  StructuredLanguageRepresentation repr{};

  // 1. Unicode normalization & grapheme segmentation
  auto norm = tokenizer::UnicodeProcessor::Normalize(input_text);
  repr.original_text = norm.original_text;
  repr.normalized_text = norm.normalized_text;
  repr.script_type = tokenizer::UnicodeProcessor::DetectDominantScript(repr.normalized_text);
  repr.graphemes = tokenizer::UnicodeProcessor::SegmentGraphemes(repr.normalized_text);

  // 2. Language-aware tokenization
  repr.tokenization = tokenizer_.Tokenize(repr.normalized_text);
  repr.used_unknown_word_fallback = repr.tokenization.used_unknown_fallback;

  // 3. Span-aware Language Detection (HI / EN / Hinglish)
  repr.detected_language = DetectLanguageSpanAware(repr.normalized_text, repr.tokenization);
  repr.language_tag = LanguageEngine::LanguageTag(repr.detected_language);

  // 4. Word & Morphology lookup (selective indexed loading per word token)
  const auto word_spans = tokenizer::UnicodeProcessor::SegmentWords(repr.normalized_text);
  std::unordered_set<std::string> seen_word_ids;
  std::unordered_set<std::string> seen_morph_ids;
  std::unordered_set<std::string> seen_sem_ids;
  std::unordered_set<std::string> seen_ml_ids;

  for (const auto& w : word_spans) {
    if (w.is_punctuation || w.is_number) continue;

    auto lex = vocab_mgr_.LookupWord(w.text);
    if (lex.ok()) {
      for (auto& rec : lex.value) {
        if (seen_word_ids.insert(rec.word_id).second) {
          repr.lexical_matches.push_back(std::move(rec));
        }
      }
    }

    auto mrp = morph_mgr_.AnalyzeWord(w.text, repr.language_tag);
    if (mrp.ok()) {
      for (auto& rec : mrp.value) {
        if (seen_morph_ids.insert(rec.morph_id).second) {
          repr.morphology_analyses.push_back(std::move(rec));
        }
      }
    }

    auto sem = semantic_mgr_.LookupTerm(w.text);
    if (sem.ok()) {
      for (auto& rec : sem.value) {
        if (seen_sem_ids.insert(rec.semantic_id).second) {
          repr.semantic_relations.push_back(std::move(rec));
        }
      }
    }

    auto ml = multilingual_mgr_.FindConceptEquivalents(w.text);
    if (ml.ok()) {
      for (auto& rec : ml.value) {
        if (seen_ml_ids.insert(rec.multi_id).second) {
          repr.multilingual_equivalents.push_back(std::move(rec));
        }
      }
    }
  }

  // 5. Sentence-level multilingual concept matching
  if (auto full_ml = multilingual_mgr_.FindConceptEquivalents(repr.normalized_text); full_ml.ok()) {
    for (auto& rec : full_ml.value) {
      if (seen_ml_ids.insert(rec.multi_id).second) {
        repr.multilingual_equivalents.push_back(std::move(rec));
      }
    }
  }

  // 6. Language-specific Grammar & Sentence patterns
  if (auto grm = grammar_mgr_.GetRulesForLanguage(repr.language_tag, "sentence_structure");
      grm.ok()) {
    repr.applicable_grammar = std::move(grm.value);
  }
  if (auto sp = grammar_mgr_.GetSentencePatterns(repr.language_tag); sp.ok()) {
    repr.sentence_patterns = std::move(sp.value);
  }

  // 7. Intent Understanding (pragmatics-aware, distinguishes indirect requests from questions)
  if (auto intent_res = intent_mgr_.ClassifyText(repr.normalized_text, repr.language_tag);
      intent_res.ok()) {
    repr.detected_intent = std::move(intent_res.value);
  }

  // 8. Pragmatics cues
  if (auto prg = response_mgr_.GetPragmatics(repr.language_tag); prg.ok()) {
    repr.pragmatic_cues = std::move(prg.value);
  }

  // 9. Context & Ambiguity Resolution
  const std::string prior = prior_turns.empty() ? "" : prior_turns.back();
  if (auto ctx = context_mgr_.ResolveReferenceHint(prior, repr.normalized_text); ctx.ok()) {
    if (!ctx.value.disambiguation_question.empty() && prior.empty()) {
      repr.is_ambiguous = true;
      repr.clarification_question = ctx.value.disambiguation_question;
    }
    repr.resolved_context = std::move(ctx.value);
  } else {
    // Check polysemous terms in absence of disambiguating context
    for (const auto& sem : repr.semantic_relations) {
      if (sem.relation_type == "polysemy" && prior.empty() &&
          repr.lexical_matches.size() <= 3U) {
        repr.is_ambiguous = true;
        repr.clarification_question =
            "Could you clarify which meaning of '" + sem.source_term + "' you intend?";
        break;
      }
    }
  }

  return core::Result<StructuredLanguageRepresentation>::Ok(std::move(repr));
}

core::Status LanguageUnderstandingPipeline::ValidateCandidateResponse(
    const StructuredLanguageRepresentation& input_repr, std::string_view candidate_text,
    std::string_view previous_response) {
  auto base_st = base_engine_.ValidateOutputStructure(candidate_text, input_repr.detected_language);
  if (!base_st.ok()) {
    return base_st;
  }
  if (!previous_response.empty() && candidate_text == previous_response) {
    return core::Status::Error(core::ErrorCode::RuleViolation,
                               "Repeated identical response when variation is expected");
  }
  // If user input is Devanagari Hindi, ensure response is not purely empty of expected content
  // and does not leak raw internal token markers.
  if (candidate_text.find("<bos>") != std::string_view::npos ||
      candidate_text.find("<unk>") != std::string_view::npos) {
    return core::Status::Error(core::ErrorCode::RuleViolation,
                               "Internal tokenizer marker leaked into output");
  }
  return core::Status::Ok();
}

}  // namespace friday::language
