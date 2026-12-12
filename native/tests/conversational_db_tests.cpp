#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "friday/core/runtime_coordinator.hpp"
#include "friday/database/database_manager.hpp"
#include "friday/database/domain_managers.hpp"
#include "friday/database/hbin_database_io.hpp"
#include "friday/dataset_pipeline/dataset_pipeline.hpp"
#include "friday/language/language_pipeline.hpp"
#include "friday/tokenizer/tokenizer.hpp"
#include "friday/tokenizer/unicode_processor.hpp"

namespace {

int g_passed = 0;

void Expect(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "[FAIL] " << msg << "\n";
    std::exit(1);
  }
}

void Pass(int num, const std::string& name) {
  ++g_passed;
  std::cout << "[PASS #" << num << "] " << name << "\n";
}

std::filesystem::path CopyDbToTemp(const std::filesystem::path& src, const std::string& tag) {
  std::error_code ec;
  auto base = std::filesystem::temp_directory_path(ec);
  if (ec || base.empty()) {
    base = std::filesystem::path("/tmp");
  }
  const auto dst = base / ("friday_convdb_test_" + tag);
  std::filesystem::remove_all(dst, ec);
  std::filesystem::copy(src, dst, std::filesystem::copy_options::recursive);
  return dst;
}

}  // namespace

