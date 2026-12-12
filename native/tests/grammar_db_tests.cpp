#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "friday/database/database_manager.hpp"
#include "friday/database/db_types.hpp"
#include "friday/database/domain_managers.hpp"
#include "friday/database/hbin_database_io.hpp"
#include "friday/dataset_pipeline/dataset_pipeline.hpp"
#include "friday/hbin/hbin_format.hpp"
#include "friday/tokenizer/unicode_processor.hpp"

namespace {

void Expect(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "[FAIL] " << msg << "\n";
    std::exit(1);
  }
}

void Pass(int num, const std::string& name) {
  std::cout << "[PASS] Test #" << num << ": " << name << "\n";
}

std::filesystem::path CopyDirToTemp(const std::filesystem::path& src, const std::string& tag) {
  const auto tmp = std::filesystem::path("/tmp") / ("friday_grammar_test_" + tag);
  std::filesystem::remove_all(tmp);
  std::filesystem::create_directories(tmp);
  std::filesystem::copy(src, tmp, std::filesystem::copy_options::recursive);
  return tmp;
}

bool ContainsGrammarId(const std::vector<friday::database::GrammarRecord>& recs,
                       const std::string& id) {
  for (const auto& r : recs) {
    if (r.grammar_id == id) return true;
  }
  return false;
}

bool ContainsRelationType(const std::vector<friday::grammar::GrammaticalRelation>& rels,
                          const std::string& rel_type) {
  for (const auto& r : rels) {
    if (r.relation_type == rel_type) return true;
  }
  return false;
}

bool ContainsReason(const std::vector<friday::dataset_pipeline::RejectedGrammarRecord>& recs,
                    const std::string& reason) {
  for (const auto& r : recs) {
    if (r.reason == reason) return true;
  }
  return false;
}

friday::database::ProvenanceRecord MakeTestProv() {
  return friday::database::ProvenanceRecord{
      .source_id = "SRC-GRAM-TEST",
      .source_name = "Grammar Unit Test",
      .source_url = "unit-test",
      .license = "CC0-1.0",
      .retrieval_date = "2026-12-12",
      .version = "1.0",
      .verified_linguistic = true,
  };
}

friday::database::LexicalRecord MakeTestLex(const std::string& wid = "LEX-T-001") {
  friday::database::LexicalRecord l{};
  l.word_id = wid;
  l.original_word = "book";
  l.canonical = "book";
  l.normalized = "book";
  l.language = "en";
  l.script = "Latin";
  l.pos = "noun";
  l.primary_meaning = "written work";
  l.source_id = "SRC-GRAM-TEST";
  l.verified = true;
  l.schema_version = 2;
  return l;
}

friday::database::MorphologyRecord MakeTestMorph(const std::string& mid = "MRP-T-001") {
  friday::database::MorphologyRecord m{};
  m.morph_id = mid;
  m.language = "en";
  m.script = "Latin";
  m.morph_type = "inflection";
  m.morpheme = "-s";
  m.base_form = "book";
  m.lemma = "book";
  m.transformed_form = "books";
  m.inflected_form = "books";
  m.pos = "noun";
  m.morph_category = "plural";
  m.base_word_id = "LEX-T-001";
  m.source_id = "SRC-GRAM-TEST";
  m.verified = true;
  m.schema_version = 2;
  return m;
}

friday::database::GrammarRecord MakeBaseGrammar(const std::string& id = "GRM-T-001") {
  friday::database::GrammarRecord g{};
  g.grammar_id = id;
  g.language = "en";
  g.script = "Latin";
  g.category = "grammatical_agreement";
  g.subcategory = "unit_test_rule";
  g.title = "Unit Test Agreement Rule";
  g.rule_statement = "Singular subject agrees with singular verb form.";
  g.structure_pattern = "[Subj_sg] + [Verb_sg]";
  g.applicable_pos = {"noun", "verb"};
  g.required_features = {"number=sg"};
  g.word_order_constraints = "Subject precedes finite verb.";
  g.agreement_conditions = "Person and number match.";
  g.positive_example = "The student writes clear notes.";
  g.positive_examples = {"The student writes clear notes."};
  g.negative_example = "The student write clear notes.";
  g.negative_examples = {"The student write clear notes."};
  g.correction_example = "The student writes clear notes.";
  g.exception_note = "Modals do not take -s.";
  g.exception_cases = {"Modals do not take -s."};
  g.vocabulary_dependencies = {"LEX-T-001"};
  g.morphology_dependencies = {"MRP-T-001"};
  g.source_id = "SRC-GRAM-TEST";
  g.verified = true;
  g.verification_status = "verified";
  g.confidence = 1.0F;
  g.schema_version = 2;
  return g;
}

