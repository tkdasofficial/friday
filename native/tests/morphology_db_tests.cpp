#include <algorithm>
#include <chrono>
#include <cstdio>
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
  const auto tmp = std::filesystem::path("/tmp") / ("friday_morph_test_" + tag);
  std::filesystem::remove_all(tmp);
  std::filesystem::create_directories(tmp);
  std::filesystem::copy(src, tmp, std::filesystem::copy_options::recursive);
  return tmp;
}

bool ContainsMorphId(const std::vector<friday::database::MorphologyRecord>& recs,
                     const std::string& id) {
  for (const auto& r : recs) {
    if (r.morph_id == id) return true;
  }
  return false;
}

bool ContainsInflected(const std::vector<friday::database::MorphologyRecord>& recs,
                       const std::string& form) {
  const std::string norm = friday::tokenizer::UnicodeProcessor::Normalize(form).normalized_text;
  const std::string low = friday::tokenizer::UnicodeProcessor::ToLowerAscii(norm);
  for (const auto& r : recs) {
    const std::string inf = r.inflected_form.empty() ? r.transformed_form : r.inflected_form;
    if (inf == norm || friday::tokenizer::UnicodeProcessor::ToLowerAscii(inf) == low) {
      return true;
    }
  }
  return false;
}

bool ContainsLemma(const std::vector<friday::database::MorphologyRecord>& recs,
                   const std::string& lemma) {
  const std::string norm = friday::tokenizer::UnicodeProcessor::Normalize(lemma).normalized_text;
  const std::string low = friday::tokenizer::UnicodeProcessor::ToLowerAscii(norm);
  for (const auto& r : recs) {
    const std::string lem = r.lemma.empty() ? r.base_form : r.lemma;
    if (lem == norm || friday::tokenizer::UnicodeProcessor::ToLowerAscii(lem) == low) {
      return true;
    }
  }
  return false;
}

bool ContainsReason(const std::vector<friday::dataset_pipeline::RejectedMorphologyRecord>& recs,
                    const std::string& reason) {
  for (const auto& r : recs) {
    if (r.reason == reason) return true;
  }
  return false;
}

friday::database::ProvenanceRecord MakeTestProv() {
  return friday::database::ProvenanceRecord{
      .source_id = "SRC-MORPH-TEST",
      .source_name = "Morphology Unit Test",
      .source_url = "unit-test",
      .license = "CC0-1.0",
      .retrieval_date = "2026-12-12",
      .version = "1.0",
      .verified_linguistic = true,
  };
}

friday::database::MorphologyRecord MakeBaseMorph(const std::string& id = "MRP-T-001") {
  friday::database::MorphologyRecord r{};
  r.morph_id = id;
  r.language = "en";
  r.script = "Latin";
  r.morph_type = "inflection";
  r.morpheme = "-s";
  r.root_word = "book";
  r.lemma = "book";
  r.stem = "book";
  r.base_form = "book";
  r.transformed_form = "books";
  r.inflected_form = "books";
  r.normalized_form = "books";
  r.pos = "noun";
  r.morph_category = "plural";
  r.inflection_type = "regular";
  r.suffix = "-s";
  r.grammatical_features = "pos=noun;number=plural";
  r.transformation_rule = "noun+s";
  r.example = "These books are helpful.";
  r.examples = {"These books are helpful."};
  r.source_id = "SRC-MORPH-TEST";
  r.verification_status = "verified";
  r.confidence = 1.0F;
  r.verified = true;
  r.is_synthetic = false;
  r.schema_version = 2;
  return r;
}

}  // namespace