int main(int argc, char** argv) {
  const std::filesystem::path db_base = (argc > 1) ? argv[1] : "DATABASE";
  const std::filesystem::path rules_root = (argc > 2) ? argv[2] : "RULES";
  const auto conv_root = db_base / "CONVERSATIONAL";
  const auto source_root = db_base / "SOURCE_DATA";

  // Small bounded LRU cache: capacity = 16 entries, 64 KB byte cap (tests selective loading & eviction)
  friday::database::DatabaseManager db(16, 64 * 1024);
  const auto t0 = std::chrono::steady_clock::now();
  const auto init_st = db.Initialize(conv_root);
  const auto t1 = std::chrono::steady_clock::now();
  Expect(init_st.ok(), "DatabaseManager::Initialize failed: " + init_st.message);
  Expect(db.GetStats().integrity_verified, "SHA-256 & CRC32 integrity must be verified");

  const auto init_us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();

  friday::vocabulary::AlphabetManager alpha_mgr(db);
  friday::vocabulary::VocabularyManager vocab_mgr(db);
  friday::morphology::MorphologyManager morph_mgr(db);
  friday::grammar::GrammarManager grammar_mgr(db);
  friday::semantic::SemanticManager sem_mgr(db);
  friday::intent::IntentManager intent_mgr(db);
  friday::dialogue::DialogueManager dlg_mgr(db);
  friday::context::ContextKnowledgeManager ctx_mgr(db);
  friday::multilingual::MultilingualManager ml_mgr(db);

  // 1. English vocabulary lookup
  {
    auto res = vocab_mgr.LookupWord("water", "en");
    Expect(res.ok() && !res.value.empty(), "English word 'water' lookup failed");
    Expect(res.value[0].word_id == "LEX-EN-002" && res.value[0].senses.size() >= 2,
           "Expected multiple senses for 'water'");
    Pass(1, "English vocabulary lookup");
  }

  // 2. Hindi vocabulary lookup
  {
    auto res = vocab_mgr.LookupWord("पानी", "hi");
    Expect(res.ok() && !res.value.empty(), "Hindi word 'पानी' lookup failed");
    Expect(res.value[0].word_id == "LEX-HI-001" && res.value[0].script == "Devanagari",
           "Hindi word script metadata preserved");
    Pass(2, "Hindi vocabulary lookup");
  }

  // 3. Hinglish vocabulary lookup
  {
    auto res = vocab_mgr.LookupWord("paani", "hinglish");
    Expect(res.ok() && !res.value.empty(), "Hinglish word 'paani' lookup failed");
    Expect(res.value[0].word_id == "LEX-HG-001" && res.value[0].root_word == "पानी",
           "Hinglish word linked to Hindi root");
    Pass(3, "Hinglish vocabulary lookup");
  }

  // 4. Unicode normalization
  {
    // Decomposed क + नुक्ता (U+0915 U+093C) + typographic quotes + extra spaces -> NFC canonical
    const std::string raw = "  \xE2\x80\x9C\xE0\xA4\x95\xE0\xA4\xBC\xE0\xA4\xB2\xE2\x80\x9D   hello!  ";
    auto norm = friday::tokenizer::UnicodeProcessor::Normalize(raw);
    Expect(norm.modified, "UnicodeProcessor::Normalize detects normalization changes");
    Expect(norm.original_text == raw, "Original text is preserved untouched");
    Expect(norm.normalized_text.find("\"") == 0 && norm.normalized_text.find("  ") == std::string::npos,
           "Quotes & whitespace normalized cleanly");
    Pass(4, "Unicode normalization preserving original text");
  }

  // 5. Devanagari grapheme handling (conjuncts & matras)
  {
    const auto g_namaste = friday::tokenizer::UnicodeProcessor::SegmentGraphemes("नमस्ते");
    // "न", "म", "स्ते" (स+्+त+े) -> 3 visible grapheme clusters, NOT 18 UTF-8 bytes or 6 codepoints!
    Expect(g_namaste.size() == 3,
           "Expected 3 grapheme clusters for 'नमस्ते', got " + std::to_string(g_namaste.size()));
    const auto g_paani = friday::tokenizer::UnicodeProcessor::SegmentGraphemes("पानी");
    Expect(g_paani.size() == 2,
           "Expected 2 grapheme clusters for 'पानी', got " + std::to_string(g_paani.size()));
    const auto dev_chars = alpha_mgr.GetByScript("Devanagari");
    Expect(dev_chars.ok() && dev_chars.value.size() >= 60, "Devanagari alphabet entries loaded");
    Pass(5, "Devanagari matra & conjunct grapheme handling");
  }

  // 6. Word formation / morphology
  {
    auto m_en = morph_mgr.AnalyzeWord("clearly", "en");
    Expect(m_en.ok() && !m_en.value.empty(), "English suffix '-ly' analyzed on 'clearly'");
    auto m_hi = morph_mgr.AnalyzeWord("प्रश्नों", "hi");
    Expect(m_hi.ok() && !m_hi.value.empty(), "Hindi oblique plural 'प्रश्नों' analyzed");
    Pass(6, "Word formation and morphology relationships");
  }

  // 7. English grammar lookup
  {
    auto g_en = grammar_mgr.GetRulesForLanguage("en");
    Expect(g_en.ok() && g_en.value.size() >= 15, "English grammar rules loaded");
    Pass(7, "English grammar knowledge retrieval");
  }

  // 8. Hindi grammar lookup (language-specific कारक / पोस्टपोज़िशन / अन्विति)
  {
    auto g_hi = grammar_mgr.GetRulesForLanguage("hi", "postpositions");
    Expect(g_hi.ok() && !g_hi.value.empty(), "Hindi postpositions rule retrieved");
    Expect(g_hi.value[0].grammar_id == "GRM-HI-006", "Language-specific Hindi grammar matched");
    Pass(8, "Hindi grammar knowledge retrieval (postpositions & SOV)");
  }

  // 9. Sentence structure across English / Hindi / Hinglish
  {
    auto s_en = grammar_mgr.GetSentencePatterns("en", "question");
    auto s_hi = grammar_mgr.GetSentencePatterns("hi", "question");
    auto s_hg = grammar_mgr.GetSentencePatterns("hinglish", "question");
    Expect(s_en.ok() && !s_en.value.empty() && s_en.value[0].word_order == "SVO_Inverted",
           "English SVO inverted question pattern");
    Expect(s_hi.ok() && !s_hi.value.empty() && s_hi.value[0].word_order == "SOV",
           "Hindi SOV question pattern");
    Expect(s_hg.ok() && !s_hg.value.empty() && s_hg.value[0].word_order == "SOV_Mixed",
           "Hinglish SOV_Mixed question pattern");
    Expect(s_en.value[0].equivalent_concept_id == s_hi.value[0].equivalent_concept_id &&
               s_hi.value[0].equivalent_concept_id == s_hg.value[0].equivalent_concept_id,
           "Equivalent concept preserved across different grammatical word orders");
    Pass(9, "Cross-lingual sentence structure with preserved word orders");
  }

  // 10. Multiple word meanings (polysemy)
  {
    auto light = vocab_mgr.LookupWord("light", "en");
    Expect(light.ok() && !light.value.empty() && light.value[0].senses.size() >= 3,
           "'light' has >=3 distinct context senses");
    auto uttar = vocab_mgr.LookupWord("उत्तर", "hi");
    Expect(uttar.ok() && !uttar.value.empty() && uttar.value[0].senses.size() >= 2,
           "'उत्तर' has >=2 distinct senses (answer / north)");
    Pass(10, "Multiple word meanings (polysemy)");
  }

  // 11. Synonym & antonym distinction (related vs interchangeable)
  {
    auto syn = sem_mgr.GetByRelationType("synonym");
    auto ant = sem_mgr.GetByRelationType("antonym");
    Expect(syn.ok() && !syn.value.empty() && !syn.value[0].interchangeable,
           "Synonyms explicitly preserve non-interchangeable register nuance");
    Expect(ant.ok() && !ant.value.empty() && ant.value[0].source_term == "fast" &&
               ant.value[0].target_term == "slow",
           "Antonym pair fast <-> slow retrieved");
    Pass(11, "Synonym and antonym relationships");
  }

  // 12. Intent classification data retrieval (indirect request vs question)
  {
    auto req = intent_mgr.ClassifyText("Could you explain that more simply?", "en");
    Expect(req.ok() && req.value.intent_name == "indirect_request",
           "Interrogative-shaped polite request classified as indirect_request");
    auto q = intent_mgr.ClassifyText("Where are you going?", "en");
    Expect(q.ok() && q.value.intent_name == "information_question",
           "Direct wh-question classified as information_question");
    Pass(12, "Intent classification data retrieval");
  }

  // 13. Multi-turn dialogue retrieval
  {
    auto dlg = dlg_mgr.GetConversation("DLG-HI-001");
    Expect(dlg.ok() && dlg.value.size() == 3, "Multi-turn conversation DLG-HI-001 has 3 turns");
    Expect(dlg.value[0].turn_id == 1 && dlg.value[2].turn_id == 3, "Turns ordered sequentially");
    Expect(dlg.value[0].is_synthetic, "Synthetic dialogue turns explicitly marked is_synthetic=true");
    Pass(13, "Multi-turn dialogue retrieval");
  }

  // 14. Pronoun & reference resolution examples
  {
    auto ctx = ctx_mgr.ResolveReferenceHint("मुझे एक फोन चाहिए।", "जो गेमिंग के लिए अच्छा हो।");
    Expect(ctx.ok() && ctx.value.resolved_target.find("फोन") != std::string::npos,
           "Relative clause 'जो गेमिंग के लिए अच्छा हो' resolves antecedent 'फोन'");
    Pass(14, "Pronoun and reference resolution");
  }

  // 15. Code-switching (Hinglish & Roman script guard)
  {
    friday::language::LanguageUnderstandingPipeline pipe(db);
    Expect(pipe.SyncTokenizerWithDatabase().ok(), "Tokenizer sync succeeds");
    auto cs = pipe.Understand("Mujhe water chahiye.");
    Expect(cs.ok() && cs.value.language_tag == "hinglish",
           "Romanized code-switched input 'Mujhe water chahiye.' NOT misclassified as English");
    Expect(!cs.value.multilingual_equivalents.empty(),
           "Code-switched input linked to multilingual concept equivalents");
    Pass(15, "Code-switching and Roman-script language detection");
  }

  // 16. Ambiguous sentence handling
  {
    friday::language::LanguageUnderstandingPipeline pipe(db);
    (void)pipe.SyncTokenizerWithDatabase();
    auto amb = pipe.Understand("Give me something light.");
    Expect(amb.ok() && amb.value.is_ambiguous && !amb.value.clarification_question.empty(),
           "Ambiguous utterance 'Give me something light.' triggers clarification question");
    Pass(16, "Ambiguous sentence handling");
  }

  // 17. Unknown word handling in tokenizer
  {
    friday::tokenizer::Tokenizer tok;
    (void)tok.BuildFromDatabase(db);
    const auto tok_res = tok.Tokenize("XyzzyUnseenWord123 नमस्ते");
    Expect(tok_res.used_unknown_fallback, "Unknown word triggers lossless UTF-8 byte fallback");
    const std::string decoded = tok.DecodeIds(tok_res.token_ids);
    Expect(decoded.find("नमस्ते") != std::string::npos,
           "Known Devanagari token preserved alongside unknown word fallback");
    Pass(17, "Unknown word subword & byte fallback handling");
  }

  // 18. HBIN corruption detection
  {
    const auto temp_db = CopyDbToTemp(conv_root, "corrupt");
    const auto target = temp_db / "VOCABULARY" / "english_words.hbin";
    {
      std::fstream f(target, std::ios::binary | std::ios::in | std::ios::out);
      Expect(f.is_open(), "Open temp HBIN file");
      f.seekp(-3, std::ios::end);
      char b = 0;
      f.get(b);
      f.seekp(-3, std::ios::end);
      b ^= 0x5AU;
      f.put(b);
    }
    friday::database::DatabaseManager corrupted_db(16, 64 * 1024);
    auto st = corrupted_db.Initialize(temp_db);
    Expect(!st.ok() && st.code == friday::core::ErrorCode::IntegrityFailed,
           "Tampered HBIN database triggers IntegrityFailed");
    std::filesystem::remove_all(temp_db);
    Pass(18, "HBIN corruption detection via CRC32 & SHA-256");
  }

  // 19. Database WAL recovery
  {
    const auto temp_db = CopyDbToTemp(conv_root, "wal");
    friday::database::TransactionManager tx(temp_db / "TRANSACTIONS" / "database.wal");
    Expect(tx.Begin("TX-UNFINISHED-99", "VOCABULARY/english_words.hbin").ok(),
           "Simulate uncommitted WAL transaction");
    friday::database::DatabaseManager recovered_db(16, 64 * 1024);
    Expect(recovered_db.Initialize(temp_db).ok(), "DatabaseManager recovers pending WAL on startup");

    std::ifstream wal_in(temp_db / "TRANSACTIONS" / "database.wal");
    std::string wal_content((std::istreambuf_iterator<char>(wal_in)),
                            std::istreambuf_iterator<char>());
    Expect(wal_content.find("ROLLBACK|TX-UNFINISHED-99") != std::string::npos,
           "Uncommitted WAL transaction cleanly rolled back");
    std::filesystem::remove_all(temp_db);
    Pass(19, "Database transactional WAL recovery");
  }

  // 20. Selective loading and memory limits
  {
    // Re-check bounded LRU cache after querying > 16 records across multiple domains
    const auto st = db.GetStats();
    Expect(st.total_indexed_records > 200, "Total indexed records > 200");
    Expect(st.cache_entries <= 16, "LRU cache entries never exceed cap 16");
    Expect(st.estimated_ram_bytes < 128ULL * 1024ULL,
           "Estimated RAM stays strictly bounded (<128 KB with 64 KB cache cap)");
    Pass(20, "Selective loading and bounded LRU memory limits");
  }

  // 21. Dataset deduplication
  {
    friday::dataset_pipeline::SourceBundle b{};
    friday::database::LexicalRecord a{};
    a.word_id = "W1";
    a.canonical = "water";
    a.normalized = "water";
    a.language = "en";
    auto dup = a;
    dup.word_id = "W2";
    b.vocabulary = {a, dup};
    const auto removed = friday::dataset_pipeline::DatasetValidator::DeduplicateCorpusAndVocab(b);
    Expect(removed == 1 && b.vocabulary.size() == 1, "Duplicate lexical entry removed");
    Pass(21, "Dataset deduplication");
  }

  // 22. Train / validation / test leakage checks
  {
    friday::database::DatasetSampleRecord s1{};
    s1.sample_id = "S1";
    s1.input_text = "Hello how are you";
    s1.split = "train";
    auto s2 = s1;
    s2.sample_id = "S2";
    s2.split = "test";  // leakage!
    std::vector<friday::database::DatasetSampleRecord> vec = {s1, s2};
    auto leak = friday::dataset_pipeline::DatasetValidator::CheckAndFixTrainValTestLeakage(vec);
    Expect(leak.ok() && leak.value == 1 && vec[1].split == "train",
           "Train/test leakage detected and fixed");
    Pass(22, "Train/validation/test leakage check");
  }

  // 23. Dataset provenance verification
  {
    auto blocks = friday::database::HbinDatabaseReader::ReadAllBlocks(
        conv_root / "TRAINING_DATA" / "DATASET_PROVENANCE.hbin");
    Expect(blocks.ok() && blocks.value.size() >= 5, "DATASET_PROVENANCE.hbin readable");

    friday::dataset_pipeline::SourceBundle bad{};
    friday::database::GrammarRecord g{};
    g.grammar_id = "G-BAD";
    g.language = "en";
    g.rule_statement = "rule";
    g.source_id = "UNREGISTERED-SOURCE";
    bad.grammar.push_back(g);
    Expect(!friday::dataset_pipeline::DatasetValidator::ValidateProvenance(bad).ok(),
           "Unverified provenance source rejected");
    Pass(23, "Dataset provenance verification");
  }

  // 24. Schema migration compatibility
  {
    Expect(db.migration_manager().ValidateSchemaCompatibility(conv_root, 1).ok(),
           "Schema major v1 accepted");
    auto bad_ver = db.migration_manager().ValidateSchemaCompatibility(conv_root, 2);
    Expect(!bad_ver.ok() && bad_ver.code == friday::core::ErrorCode::SchemaIncompatible,
           "Incompatible schema major version rejected safely");
    Pass(24, "Schema migration and version compatibility");
  }

  // Bonus: Full RuntimeCoordinator + Rules + Conversational Knowledge DB integration check
  {
    friday::core::RuntimeCoordinator coord;
    Expect(coord.Initialize(rules_root, conv_root).ok(),
           "RuntimeCoordinator initializes Rules + Conversational DB together");
    auto resp = coord.ProcessUtterance("Give me something light.", "test_sess");
    Expect(resp.ok() && resp.value.clarification_asked,
           "RuntimeCoordinator uses Knowledge DB ambiguity resolution safely");
  }

  const auto stats = db.GetStats();
  std::cout << "\nALL " << g_passed << "/24 CONVERSATIONAL DATABASE TESTS PASSED.\n"
            << "Metrics: init_time_us=" << init_us
            << " files=" << stats.total_files
            << " indexed_records=" << stats.total_indexed_records
            << " cache_entries=" << stats.cache_entries << "/" << stats.cache_capacity
            << " cache_hits=" << stats.cache_hits
            << " cache_misses=" << stats.cache_misses
            << " disk_reads=" << stats.disk_block_reads
            << " estimated_ram_bytes=" << stats.estimated_ram_bytes << "\n";
  return 0;
}