friday::database::SentencePatternRecord MakeBasePattern(const std::string& id = "SNT-T-001") {
  friday::database::SentencePatternRecord p{};
  p.pattern_id = id;
  p.language = "en";
  p.script = "Latin";
  p.sentence_type = "statement";
  p.pattern_template = "[Subj] + [Verb] + [Obj].";
  p.word_order = "SVO";
  p.phrase_structures = {"NP(Subj)", "VP(Verb+Obj)"};
  p.clause_structure = "single_independent";
  p.subject_predicate_pattern = "Subj -> Verb -> Obj";
  p.agreement_rules = {"Subject agrees with Verb"};
  p.word_order_rules = "Subject before Verb before Object.";
  p.dependency_notes = "Standard declarative frame.";
  p.related_grammar_ids = {"GRM-T-001"};
  p.example = "The student writes notes.";
  p.examples = {"The student writes notes."};
  p.equivalent_concept_id = "CON-TEST";
  p.source_id = "SRC-GRAM-TEST";
  p.verification_status = "verified";
  p.confidence = 1.0F;
  p.is_synthetic = false;
  p.schema_version = 2;
  return p;
}

}  // namespace

int main(int argc, char** argv) {
  const std::filesystem::path db_root = (argc >= 2) ? argv[1] : "DATABASE";
  const std::filesystem::path conv_root = db_root / "CONVERSATIONAL";
  const std::filesystem::path src_root = db_root / "SOURCE_DATA";

  friday::database::DatabaseManager db(16, 64 * 1024);
  const auto init_st = db.Initialize(conv_root);
  Expect(init_st.ok(), "DatabaseManager initialize failed: " + init_st.message);

  friday::grammar::GrammarManager grammar_mgr(db);
  friday::vocabulary::VocabularyManager vocab_mgr(db);
  friday::morphology::MorphologyManager morph_mgr(db);

  // Test #1: Language counts & backward-compatible baseline tests
  {
    const auto counts = grammar_mgr.GetLanguageCounts();
    std::cout << "[INFO] Grammar counts: rules=" << counts.total_rules
              << " en=" << counts.english_rules
              << " hi=" << counts.hindi_rules
              << " hinglish=" << counts.hinglish_rules
              << " patterns=" << counts.total_patterns << "\n";
    Expect(counts.english_rules >= 90, "Expected >=90 English grammar rules");
    Expect(counts.hindi_rules >= 80, "Expected >=80 Hindi grammar rules");
    Expect(counts.hinglish_rules >= 60, "Expected >=60 Hinglish grammar rules");
    Expect(counts.total_rules >= 230, "Expected >=230 total grammar rules");
    Expect(counts.total_patterns >= 60, "Expected >=60 total sentence patterns");

    auto g_hi_post = grammar_mgr.GetRulesForLanguage("hi", "postpositions");
    Expect(g_hi_post.ok() && !g_hi_post.value.empty() &&
               g_hi_post.value[0].grammar_id == "GRM-HI-006",
           "Baseline Hindi postposition GRM-HI-006 order preserved");

    auto s_en = grammar_mgr.GetSentencePatterns("en", "question");
    auto s_hi = grammar_mgr.GetSentencePatterns("hi", "question");
    auto s_hg = grammar_mgr.GetSentencePatterns("hinglish", "question");
    Expect(s_en.ok() && !s_en.value.empty() && s_en.value[0].pattern_id == "SNT-001",
           "Baseline EN question SNT-001 preserved");
    Expect(s_hi.ok() && !s_hi.value.empty() && s_hi.value[0].pattern_id == "SNT-002",
           "Baseline HI question SNT-002 preserved");
    Expect(s_hg.ok() && !s_hg.value.empty() && s_hg.value[0].pattern_id == "SNT-003",
           "Baseline HG question SNT-003 preserved");
    Pass(1, "Multilingual counts & backward-compatible retrieval preserved");
  }

  // Test #2: English grammar syntactic relations, agreement, voice, mood & error detection
  {
    auto ditrans = grammar_mgr.AnalyzeGrammaticalRelations("She gave me a clear book.", "en");
    Expect(ditrans.ok() && ditrans.value.valid_structure,
           "Valid ditransitive English sentence recognized");
    Expect(ContainsRelationType(ditrans.value.relations, "subject") &&
               ContainsRelationType(ditrans.value.relations, "verb") &&
               ContainsRelationType(ditrans.value.relations, "indirect_object") &&
               ContainsRelationType(ditrans.value.relations, "direct_object"),
           "Ditransitive relations (Subj, Verb, IO, DO) extracted");

    auto passive = grammar_mgr.ValidateSentenceStructure(
        "The grammar rules were verified by the team.", "en");
    Expect(passive.ok() && passive.value.valid_structure &&
               passive.value.detected_word_order == "SVO_Passive",
           "English passive voice SVO_Passive detected");

    auto good_q = grammar_mgr.ValidateSentenceStructure("Did she write the notes clearly?", "en");
    Expect(good_q.ok() && good_q.value.valid_structure &&
               good_q.value.detected_sentence_type == "question" &&
               good_q.value.detected_word_order == "SVO_Inverted",
           "English inverted did-question validated");

    auto bad_q = grammar_mgr.CheckAgreement("Did she wrote the notes?", "en");
    Expect(bad_q.ok() && !bad_q.value.valid_structure && !bad_q.value.agreement_passed &&
               !bad_q.value.structural_issues.empty(),
           "'Did she wrote' double inflection detected as invalid");

    auto bad_sv1 = grammar_mgr.CheckAgreement("He go to school.", "en");
    auto bad_sv2 = grammar_mgr.CheckAgreement("They goes home.", "en");
    Expect(bad_sv1.ok() && !bad_sv1.value.agreement_passed, "'He go' 3sg agreement mismatch caught");
    Expect(bad_sv2.ok() && !bad_sv2.value.agreement_passed, "'They goes' plural mismatch caught");

    auto bad_conj = grammar_mgr.ValidateSentenceStructure("Although it failed, but we fixed it.", "en");
    Expect(bad_conj.ok() && !bad_conj.value.valid_structure,
           "Paired 'Although ... but' clause error detected");

    Pass(2, "English syntactic relations, voice, mood & error detection");
  }

  // Test #3: Hindi Devanagari agreement, ergative 'ने', blocked 'ने+को', oblique & honorifics
  {
    auto ok_hi = grammar_mgr.ValidateSentenceStructure("सीता किताब पढ़ रही है।", "hi");
    Expect(ok_hi.ok() && ok_hi.value.valid_structure && ok_hi.value.agreement_passed &&
               ok_hi.value.detected_script == "Devanagari" &&
               ok_hi.value.detected_word_order == "SOV",
           "Valid Hindi feminine SOV sentence validated");

    auto bad_hi_fem = grammar_mgr.CheckAgreement("लड़की किताब पढ़ रहा है।", "hi");
    Expect(bad_hi_fem.ok() && !bad_hi_fem.value.agreement_passed,
           "Hindi feminine subject with masculine verb 'रहा है' rejected");

    auto ok_erg = grammar_mgr.CheckAgreement("राम ने किताब पढ़ी।", "hi");
    Expect(ok_erg.ok() && ok_erg.value.valid_structure &&
               ok_erg.value.detected_word_order == "SOV_Ergative",
           "Hindi ergative 'ने' agreeing with unmarked feminine object 'किताब' validated");

    auto bad_erg = grammar_mgr.CheckAgreement("राम ने किताब पढ़ा।", "hi");
    Expect(bad_erg.ok() && !bad_erg.value.agreement_passed,
           "Hindi ergative 'ने' masculine verb mismatch on feminine object caught");

    auto ok_neutral = grammar_mgr.CheckAgreement("मैंने किताबों को पढ़ा।", "hi");
    Expect(ok_neutral.ok() && ok_neutral.value.valid_structure,
           "Hindi neutral masc sg default when both 'ने' and 'को' appear");

    auto bad_neutral = grammar_mgr.CheckAgreement("मैंने किताबों को पढ़ीं।", "hi");
    Expect(bad_neutral.ok() && !bad_neutral.value.agreement_passed,
           "Hindi 'ने + को' plural-fem verb mismatch caught");

    auto bad_oblique = grammar_mgr.ValidateSentenceStructure("लड़का ने कमरा में किताब रखी।", "hi");
    Expect(bad_oblique.ok() && !bad_oblique.value.agreement_passed,
           "Hindi oblique singular '-आ -> -ए' violation before postposition caught");

    auto bad_hon = grammar_mgr.CheckAgreement("आप कब आएगा?", "hi");
    Expect(bad_hon.ok() && !bad_hon.value.agreement_passed,
           "Hindi honorific 'आप' vs singular 'आएगा' mismatch caught");

    Pass(3, "Hindi Devanagari agreement, ergative split, oblique & honorific validation");
  }

  // Test #4: Hinglish code-switching, light verbs, postpositions on English stems & errors
  {
    auto ok_hg = grammar_mgr.ValidateSentenceStructure(
        "Main kal meeting attend karunga.", "hinglish");
    Expect(ok_hg.ok() && ok_hg.value.valid_structure &&
               ok_hg.value.detected_word_order == "SOV_Mixed",
           "Valid Hinglish light-verb SOV_Mixed sentence validated");

    auto bad_hg_verb = grammar_mgr.CheckAgreement(
        "Main kal meeting attended karunga.", "hinglish");
    Expect(bad_hg_verb.ok() && !bad_hg_verb.value.agreement_passed,
           "Inflected English verb '*attended karunga' caught");

    auto bad_hg_prep = grammar_mgr.ValidateSentenceStructure(
        "In phone mein file save kar di.", "hinglish");
    Expect(bad_hg_prep.ok() && !bad_hg_prep.value.valid_structure &&
               !bad_hg_prep.value.word_order_valid,
           "Doubled adposition 'in phone mein' caught");

    auto bad_hg_erg = grammar_mgr.CheckAgreement("Maine file check kiya.", "hinglish");
    Expect(bad_hg_erg.ok() && !bad_hg_erg.value.agreement_passed,
           "Hinglish feminine loan noun ergative 'file ... kiya' mismatch caught");

    auto ok_hg_erg = grammar_mgr.CheckAgreement("Maine file check ki.", "hinglish");
    Expect(ok_hg_erg.ok() && ok_hg_erg.value.valid_structure,
           "Hinglish feminine loan noun ergative 'Maine file check ki' validated");

    auto bad_hg_neg = grammar_mgr.ValidateSentenceStructure(
        "Don't screen touch mat karo.", "hinglish");
    Expect(bad_hg_neg.ok() && !bad_hg_neg.value.valid_structure,
           "Hinglish doubled negation 'don't ... mat' caught");

    Pass(4, "Hinglish code-switching, light-verb, postposition & concord validation");
  }

  // Test #5: Cross-layer integration with VocabularyManager & MorphologyManager
  {
    auto analysis = grammar_mgr.AnalyzeGrammaticalRelations("She writes books clearly.", "en");
    Expect(analysis.ok() && !analysis.value.linked_word_ids.empty() &&
               !analysis.value.linked_morph_ids.empty(),
           "AnalyzeGrammaticalRelations links LEX-* and MRP-* IDs");
    Expect(!analysis.value.applicable_rules.empty(),
           "Applicable grammar rules returned for English sentence");
    for (const auto& wid : analysis.value.linked_word_ids) {
      Expect(vocab_mgr.LookupByWordId(wid).ok(), "Linked LEX ID resolves: " + wid);
    }
    for (const auto& mid : analysis.value.linked_morph_ids) {
      Expect(morph_mgr.LookupByMorphId(mid).ok(), "Linked MRP ID resolves: " + mid);
    }
    Pass(5, "Bidirectional Vocabulary <-> Morphology <-> Grammar linking");
  }

  // Test #6: Extended Lookup APIs (by ID, category, subcategory, pattern, related rules)
  {
    auto r_en = grammar_mgr.LookupGrammarRule("GRM-EN-026");
    Expect(r_en.ok() && r_en.value.category == "verbs" && r_en.value.schema_version == 2,
           "LookupGrammarRule GRM-EN-026 succeeds");

    auto s_en = grammar_mgr.LookupSentencePattern("SNT-011");
    Expect(s_en.ok() && s_en.value.sentence_type == "question" && s_en.value.schema_version == 2,
           "LookupSentencePattern SNT-011 succeeds");

    auto by_cat = grammar_mgr.LookupByCategory("ergative_ne_object_agreement", "hi");
    Expect(by_cat.ok() && ContainsGrammarId(by_cat.value, "GRM-HI-022"),
           "LookupByCategory supports subcategory lookup");

    auto by_pat = grammar_mgr.LookupByPattern("karna", "hinglish");
    Expect(by_pat.ok() && ContainsGrammarId(by_pat.value, "GRM-HG-002"),
           "LookupByPattern retrieves Hinglish light-verb rules via lookup index");

    auto rel_grm = grammar_mgr.GetRelatedRules("GRM-EN-026");
    Expect(rel_grm.ok() && !rel_grm.value.empty(), "GetRelatedRules expands linked rules");

    auto rel_snt = grammar_mgr.GetRelatedRules("SNT-011");
    Expect(rel_snt.ok() && ContainsGrammarId(rel_snt.value, "GRM-EN-044"),
           "GetRelatedRules resolves SNT-* -> GRM-* links");

    Pass(6, "LookupGrammarRule, LookupSentencePattern, Category, Pattern & RelatedRules");
  }

  // Test #7: Unicode validation & NFC/Nukta normalization
  {
    auto mal = grammar_mgr.ValidateSentenceStructure(std::string("Bad\xFF\xFEtext"), "en");
    Expect(mal.ok() && !mal.value.valid_structure && mal.value.used_fallback,
           "Malformed UTF-8 rejected safely without crash");

    const std::string raw_hi = "  \xE0\xA4\xB2\xE0\xA4\xA1\xE0\xA4\xBC\xE0\xA4\x95\xE0\xA5\x80   किताब   पढ़ रही है।  ";
    auto norm_hi = grammar_mgr.ValidateSentenceStructure(raw_hi, "hi");
    Expect(norm_hi.ok() && norm_hi.value.sentence == raw_hi &&
               norm_hi.value.normalized_sentence.find("  ") == std::string::npos,
           "Devanagari nukta & extra spaces normalized while preserving original sentence");
    Pass(7, "Unicode UTF-8 rejection & NFC/nukta normalization");
  }

  // Test #8: GrammarValidator rejection matrix (rules)
  {
    const auto prov = std::vector<friday::database::ProvenanceRecord>{MakeTestProv()};
    const auto vocab = std::vector<friday::database::LexicalRecord>{MakeTestLex()};
    const auto morph = std::vector<friday::database::MorphologyRecord>{MakeTestMorph()};

    auto r_bad_utf = MakeBaseGrammar("GRM-BAD-UTF");
    r_bad_utf.title = std::string("Bad\xFFTitle");

    auto r_bad_ver = MakeBaseGrammar("GRM-BAD-VER");
    r_bad_ver.schema_version = 99;

    auto r_bad_conf = MakeBaseGrammar("GRM-BAD-CONF");
    r_bad_conf.confidence = 1.5F;

    auto r_bad_prov = MakeBaseGrammar("GRM-BAD-PROV");
    r_bad_prov.source_id = "SRC-MISSING";

    auto r_bad_script = MakeBaseGrammar("GRM-BAD-SCR");
    r_bad_script.language = "en";
    r_bad_script.positive_example = "यह हिंदी वाक्य है।";
    r_bad_script.positive_examples = {"यह हिंदी वाक्य है।"};

    auto r_bad_ex = MakeBaseGrammar("GRM-BAD-EX");
    r_bad_ex.positive_example = "She plays chess.";
    r_bad_ex.negative_example = "She plays chess.";

    auto r_bad_lex = MakeBaseGrammar("GRM-BAD-LEX");
    r_bad_lex.vocabulary_dependencies = {"LEX-DOES-NOT-EXIST"};

    auto r_bad_mrp = MakeBaseGrammar("GRM-BAD-MRP");
    r_bad_mrp.morphology_dependencies = {"MRP-DOES-NOT-EXIST"};

    auto r_bad_grm = MakeBaseGrammar("GRM-BAD-GRM");
    r_bad_grm.subcategory = "bad_grm_fk";
    r_bad_grm.title = "Broken Grammar FK Rule";
    r_bad_grm.related_rule_ids = {"GRM-DOES-NOT-EXIST"};

    auto r_cyc_a = MakeBaseGrammar("GRM-CYC-A");
    r_cyc_a.subcategory = "cyc_a";
    r_cyc_a.title = "Cyclic Rule A";
    r_cyc_a.related_rule_ids = {"GRM-CYC-B"};

    auto r_cyc_b = MakeBaseGrammar("GRM-CYC-B");
    r_cyc_b.subcategory = "cyc_b";
    r_cyc_b.title = "Cyclic Rule B";
    r_cyc_b.related_rule_ids = {"GRM-CYC-A"};

    auto r_ok1 = MakeBaseGrammar("GRM-OK-1");
    auto r_dup_id = MakeBaseGrammar("GRM-OK-1");
    auto r_dup_sem = MakeBaseGrammar("GRM-OK-DUPSEM");

    auto r_conflict = MakeBaseGrammar("GRM-CONFLICT");
    r_conflict.title = "Contradictory Unit Test Agreement Rule";
    r_conflict.rule_statement = "Singular subject MUST NOT use -s verb form.";
    r_conflict.positive_example = "The student write clear notes.";
    r_conflict.positive_examples = {"The student write clear notes."};
    r_conflict.negative_example = "The student writes clear notes.";
    r_conflict.negative_examples = {"The student writes clear notes."};

    std::vector<friday::database::GrammarRecord> batch = {
        r_ok1,       r_bad_utf, r_bad_ver, r_bad_conf, r_bad_prov, r_bad_script,
        r_bad_ex,    r_bad_lex, r_bad_mrp, r_bad_grm,  r_cyc_a,    r_cyc_b,
        r_dup_id,    r_dup_sem, r_conflict,
    };

    const auto rep = friday::dataset_pipeline::GrammarValidator::ValidateRules(
        batch, vocab, morph, prov);
    Expect(rep.accepted == 1 && batch.size() == 1 && batch[0].grammar_id == "GRM-OK-1",
           "Validator accepted only the single valid clean rule");
    Expect(rep.duplicates_removed == 2, "Detected duplicate ID and semantic duplicate");
    Expect(rep.conflicting_rules >= 1, "Detected conflicting contradictory rule");
    Expect(rep.circular_references >= 2, "Detected cyclic related_rule_ids A<->B");
    Expect(rep.broken_references >= 3, "Detected broken LEX/MRP/GRM FKs");
    Expect(ContainsReason(rep.rejected_records, "INVALID_UTF8_OR_MALFORMED_UNICODE"), "Reason UTF8");
    Expect(ContainsReason(rep.rejected_records, "UNSUPPORTED_SCHEMA_VERSION"), "Reason Schema");
    Expect(ContainsReason(rep.rejected_records, "INVALID_CONFIDENCE_RANGE"), "Reason Confidence");
    Expect(ContainsReason(rep.rejected_records, "MISSING_OR_UNVERIFIED_PROVENANCE"), "Reason Provenance");
    Expect(ContainsReason(rep.rejected_records, "SCRIPT_LANGUAGE_MISMATCH"), "Reason Script");
    Expect(ContainsReason(rep.rejected_records, "CONFLICTING_POSITIVE_NEGATIVE_EXAMPLE"), "Reason Examples");
    Expect(ContainsReason(rep.rejected_records, "BROKEN_LEXICAL_REFERENCE"), "Reason LEX FK");
    Expect(ContainsReason(rep.rejected_records, "BROKEN_MORPHOLOGY_REFERENCE"), "Reason MRP FK");
    Expect(ContainsReason(rep.rejected_records, "BROKEN_GRAMMAR_REFERENCE"), "Reason GRM FK");
    Expect(ContainsReason(rep.rejected_records, "CIRCULAR_RELATED_RULE_REFERENCE"), "Reason Cycle");
    Expect(ContainsReason(rep.rejected_records, "CONFLICTING_GRAMMAR_RULE"), "Reason Conflict");

    Pass(8, "GrammarValidator rejection matrix (UTF-8, FKs, cycles, duplicates, conflicts)");
  }

  // Test #9: SentencePattern validation matrix
  {
    const auto prov = std::vector<friday::database::ProvenanceRecord>{MakeTestProv()};
    const auto rules = std::vector<friday::database::GrammarRecord>{MakeBaseGrammar("GRM-T-001")};
    auto p_ok = MakeBasePattern("SNT-OK-1");
    auto p_dup = MakeBasePattern("SNT-DUP-1");
    auto p_bad_fk = MakeBasePattern("SNT-BAD-FK");
    p_bad_fk.related_grammar_ids = {"GRM-NOPE"};
    auto p_bad_utf = MakeBasePattern("SNT-BAD-UTF");
    p_bad_utf.pattern_template = std::string("Bad\xFFPattern");

    std::vector<friday::database::SentencePatternRecord> pats = {
        p_ok, p_dup, p_bad_fk, p_bad_utf,
    };
    const auto rep = friday::dataset_pipeline::GrammarValidator::ValidatePatterns(pats, rules, prov);
    Expect(rep.accepted == 1 && pats.size() == 1 && pats[0].pattern_id == "SNT-OK-1",
           "SentencePattern validator accepted valid unique pattern only");
    Expect(rep.duplicates_removed == 1, "Duplicate sentence pattern removed");
    Expect(ContainsReason(rep.rejected_records, "BROKEN_GRAMMAR_REFERENCE"), "Broken GRM FK on pattern");
    Expect(ContainsReason(rep.rejected_records, "INVALID_UTF8_OR_MALFORMED_UNICODE"), "Bad UTF-8 on pattern");
    Pass(9, "SentencePattern validator matrix & deduplication");
  }

  // Test #10: HBIN V2 binary round-trip for GrammarRecord, SentencePatternRecord & GrammarLookupEntry
  {
    const auto g_in = MakeBaseGrammar("GRM-RT-001");
    const auto enc_g = friday::database::HbinDatabaseCodec::EncodeGrammar(g_in);
    Expect(enc_g.ok() && !enc_g.value.empty(), "Grammar V2 encoded cleanly");
    const auto dec_g = friday::database::HbinDatabaseCodec::DecodeGrammar(enc_g.value);
    Expect(dec_g.ok() && dec_g.value.grammar_id == g_in.grammar_id &&
               dec_g.value.subcategory == g_in.subcategory &&
               dec_g.value.applicable_pos == g_in.applicable_pos &&
               dec_g.value.vocabulary_dependencies == g_in.vocabulary_dependencies &&
               dec_g.value.morphology_dependencies == g_in.morphology_dependencies &&
               dec_g.value.schema_version == 2U,
           "Grammar V2 binary round-trip lossless");

    const auto p_in = MakeBasePattern("SNT-RT-001");
    const auto enc_p = friday::database::HbinDatabaseCodec::EncodeSentencePattern(p_in);
    Expect(enc_p.ok() && !enc_p.value.empty(), "SentencePattern V2 encoded cleanly");
    const auto dec_p = friday::database::HbinDatabaseCodec::DecodeSentencePattern(enc_p.value);
    Expect(dec_p.ok() && dec_p.value.pattern_id == p_in.pattern_id &&
               dec_p.value.phrase_structures == p_in.phrase_structures &&
               dec_p.value.agreement_rules == p_in.agreement_rules &&
               dec_p.value.related_grammar_ids == p_in.related_grammar_ids &&
               dec_p.value.schema_version == 2U,
           "SentencePattern V2 binary round-trip lossless");

    friday::database::GrammarLookupEntry gl_in{
        .lookup_key = "grammatical_agreement",
        .match_kind = "category",
        .language = "en",
        .record_ids = {"GRM-EN-001", "GRM-EN-014"},
    };
    const auto enc_gl = friday::database::HbinDatabaseCodec::EncodeGrammarLookupEntry(gl_in);
    Expect(enc_gl.ok(), "GrammarLookupEntry encoded");
    const auto dec_gl = friday::database::HbinDatabaseCodec::DecodeGrammarLookupEntry(enc_gl.value);
    Expect(dec_gl.ok() && dec_gl.value.lookup_key == gl_in.lookup_key &&
               dec_gl.value.record_ids == gl_in.record_ids,
           "GrammarLookupEntry round-trip lossless");

    Pass(10, "HBIN V2 Grammar, SentencePattern & GrammarLookupEntry round-trip");
  }

  // Test #11: Schema v1 backward compatibility & SchemaMigrationManager v1 -> v2 migration
  {
    const auto g_in = MakeBaseGrammar("GRM-V1-001");
    const auto enc_v1 = friday::database::HbinDatabaseCodec::EncodeGrammarV1(g_in);
    Expect(enc_v1.ok() && !enc_v1.value.empty(), "EncodeGrammarV1 succeeds");
    const auto dec_v1 = friday::database::HbinDatabaseCodec::DecodeGrammar(enc_v1.value);
    Expect(dec_v1.ok() && dec_v1.value.grammar_id == "GRM-V1-001" &&
               dec_v1.value.schema_version == 1U &&
               !dec_v1.value.positive_examples.empty(),
           "DecodeGrammar cleanly decodes V1 block");

    const auto mig_g = db.migration_manager().MigrateGrammarBlockV1ToV2(enc_v1.value);
    Expect(mig_g.ok(), "MigrateGrammarBlockV1ToV2 succeeds");
    const auto dec_mig_g = friday::database::HbinDatabaseCodec::DecodeGrammar(mig_g.value);
    Expect(dec_mig_g.ok() && dec_mig_g.value.schema_version == 2U &&
               dec_mig_g.value.grammar_id == "GRM-V1-001",
           "Migrated V2 Grammar block decodes cleanly");

    const auto p_in = MakeBasePattern("SNT-V1-001");
    const auto enc_pv1 = friday::database::HbinDatabaseCodec::EncodeSentencePatternV1(p_in);
    Expect(enc_pv1.ok() && !enc_pv1.value.empty(), "EncodeSentencePatternV1 succeeds");
    const auto mig_p =
        db.migration_manager().MigrateSentencePatternBlockV1ToV2(enc_pv1.value);
    Expect(mig_p.ok(), "MigrateSentencePatternBlockV1ToV2 succeeds");
    const auto dec_mig_p = friday::database::HbinDatabaseCodec::DecodeSentencePattern(mig_p.value);
    Expect(dec_mig_p.ok() && dec_mig_p.value.schema_version == 2U &&
               dec_mig_p.value.pattern_id == "SNT-V1-001",
           "Migrated V2 SentencePattern block decodes cleanly");

    Pass(11, "HBIN V1 backward compatibility & V1->V2 migration");
  }

  // Test #12: CRC32 & SHA-256 tamper detection on GRAMMAR shard
  {
    const auto temp_db = CopyDirToTemp(conv_root, "corrupt");
    const auto target = temp_db / "GRAMMAR" / "grammatical_agreement.hbin";
    {
      std::fstream f(target, std::ios::binary | std::ios::in | std::ios::out);
      Expect(f.is_open(), "Open temp GRAMMAR shard");
      f.seekp(-4, std::ios::end);
      char c = 0;
      f.read(&c, 1);
      f.seekp(-4, std::ios::end);
      c = static_cast<char>(c ^ 0x5A);
      f.write(&c, 1);
    }
    friday::database::DatabaseManager bad_db(8, 32 * 1024);
    const auto st = bad_db.Initialize(temp_db);
    Expect(!st.ok(), "Corrupted GRAMMAR HBIN file detected by integrity verifier");
    std::filesystem::remove_all(temp_db);
    Pass(12, "CRC32 & SHA-256 tamper detection on GRAMMAR HBIN");
  }

  // Test #13: Bounded LRU cache, < 1 MB RAM & lookup cache invalidation
  {
    grammar_mgr.InvalidateLookupCache();
    auto r = grammar_mgr.LookupByCategory("tenses", "en");
    Expect(r.ok() && !r.value.empty(), "Lookup after cache invalidation succeeds");
    const auto stats = db.GetStats();
    std::cout << "[INFO] Grammar LRU cache entries=" << stats.cache_entries
              << " hits=" << stats.cache_hits
              << " misses=" << stats.cache_misses
              << " ram_est_bytes=" << stats.estimated_ram_bytes << "\n";
    Expect(stats.cache_entries <= 16U, "Bounded LRU cache respects capacity=16");
    Expect(stats.estimated_ram_bytes < 1048576ULL,
           "Estimated RAM stays strictly < 1 MB");
    Pass(13, "Lazy lookup index, bounded LRU cache & < 1 MB RAM budget");
  }

  // Test #14: Transactional WAL IncrementalImportGrammar & rollback preservation
  {
    const auto temp_db = CopyDirToTemp(conv_root, "wal");

    // 14a: Positive incremental import
    auto good_rule = MakeBaseGrammar("GRM-TEST-901");
    good_rule.source_id = "SRC-GRAM-EN-01";
    good_rule.vocabulary_dependencies = {"LEX-EN-0032"};
    good_rule.morphology_dependencies = {"MRP-EN-0101"};
    auto good_pat = MakeBasePattern("SNT-TEST-901");
    good_pat.source_id = "SRC-GRAM-EN-01";
    good_pat.related_grammar_ids = {"GRM-TEST-901"};

    const auto inc_ok = friday::dataset_pipeline::GrammarPipeline::IncrementalImport(
        src_root, temp_db, {good_rule}, {good_pat}, "TX-GRM-OK");
    Expect(inc_ok.ok() && inc_ok.value.accepted == 2U,
           "IncrementalImportGrammar committed rule & pattern cleanly");

    friday::database::DatabaseManager db2(16, 64 * 1024);
    Expect(db2.Initialize(temp_db).ok(), "Reloaded DB after WAL commit passes integrity");
    friday::grammar::GrammarManager gm2(db2);
    friday::vocabulary::VocabularyManager vm2(db2);
    Expect(gm2.LookupGrammarRule("GRM-TEST-901").ok(), "Committed GRM-TEST-901 readable");
    Expect(gm2.LookupSentencePattern("SNT-TEST-901").ok(), "Committed SNT-TEST-901 readable");
    Expect(vm2.LookupWord("water", "en").ok(), "Untouched VOCABULARY preserved intact");

    // 14b: Rejected batch must roll back cleanly via snapshot
    auto bad_rule = MakeBaseGrammar("GRM-TEST-BAD");
    bad_rule.source_id = "SRC-UNTRUSTED";
    const auto inc_bad = friday::dataset_pipeline::GrammarPipeline::IncrementalImport(
        src_root, temp_db, {bad_rule}, {}, "TX-GRM-BAD");
    Expect(!inc_bad.ok(), "Invalid batch fails and triggers WAL rollback");

    friday::database::DatabaseManager db3(16, 64 * 1024);
    Expect(db3.Initialize(temp_db).ok(), "DB remains valid and consistent after WAL rollback");
    friday::grammar::GrammarManager gm3(db3);
    Expect(gm3.LookupGrammarRule("GRM-TEST-901").ok(), "Prior state preserved across rollback");
    Expect(!gm3.LookupGrammarRule("GRM-TEST-BAD").ok(), "Rejected rule not present after rollback");

    std::filesystem::remove_all(temp_db);
    Pass(14, "Transactional WAL IncrementalImportGrammar & rollback recovery");
  }

  // Test #15: Edge cases (empty, punctuation-only, unseen words)
  {
    auto empty_res = grammar_mgr.ValidateSentenceStructure("", "en");
    Expect(empty_res.ok() && !empty_res.value.valid_structure && empty_res.value.used_fallback,
           "Empty string handled safely");
    auto punct_res = grammar_mgr.ValidateSentenceStructure("... ???", "en");
    Expect(punct_res.ok() && !punct_res.value.valid_structure && punct_res.value.used_fallback,
           "Punctuation-only input handled safely");
    auto unseen_res = grammar_mgr.AnalyzeGrammaticalRelations("Blorptastic widgets gleam.", "en");
    Expect(unseen_res.ok() && !unseen_res.value.relations.empty(),
           "Unseen tokens still receive heuristic grammatical relation analysis");
    Pass(15, "Edge cases (empty, punctuation-only & unseen words)");
  }

  // Test #16: Latency benchmark (lookup + validation)
  {
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 600; ++i) {
      const auto r = grammar_mgr.LookupByCategory(
          (i % 3 == 0) ? "grammatical_agreement" : ((i % 3 == 1) ? "postpositions" : "tenses"),
          (i % 3 == 0) ? "en" : ((i % 3 == 1) ? "hi" : "hinglish"), 5);
      Expect(r.ok() && !r.value.empty(), "Benchmark LookupByCategory succeeded");
    }
    const auto t1 = std::chrono::steady_clock::now();
    for (int i = 0; i < 150; ++i) {
      const char* s = (i % 3 == 0) ? "She gave me a clear book."
                    : (i % 3 == 1) ? "सीता किताब पढ़ रही है।"
                                   : "Main kal meeting attend karunga.";
      const auto v = grammar_mgr.ValidateSentenceStructure(s);
      Expect(v.ok() && v.value.valid_structure, "Benchmark ValidateSentenceStructure succeeded");
    }
    const auto t2 = std::chrono::steady_clock::now();
    const double lookup_us =
        static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count()) /
        600.0;
    const double analyze_us =
        static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(t2 - t1).count()) /
        150.0;
    std::cout << "[BENCH] 600 LookupByCategory avg=" << lookup_us
              << " us, 150 ValidateSentenceStructure avg=" << analyze_us << " us\n";
    Expect(lookup_us < 5000.0 && analyze_us < 15000.0,
           "Grammar lookup & sentence validation meet offline latency targets");
    Pass(16, "Lookup & sentence analysis latency benchmark");
  }

  std::cout << "ALL 16 GRAMMAR EXPANSION TESTS PASSED!\n";
  return 0;
}