int main(int argc, char** argv) {
  const std::filesystem::path db_root =
      argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path("../DATABASE");
  const auto conv_root = db_root / "CONVERSATIONAL";
  const auto source_root = db_root / "SOURCE_DATA";

  friday::database::DatabaseManager db(16, 64 * 1024);
  const auto init_st = db.Initialize(conv_root);
  Expect(init_st.ok(), "DatabaseManager initialized cleanly: " + init_st.message);

  friday::morphology::MorphologyDatabaseManager mm(db);
  friday::vocabulary::VocabularyManager vm(db);

  // Verify expanded target counts first
  const auto counts = mm.GetLanguageCounts();
  std::cout << "[INFO] Morphology counts: total=" << counts.total
            << " en=" << counts.english
            << " hi=" << counts.hindi
            << " hinglish=" << counts.hinglish
            << " irregular=" << counts.irregular << "\n";
  Expect(counts.english >= 490 && counts.hindi >= 340 && counts.hinglish >= 320 &&
             counts.total >= 1170 && counts.irregular >= 150,
         "Expanded morphology targets met across EN/HI/Hinglish and irregular forms");

  // 1. English regular & irregular morphology, affixes, derivations & compounds
  {
    auto play_forms = mm.GetWordForms("play", "en");
    Expect(play_forms.ok() && ContainsInflected(play_forms.value, "plays") &&
               ContainsInflected(play_forms.value, "played") &&
               ContainsInflected(play_forms.value, "playing"),
           "EN 'play' -> plays, played, playing");

    auto go_forms = mm.GetWordForms("go", "en");
    Expect(go_forms.ok() && ContainsInflected(go_forms.value, "goes") &&
               ContainsInflected(go_forms.value, "went") &&
               ContainsInflected(go_forms.value, "gone") &&
               ContainsInflected(go_forms.value, "going"),
           "EN 'go' -> goes, went, gone, going");

    auto write_forms = mm.GetWordForms("write", "en");
    Expect(write_forms.ok() && ContainsInflected(write_forms.value, "writes") &&
               ContainsInflected(write_forms.value, "wrote") &&
               ContainsInflected(write_forms.value, "written") &&
               ContainsInflected(write_forms.value, "writing") &&
               ContainsInflected(write_forms.value, "writer") &&
               ContainsInflected(write_forms.value, "rewritten"),
           "EN 'write' -> writes, wrote, written, writing, writer, rewritten");

    auto happy_forms = mm.GetWordForms("happy", "en");
    Expect(happy_forms.ok() && ContainsInflected(happy_forms.value, "happier") &&
               ContainsInflected(happy_forms.value, "happiest") &&
               ContainsInflected(happy_forms.value, "happiness"),
           "EN 'happy' -> happier, happiest, happiness");

    auto children = mm.LookupInflectedForm("children", "en");
    Expect(children.ok() && ContainsLemma(children.value, "child") &&
               children.value.front().is_irregular,
           "EN irregular 'children' -> child");

    auto better = mm.LookupInflectedForm("better", "en");
    Expect(better.ok() && ContainsLemma(better.value, "good") && better.value.front().is_irregular,
           "EN suppletive comparative 'better' -> good");

    auto sw = mm.LookupInflectedForm("software", "en");
    Expect(sw.ok() && !sw.value.empty(), "EN compound 'software' indexed");

    Pass(1, "English regular, irregular, affixal, derivational & compound morphology");
  }

  // 2. Hindi Devanagari linguistic morphology
  {
    auto ladka = mm.GetWordForms("लड़का", "hi");
    Expect(ladka.ok() && ContainsInflected(ladka.value, "लड़के") &&
               ContainsInflected(ladka.value, "लड़कों") &&
               ContainsInflected(ladka.value, "लड़की"),
           "HI 'लड़का' -> लड़के, लड़कों, लड़की");

    auto ladki = mm.GetWordForms("लड़की", "hi");
    Expect(ladki.ok() && ContainsInflected(ladki.value, "लड़कियाँ") &&
               ContainsInflected(ladki.value, "लड़कियों"),
           "HI 'लड़की' -> लड़कियाँ, लड़कियों");

    auto karna = mm.GetWordForms("करना", "hi");
    Expect(karna.ok() && ContainsInflected(karna.value, "करता") &&
               ContainsInflected(karna.value, "करती") &&
               ContainsInflected(karna.value, "करते") &&
               ContainsInflected(karna.value, "किया") &&
               ContainsInflected(karna.value, "करेंगे"),
           "HI 'करना' -> करता, करती, करते, किया, करेंगे");

    auto jaana = mm.GetWordForms("जाना", "hi");
    Expect(jaana.ok() && ContainsInflected(jaana.value, "गया") &&
               ContainsInflected(jaana.value, "गई") &&
               ContainsInflected(jaana.value, "गए"),
           "HI irregular 'जाना' -> गया, गई, गए");

    auto achha = mm.GetWordForms("अच्छा", "hi");
    Expect(achha.ok() && ContainsInflected(achha.value, "अच्छी") &&
               ContainsInflected(achha.value, "अच्छे") &&
               ContainsInflected(achha.value, "अच्छाई"),
           "HI adjective 'अच्छा' -> अच्छी, अच्छे, अच्छाई");

    auto main_pron = mm.GetWordForms("मैं", "hi");
    Expect(main_pron.ok() && ContainsInflected(main_pron.value, "मुझे"),
           "HI pronoun 'मैं' -> मुझे");

    Pass(2, "Hindi Devanagari gender, number, case, verb, adjective & pronoun morphology");
  }

  // 3. Hinglish Romanized morphology, code-switching & alternate spellings
  {
    auto hg_karna = mm.GetWordForms("karna", "hinglish");
    Expect(hg_karna.ok() && ContainsInflected(hg_karna.value, "karta") &&
               ContainsInflected(hg_karna.value, "karti") &&
               ContainsInflected(hg_karna.value, "karte") &&
               ContainsInflected(hg_karna.value, "kiya") &&
               ContainsInflected(hg_karna.value, "karenge"),
           "Hinglish 'karna' -> karta, karti, karte, kiya, karenge");

    auto hg_jaana = mm.GetWordForms("jaana", "hinglish");
    Expect(hg_jaana.ok() && ContainsInflected(hg_jaana.value, "jaata") &&
               ContainsInflected(hg_jaana.value, "jaati") &&
               ContainsInflected(hg_jaana.value, "gaya") &&
               ContainsInflected(hg_jaana.value, "gaye"),
           "Hinglish 'jaana' -> jaata, jaati, gaya, gaye");

    auto hg_accha = mm.LookupInflectedForm("acchi", "hinglish");
    Expect(hg_accha.ok() && ContainsLemma(hg_accha.value, "achha"),
           "Hinglish spelling variant 'acchi' maps to lemma 'achha'");

    auto hg_ladkiya = mm.LookupInflectedForm("ladkiya", "hinglish");
    Expect(hg_ladkiya.ok() && ContainsInflected(hg_ladkiya.value, "ladkiyan"),
           "Hinglish spelling variant 'ladkiya' maps to 'ladkiyan'");

    auto hg_save = mm.LookupInflectedForm("save kiya", "hinglish");
    Expect(hg_save.ok() && !hg_save.value.empty(),
           "Hinglish code-switched verb 'save kiya' resolves cleanly");

    Pass(3, "Hinglish Romanized forms, code-switching & spelling-variant resolution");
  }

  // 4. Unicode validation & NFC/Nukta normalization
  {
    // NFD decomposed 'लड़के': ल + ड + ़ + क + े
    const std::string nfd_ladke =
        "\xE0\xA4\xB2\xE0\xA4\xA1\xE0\xA4\xBC\xE0\xA4\x95\xE0\xA5\x87";
    const std::string nfc_ladke =
        "\xE0\xA4\xB2\xE0\xA5\x9C\xE0\xA4\x95\xE0\xA5\x87";
    const auto norm = friday::tokenizer::UnicodeProcessor::Normalize(nfd_ladke);
    Expect(norm.modified && norm.normalized_text == nfc_ladke,
           "NFD ड+़ composes cleanly to NFC 'लड़के'");
    auto r = mm.AnalyzeMorphology(nfd_ladke, "hi");
    Expect(r.ok() && r.value.query == nfd_ladke && r.value.normalized_query == nfc_ladke &&
               ContainsInflected(r.value.matches, nfc_ladke),
           "AnalyzeMorphology preserves raw query and resolves NFC normalized HI form");
    Expect(friday::tokenizer::UnicodeProcessor::HasMalformedUnicode("\xFF\xFE"),
           "Invalid UTF-8 detected");
    Pass(4, "Unicode UTF-8 validation & NFC/Nukta normalization");
  }

  // 5. Bidirectional Vocabulary <-> Morphology foreign-key linking
  {
    auto lex_play = vm.LookupWord("play", "en");
    Expect(lex_play.ok() && !lex_play.value.empty(), "Vocab lookup for 'play'");
    const std::string play_id = lex_play.value.front().word_id;
    auto m_play = mm.LookupByWordId(play_id);
    Expect(m_play.ok() && ContainsInflected(m_play.value, "playing"),
           "Morphology LookupByWordId resolves Vocabulary word_id");

    // Reverse check: MorphologyRecord.base_word_id resolves cleanly via VocabularyManager
    bool verified_reverse = false;
    for (const auto& mr : m_play.value) {
      if (!mr.base_word_id.empty()) {
        auto vback = vm.LookupByWordId(mr.base_word_id);
        Expect(vback.ok() && vback.value.word_id == mr.base_word_id,
               "Morphology base_word_id resolves to valid LexicalRecord");
        verified_reverse = true;
        break;
      }
    }
    Expect(verified_reverse, "Bidirectional Vocab <-> Morphology link verified");

    // Devanagari linked word_id check via related_word_ids or base_word_id
    auto ladka_m = mm.LookupByMorphId("MRP-HI-0101");
    Expect(ladka_m.ok() && !ladka_m.value.related_word_ids.empty(),
           "MRP-HI-0101 preserves cross-linked Vocabulary word_id");
    auto v_hg = vm.LookupByWordId(ladka_m.value.related_word_ids.front());
    Expect(v_hg.ok() && !v_hg.value.canonical.empty(),
           "related_word_id resolves via VocabularyManager::LookupByWordId");

    Pass(5, "Bidirectional Vocabulary <-> Morphology foreign-key linking");
  }

  // 6. Forward/reverse lookups & backward-compatible AnalyzeWord
  {
    auto by_id = mm.LookupByMorphId("MRP-EN-0106");
    Expect(by_id.ok() && by_id.value.inflected_form == "went" && by_id.value.lemma == "go",
           "LookupByMorphId returns exact record MRP-EN-0106");
    auto by_lemma = mm.LookupByLemma("write", "en");
    Expect(by_lemma.ok() && by_lemma.value.size() >= 5, "LookupByLemma 'write' returns forms");
    auto by_root = mm.LookupRootWord("karna", "hinglish");
    Expect(by_root.ok() && by_root.value.size() >= 5, "LookupRootWord 'karna'");
    auto related = mm.GetRelatedForms("wrote", "en");
    Expect(related.ok() && ContainsInflected(related.value, "written"),
           "GetRelatedForms('wrote') surfaces sibling 'written'");

    // Backward-compatible AnalyzeWord checks matching conversational_db_tests
    auto aw_en = mm.AnalyzeWord("clearly", "en");
    Expect(aw_en.ok() && !aw_en.value.empty(), "Backward-compatible AnalyzeWord('clearly', 'en')");
    auto aw_hi = mm.AnalyzeWord("प्रश्नों", "hi");
    Expect(aw_hi.ok() && !aw_hi.value.empty(), "Backward-compatible AnalyzeWord('प्रश्नों', 'hi')");

    Pass(6, "Forward/reverse lookups & backward-compatible AnalyzeWord");
  }

  // 7. POS, morph_type & language filtering
  {
    auto verbs_en = mm.LookupByPartOfSpeech("verb", "en", 30);
    Expect(verbs_en.ok() && verbs_en.value.size() == 30, "LookupByPartOfSpeech verb/en capped 30");
    auto hi_all = mm.LookupByLanguage("hi", 25);
    Expect(hi_all.ok() && hi_all.value.size() == 25, "LookupByLanguage hi capped 25");
    for (const auto& r : hi_all.value) {
      Expect(r.language == "hi", "Language filter returned only hi");
    }
    auto conj = mm.GetByType("conjugation");
    Expect(conj.ok() && conj.value.size() >= 100, "GetByType('conjugation') returns >= 100 entries");
    Pass(7, "POS, morph_type & language filtering");
  }

  // 8. Prefix, suffix, derivation & compound metadata validation
  {
    auto unhappy = mm.LookupInflectedForm("unhappy", "en");
    Expect(unhappy.ok() && !unhappy.value.empty() && unhappy.value.front().prefix == "un-",
           "Prefix metadata 'un-' preserved on 'unhappy'");
    auto happiness = mm.LookupInflectedForm("happiness", "en");
    Expect(happiness.ok() && !happiness.value.empty() &&
               happiness.value.front().suffix == "-ness" &&
               !happiness.value.front().derivation_info.empty(),
           "Suffix '-ness' and derivation_info preserved on 'happiness'");
    Pass(8, "Prefix, suffix, derivation & compound metadata inspection");
  }

  // 9. Duplicate detection (morph_id and semantic tuple)
  {
    std::vector<friday::database::ProvenanceRecord> prov{MakeTestProv()};
    auto a = MakeBaseMorph("MRP-DUP-1");
    auto b = MakeBaseMorph("MRP-DUP-2");  // duplicate semantic key (en|inflection|book|books|...)
    auto c = MakeBaseMorph("MRP-DUP-1");  // duplicate morph_id
    c.transformed_form = "booklet";
    c.inflected_form = "booklet";
    std::vector<friday::database::MorphologyRecord> recs{a, b, c};
    auto rep = friday::dataset_pipeline::DatasetValidator::ValidateAndCleanMorphology(recs, {}, prov);
    Expect(rep.accepted == 1 && rep.rejected == 2 && rep.duplicates_removed == 2 &&
               ContainsReason(rep.rejected_records, "DUPLICATE_MORPHOLOGY_RECORD") &&
               ContainsReason(rep.rejected_records, "DUPLICATE_MORPH_ID"),
           "Both duplicate morph_id and duplicate semantic records rejected cleanly");
    Pass(9, "Duplicate morph_id & duplicate morphological paradigm rejection");
  }

  // 10. Comprehensive validation rejection matrix (including cycles & broken FKs)
  {
    std::vector<friday::database::ProvenanceRecord> prov{MakeTestProv()};
    std::vector<friday::database::LexicalRecord> vocab;
    {
      friday::database::LexicalRecord vr{};
      vr.word_id = "LEX-VALID-1";
      vr.canonical = "book";
      vr.language = "en";
      vocab.push_back(vr);
    }

    std::vector<friday::database::MorphologyRecord> bad;
    {
      auto r = MakeBaseMorph("MRP-BAD-1");
      r.transformed_form = "\xFF\xFE";
      bad.push_back(r);
    }
    {
      auto r = MakeBaseMorph("MRP-BAD-2");
      r.schema_version = 99;
      bad.push_back(r);
    }
    {
      auto r = MakeBaseMorph("MRP-BAD-3");
      r.confidence = 1.5F;
      bad.push_back(r);
    }
    {
      auto r = MakeBaseMorph("MRP-BAD-4");
      r.language = "fr";
      bad.push_back(r);
    }
    {
      auto r = MakeBaseMorph("MRP-BAD-5");
      r.morph_type = "invented_type";
      bad.push_back(r);
    }
    {
      auto r = MakeBaseMorph("");
      bad.push_back(r);
    }
    {
      auto r = MakeBaseMorph("MRP-BAD-7");
      r.source_id = "UNVERIFIED-SRC";
      bad.push_back(r);
    }
    {
      auto r = MakeBaseMorph("MRP-BAD-8");
      r.language = "hi";
      r.transformed_form = "englishform";
      bad.push_back(r);
    }
    {
      auto r = MakeBaseMorph("MRP-BAD-9");
      r.language = "en";
      r.transformed_form = "लड़के";
      bad.push_back(r);
    }
    {
      auto r = MakeBaseMorph("MRP-BAD-10");
      r.morph_type = "prefix";
      r.morpheme = "";
      r.prefix = "";
      bad.push_back(r);
    }
    {
      auto r = MakeBaseMorph("MRP-BAD-11");
      r.is_irregular = true;
      r.inflection_type = "regular";
      bad.push_back(r);
    }
    {
      auto r = MakeBaseMorph("MRP-BAD-12");
      r.base_word_id = "LEX-DOES-NOT-EXIST";
      bad.push_back(r);
    }
    {
      auto r = MakeBaseMorph("MRP-BAD-13");
      r.related_word_ids = {"LEX-GHOST-99"};
      bad.push_back(r);
    }
    {
      // Self-loop derivation A -> A
      auto r = MakeBaseMorph("MRP-BAD-14");
      r.morph_type = "derivation";
      r.base_form = "alpha";
      r.transformed_form = "alpha";
      r.inflected_form = "alpha";
      bad.push_back(r);
    }
    {
      // 2-node derivation cycle nodeX -> nodeY -> nodeX
      auto r1 = MakeBaseMorph("MRP-BAD-15");
      r1.morph_type = "derivation";
      r1.base_form = "nodex";
      r1.lemma = "nodex";
      r1.transformed_form = "nodey";
      r1.inflected_form = "nodey";
      bad.push_back(r1);

      auto r2 = MakeBaseMorph("MRP-BAD-16");
      r2.morph_type = "derivation";
      r2.base_form = "nodey";
      r2.lemma = "nodey";
      r2.transformed_form = "nodex";
      r2.inflected_form = "nodex";
      bad.push_back(r2);
    }

    auto rep = friday::dataset_pipeline::MorphologyValidator::Validate(bad, vocab, prov);
    Expect(rep.rejected >= 15 && rep.broken_references == 2 && rep.circular_references == 2,
           "Rejection counts verified (broken_refs=2, circular_refs=2)");
    Expect(ContainsReason(rep.rejected_records, "INVALID_UTF8_OR_MALFORMED_UNICODE") &&
               ContainsReason(rep.rejected_records, "UNSUPPORTED_SCHEMA_VERSION") &&
               ContainsReason(rep.rejected_records, "INVALID_CONFIDENCE_RANGE") &&
               ContainsReason(rep.rejected_records, "INVALID_LANGUAGE_IDENTIFIER") &&
               ContainsReason(rep.rejected_records, "INVALID_MORPH_TYPE") &&
               ContainsReason(rep.rejected_records, "MISSING_MANDATORY_MORPHOLOGY_FIELD") &&
               ContainsReason(rep.rejected_records, "MISSING_OR_UNVERIFIED_PROVENANCE") &&
               ContainsReason(rep.rejected_records, "SCRIPT_LANGUAGE_MISMATCH_HI_REQUIRES_DEVANAGARI") &&
               ContainsReason(rep.rejected_records, "SCRIPT_LANGUAGE_MISMATCH_EN_REQUIRES_LATIN") &&
               ContainsReason(rep.rejected_records, "MISSING_AFFIX_MORPHEME") &&
               ContainsReason(rep.rejected_records, "CONFLICTING_IRREGULAR_INDICATOR") &&
               ContainsReason(rep.rejected_records, "BROKEN_BASE_WORD_ID_REFERENCE") &&
               ContainsReason(rep.rejected_records, "BROKEN_RELATED_WORD_ID_REFERENCE") &&
               ContainsReason(rep.rejected_records, "CIRCULAR_TRANSFORMATION_REFERENCE"),
           "All 14 morphology validation rejection reason codes verified");
    Pass(10, "Validation matrix: malformed UTF-8, bad FKs, affixes, irregulars & cycles");
  }

  // 11. HBIN v2 MorphologyRecord & MorphLookupEntry binary round-trip
  {
    auto orig = MakeBaseMorph("MRP-RT-01");
    orig.language = "hi";
    orig.script = "Devanagari";
    orig.base_form = "ज़िम्मेदार";
    orig.lemma = "ज़िम्मेदार";
    orig.root_word = "ज़िम्मा";
    orig.stem = "ज़िम्मेदार";
    orig.transformed_form = "ज़िम्मेदारी";
    orig.inflected_form = "ज़िम्मेदारी";
    orig.normalized_form = "ज़िम्मेदारी";
    orig.romanized_form = "zimmedaari";
    orig.morph_type = "derivation";
    orig.pos = "noun";
    orig.morph_category = "abstract_noun";
    orig.inflection_type = "affixal";
    orig.suffix = "-ई";
    orig.derivation_info = "adj_to_abstract_noun";
    orig.alternate_spellings = {"जिम्मेदारी"};
    orig.related_word_ids = {"LEX-HI-0001"};

    auto enc = friday::database::HbinDatabaseCodec::EncodeMorphology(orig);
    Expect(enc.ok(), "EncodeMorphology v2");
    auto dec = friday::database::HbinDatabaseCodec::DecodeMorphology(enc.value);
    Expect(dec.ok() && dec.value.morph_id == orig.morph_id &&
               dec.value.lemma == orig.lemma &&
               dec.value.romanized_form == orig.romanized_form &&
               dec.value.alternate_spellings == orig.alternate_spellings &&
               dec.value.related_word_ids == orig.related_word_ids &&
               dec.value.schema_version == 2,
           "DecodeMorphology v2 round-trip preserves all V2 fields");

    friday::database::MorphLookupEntry mle{
        .lookup_key = "zimmedaari",
        .match_kind = "romanized",
        .language = "hi",
        .morph_ids = {"MRP-RT-01"},
    };
    auto enc_l = friday::database::HbinDatabaseCodec::EncodeMorphLookupEntry(mle);
    Expect(enc_l.ok(), "EncodeMorphLookupEntry");
    auto dec_l = friday::database::HbinDatabaseCodec::DecodeMorphLookupEntry(enc_l.value);
    Expect(dec_l.ok() && dec_l.value.lookup_key == mle.lookup_key &&
               dec_l.value.morph_ids == mle.morph_ids &&
               dec_l.value.match_kind == mle.match_kind,
           "DecodeMorphLookupEntry binary round-trip");
    Pass(11, "HBIN v2 MorphologyRecord & MorphLookupEntry binary round-trip");
  }

  // 12. Schema v1 backward compatibility & v1->v2 migration
  {
    auto sample = mm.LookupByMorphId("MRP-EN-001");
    Expect(sample.ok(), "Lookup baseline V1 record MRP-EN-001");
    auto enc_v1 = friday::database::HbinDatabaseCodec::EncodeMorphologyV1(sample.value);
    Expect(enc_v1.ok(), "EncodeMorphologyV1 succeeds");
    auto dec_v1 = friday::database::HbinDatabaseCodec::DecodeMorphology(enc_v1.value);
    Expect(dec_v1.ok() && dec_v1.value.schema_version == 1 &&
               dec_v1.value.base_form == sample.value.base_form &&
               dec_v1.value.transformed_form == sample.value.transformed_form,
           "DecodeMorphology backward-reads V1 blocks natively");
    auto mig = db.migration_manager().MigrateMorphologyBlockV1ToV2(enc_v1.value);
    Expect(mig.ok(), "MigrateMorphologyBlockV1ToV2 succeeds");
    auto dec_mig = friday::database::HbinDatabaseCodec::DecodeMorphology(mig.value);
    Expect(dec_mig.ok() && dec_mig.value.schema_version == 2 &&
               dec_mig.value.lemma == sample.value.base_form &&
               dec_mig.value.inflected_form == sample.value.transformed_form,
           "Migrated V2 block sets schema_version=2 and preserves fields");
    Pass(12, "Schema v1 backward compatibility & v1->v2 migration");
  }

  // 13. File integrity CRC32 & SHA-256 tamper detection
  {
    const auto tmp_conv = CopyDirToTemp(conv_root, "tamper");
    const auto idx_file = tmp_conv / "INDEX" / "morphology_lookup_index.hbin";
    {
      std::fstream f(idx_file, std::ios::binary | std::ios::in | std::ios::out);
      Expect(f.is_open(), "Open morphology_lookup_index.hbin for tamper check");
      f.seekp(-4, std::ios::end);
      char c = 0;
      f.get(c);
      f.seekp(-4, std::ios::end);
      c ^= 0x5AU;
      f.put(c);
    }
    friday::database::DatabaseManager bad_db(16, 64 * 1024);
    const auto st = bad_db.Initialize(tmp_conv);
    Expect(!st.ok() && st.code == friday::core::ErrorCode::IntegrityFailed,
           "Corrupted morphology_lookup_index.hbin rejected by CRC32/SHA-256");
    std::filesystem::remove_all(tmp_conv);
    Pass(13, "File integrity CRC32 & SHA-256 tamper detection");
  }

  // 14. Index accuracy & bounded LRU cache behavior (< 1 MB RAM)
  {
    for (int i = 101; i <= 125; ++i) {
      char buf[24];
      std::snprintf(buf, sizeof(buf), "MRP-EN-%04d", i);
      auto r = mm.LookupByMorphId(buf);
      Expect(r.ok(), std::string("LookupByMorphId ") + buf);
    }
    auto hit_again = mm.LookupByMorphId("MRP-EN-0125");
    Expect(hit_again.ok(), "Repeat LookupByMorphId hits cache");
    const auto stats = db.GetStats();
    std::cout << "[INFO] Morphology LRU cache entries=" << stats.cache_entries
              << "/" << stats.cache_capacity
              << " hits=" << stats.cache_hits
              << " misses=" << stats.cache_misses
              << " ram_est_bytes=" << stats.estimated_ram_bytes << "\n";
    Expect(stats.cache_entries <= 16 && stats.cache_capacity == 16 && stats.cache_hits >= 1 &&
               stats.estimated_ram_bytes < 1024ULL * 1024ULL,
           "Bounded 16-slot LRU cache and <1 MB RAM invariant satisfied");
    Pass(14, "Index accuracy, bounded LRU cache & <1 MB RAM footprint");
  }

  // 15. Transactional WAL incremental import, JSONL batch import & rollback preservation
  {
    const auto tmp_src = CopyDirToTemp(source_root, "src");
    const auto tmp_conv = CopyDirToTemp(conv_root, "conv");

    auto extra = MakeBaseMorph("MRP-EN-9991");
    extra.source_id = "SRC-MORPH-EN-01";
    extra.base_word_id = "LEX-EN-0020";
    extra.root_word = "telemetry";
    extra.lemma = "telemetry";
    extra.stem = "telemetry";
    extra.base_form = "telemetry";
    extra.transformed_form = "telemetries";
    extra.inflected_form = "telemetries";
    extra.normalized_form = "telemetries";

    const auto inc = friday::dataset_pipeline::MorphologyPipeline::IncrementalImport(
        tmp_src, tmp_conv, {extra}, "TX-MORPH-UNIT-1");
    Expect(inc.ok() && inc.value.accepted == 1, "IncrementalImportMorphology committed");
    Expect(std::filesystem::exists(tmp_conv / "BACKUP" / "snapshot_TX-MORPH-UNIT-1"),
           "Snapshot backup created in BACKUP/");

    // Also verify ImportBatch via JSONL file
    const auto batch_jsonl = tmp_src / "morph_batch_test.jsonl";
    {
      std::ofstream out(batch_jsonl);
      out << R"({"morph_id":"MRP-HG-9992","base_word_id":"","language":"hinglish","script":"Latin","morph_type":"inflection","morpheme":"-on","root_word":"module","lemma":"module","stem":"module","base_form":"module","transformed_form":"modulon","inflected_form":"modulon","normalized_form":"modulon","romanized_form":"modulon","pos":"noun","morph_category":"oblique_plural","inflection_type":"code_switched","prefix":"","suffix":"-on","derivation_info":"","grammatical_features":"pos=noun;number=plural","transformation_rule":"noun+on","is_irregular":false,"alternate_spellings":[],"example":"Sabhi modulon ko test karo.","examples":["Sabhi modulon ko test karo."],"related_word_ids":[],"source_id":"SRC-MORPH-HG-01","verification_status":"verified","confidence":1.0,"verified":true,"is_synthetic":false,"schema_version":2})"
          << "\n";
    }
    const auto batch_res = friday::dataset_pipeline::MorphologyPipeline::ImportBatch(
        batch_jsonl, tmp_src, tmp_conv, "TX-MORPH-UNIT-2");
    Expect(batch_res.ok() && batch_res.value.accepted == 1, "ImportMorphologyBatch committed");

    // Failed incremental batch must roll back cleanly without losing valid entries
    auto invalid_rec = MakeBaseMorph("MRP-EN-9999");
    invalid_rec.source_id = "UNVERIFIED-FAKE";
    const auto fail_res = friday::dataset_pipeline::MorphologyPipeline::IncrementalImport(
        tmp_src, tmp_conv, {invalid_rec}, "TX-MORPH-UNIT-FAIL");
    Expect(!fail_res.ok(), "Invalid morphology incremental batch rejected and rolled back");

    friday::database::DatabaseManager reloaded(16, 64 * 1024);
    Expect(reloaded.Initialize(tmp_conv).ok(), "Reloaded DB passes integrity after failed tx rollback");
    friday::morphology::MorphologyManager mm_rel(reloaded);
    auto f1 = mm_rel.LookupInflectedForm("telemetries", "en");
    Expect(f1.ok() && ContainsMorphId(f1.value, "MRP-EN-9991"),
           "Incremental import record immediately searchable");
    auto f2 = mm_rel.LookupInflectedForm("modulon", "hinglish");
    Expect(f2.ok() && ContainsMorphId(f2.value, "MRP-HG-9992"),
           "JSONL batch record immediately searchable");

    std::filesystem::remove_all(tmp_src);
    std::filesystem::remove_all(tmp_conv);
    Pass(15, "Transactional WAL incremental/batch import & rollback preservation");
  }

  // 16. Cold/warm lookup latency & RAM benchmark
  {
    const std::vector<std::string> queries = {
        "plays", "went", "written", "happier", "children", "better", "unhappy", "happiness",
        "लड़के", "लड़कियाँ", "करता", "किया", "करेंगे", "गया", "अच्छी", "प्रश्नों",
        "karta", "kiya", "karenge", "gaye", "acchi", "ladkiyan", "save kiya", "samjha",
    };

    const auto t0 = std::chrono::steady_clock::now();
    std::size_t ok_count = 0;
    for (int iter = 0; iter < 50; ++iter) {
      for (const auto& q : queries) {
        auto r = mm.AnalyzeMorphology(q);
        if (r.ok() && !r.value.matches.empty()) ++ok_count;
      }
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double total_us =
        static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
    const double avg_us = total_us / (50.0 * static_cast<double>(queries.size()));
    Expect(ok_count == 50 * queries.size(), "All 1,200 morphology benchmark queries resolved");

    std::cout << "[BENCH] 1200 AnalyzeMorphology queries avg=" << avg_us << " us\n";
    Expect(avg_us < 2000.0, "Average AnalyzeMorphology latency well under 2 ms");
    Pass(16, "Lookup latency benchmark across multilingual Morphology DB");
  }

  std::cout << "ALL 16 MORPHOLOGY EXPANSION TESTS PASSED!\n";
  return 0;
}
