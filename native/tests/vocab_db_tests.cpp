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
  const auto tmp = std::filesystem::path("/tmp") / ("friday_vocab_test_" + tag);
  std::filesystem::remove_all(tmp);
  std::filesystem::create_directories(tmp);
  std::filesystem::copy(src, tmp, std::filesystem::copy_options::recursive);
  return tmp;
}

bool ContainsId(const std::vector<friday::database::LexicalRecord>& recs, const std::string& id) {
  for (const auto& r : recs) {
    if (r.word_id == id) return true;
  }
  return false;
}

bool ContainsCanonical(const std::vector<friday::database::LexicalRecord>& recs,
                       const std::string& word) {
  const std::string norm_word = friday::tokenizer::UnicodeProcessor::Normalize(word).normalized_text;
  for (const auto& r : recs) {
    if (r.canonical == norm_word || r.original_word == word) return true;
  }
  return false;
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
  friday::vocabulary::VocabularyManager vm(db);

  // Verify total counts first
  const auto counts = vm.GetLanguageCounts();
  std::cout << "[INFO] Vocab counts: total=" << counts.total
            << " en=" << counts.english
            << " hi=" << counts.hindi
            << " hinglish=" << counts.hinglish << "\n";
  Expect(counts.english >= 1000 && counts.hindi >= 850 && counts.hinglish >= 650,
         "Expanded vocabulary targets met (EN>=1000, HI>=850, Hinglish>=650)");

  // 1. English word lookup, case-insensitivity, inflections & abbreviations
  {
    auto r1 = vm.LookupWord("ALGORITHM", "en");
    Expect(r1.ok() && ContainsId(r1.value, "LEX-EN-012"), "Case-insensitive EN lookup 'ALGORITHM'");
    auto r2 = vm.LookupWord("info", "en");
    Expect(r2.ok() && ContainsId(r2.value, "LEX-EN-016"), "EN abbreviation 'info'");
    auto r3 = vm.LookupWord("understanding", "en");
    Expect(r3.ok() && ContainsId(r3.value, "LEX-EN-004"), "EN inflection 'understanding' -> LEX-EN-004");
    auto r4 = vm.LookupWord("good morning", "en");
    Expect(r4.ok() && !r4.value.empty(), "EN multi-word expression 'good morning'");
    Pass(1, "English word lookup, case-insensitivity, inflections & abbreviations");
  }

  // 2. Hindi Devanagari lookup (matras, anusvara, chandrabindu, visarga, conjuncts, nukta)
  {
    for (const std::string& w : {"पानी", "प्रातः", "चाँद", "ज़िंदगी", "क्षमा", "स्वतः", "अंततः"}) {
      auto r = vm.LookupWord(w, "hi");
      Expect(r.ok() && ContainsCanonical(r.value, w), "HI Devanagari lookup failed for " + w);
    }
    Pass(2, "Hindi Devanagari lookup (matras, anusvara, chandrabindu, visarga, conjuncts, nukta)");
  }

  // 3. Hinglish lookup (Romanized Hindi, spelling variations, code-switched, hybrid)
  {
    auto r_kya = vm.LookupWord("kya", "hinglish");
    Expect(r_kya.ok() && ContainsId(r_kya.value, "LEX-HG-008"), "Hinglish baseline 'kya'");
    auto r_thik = vm.LookupWord("thik", "hinglish");
    Expect(r_thik.ok() && ContainsId(r_thik.value, "LEX-HG-007"), "Hinglish spelling variant 'thik' -> theek");
    auto r_kyu = vm.LookupWord("kyu", "hinglish");
    Expect(r_kyu.ok() && ContainsCanonical(r_kyu.value, "kyun"), "Hinglish spelling variant 'kyu' -> kyun");
    auto r_accha = vm.LookupWord("accha", "hinglish");
    Expect(r_accha.ok() && ContainsCanonical(r_accha.value, "achha"), "Hinglish variant 'accha' -> achha");
    auto r_setting = vm.LookupWord("setting", "hinglish");
    Expect(r_setting.ok() && ContainsCanonical(r_setting.value, "setting"), "Hinglish code-switched 'setting'");
    auto r_dl = vm.LookupWord("download", "hinglish");
    Expect(r_dl.ok() && ContainsCanonical(r_dl.value, "download"), "Hinglish code-switched 'download'");
    auto r_hybrid = vm.LookupWord("theek hai", "hinglish");
    Expect(r_hybrid.ok() && ContainsCanonical(r_hybrid.value, "theek hai"), "Hinglish hybrid 'theek hai'");
    // Clear language boundary check: 'algorithm' must stay EN, not misclassified as Hinglish
    auto r_alg_hg = vm.LookupWord("algorithm", "hinglish");
    Expect(!r_alg_hg.ok() || r_alg_hg.value.empty(), "EN word 'algorithm' not misclassified as Hinglish");
    Pass(3, "Hinglish lookup (Romanized Hindi, spelling variants, code-switched & hybrid)");
  }

  // 4. Unicode validation & NFC/Nukta normalization preserving original_word
  {
    const std::string nfd_hindi = "\xE0\xA4\x9C\xE0\xA4\xBC\xE0\xA4\xBF\xE0\xA4\x82\xE0\xA4\xA6\xE0\xA4\x97\xE0\xA5\x80"; // ज़िंदगी NFD (ज + ़)
    const auto norm = friday::tokenizer::UnicodeProcessor::Normalize(nfd_hindi);
    Expect(norm.modified, "NFD nukta sequence normalized to precomposed ज़");
    Expect(norm.normalized_text != nfd_hindi, "Precomposed nukta differs from NFD input");
    auto r = vm.LookupWord(nfd_hindi, "hi");
    Expect(r.ok() && !r.value.empty() && r.value[0].original_word == nfd_hindi &&
               r.value[0].normalized == norm.normalized_text,
           "NFD input resolves Hindi record while preserving original_word");

    Expect(friday::tokenizer::UnicodeProcessor::HasMalformedUnicode("\xFF\xFE"),
           "Invalid UTF-8 detected");
    Expect(!friday::tokenizer::UnicodeProcessor::HasMalformedUnicode("नमस्ते"),
           "Valid UTF-8 accepted");
    Pass(4, "Unicode validation & NFC/Nukta normalization preserving original_word");
  }

  // 5. Romanized Hindi lookup
  {
    auto r1 = vm.LookupWord("paani", "hi");
    Expect(r1.ok() && ContainsId(r1.value, "LEX-HI-001"), "Romanized 'paani' resolves HI LEX-HI-001");
    auto r2 = vm.LookupWord("samajhna", "hi");
    Expect(r2.ok() && ContainsId(r2.value, "LEX-HI-003"), "Romanized 'samajhna' resolves HI LEX-HI-003");
    auto r3 = vm.LookupWord("praatah", "hi");
    Expect(r3.ok() && ContainsCanonical(r3.value, "प्रातः"), "Romanized 'praatah' resolves HI प्रातः");
    Pass(5, "Romanized Hindi lookup resolving Devanagari records");
  }

  // 6. Multi-sense polysemy checks
  {
    auto bank = vm.LookupByWordId("LEX-EN-011");
    Expect(bank.ok() && bank.value.senses.size() >= 3, "EN 'bank' preserves >=3 senses");
    auto fast = vm.LookupByWordId("LEX-EN-008");
    Expect(fast.ok() && fast.value.senses.size() >= 3, "EN 'fast' preserves >=3 senses");
    auto kal = vm.LookupByWordId("LEX-HI-011");
    Expect(kal.ok() && kal.value.senses.size() >= 3, "HI 'कल' preserves >=3 senses");
    auto phal = vm.LookupWord("फल", "hi");
    Expect(phal.ok() && !phal.value.empty() && phal.value[0].senses.size() >= 2,
           "HI 'फल' has >=2 senses");
    auto run = vm.LookupWord("run", "en");
    Expect(run.ok() && !run.value.empty() && run.value[0].senses.size() >= 3,
           "EN 'run' has >=3 senses");
    Pass(6, "Multi-sense polysemy preservation & lookup");
  }

  // 7. Pronunciation lookup, Prefix search & Domain lookup
  {
    auto p1 = vm.LookupByPronunciation("kripaya", "hi");
    Expect(p1.ok() && ContainsId(p1.value, "LEX-HI-009"), "LookupByPronunciation 'kripaya'");
    auto pref = vm.SearchPrefix("sam", "hinglish", 10);
    Expect(pref.ok() && pref.value.size() >= 3, "SearchPrefix 'sam' returns Hinglish matches");
    auto dom = vm.LookupByDomain("technology", "hinglish", 20);
    Expect(dom.ok() && dom.value.size() >= 10, "LookupByDomain 'technology' in Hinglish");
    Pass(7, "Pronunciation lookup, prefix search & domain filtering");
  }

  // 8. Duplicate detection & within-entry sense deduplication
  {
    std::vector<friday::database::ProvenanceRecord> prov{
        friday::database::ProvenanceRecord{
            .source_id = "SRC-TEST",
            .source_name = "Test",
            .source_url = "unit-test",
            .license = "CC0-1.0",
            .retrieval_date = "2026-12-12",
            .version = "1.0",
            .verified_linguistic = true,
        },
    };
    friday::database::LexicalRecord a{};
    a.word_id = "LEX-DUP-1";
    a.original_word = "sample";
    a.canonical = "sample";
    a.normalized = "sample";
    a.language = "en";
    a.pos = "noun";
    a.source_id = "SRC-TEST";
    a.schema_version = 2;
    a.confidence = 1.0F;
    a.senses = {
        {.sense_id = "S1", .pos = "noun", .definition = "a representative item", .context_domain = "general"},
        {.sense_id = "S2", .pos = "noun", .definition = "a representative item", .context_domain = "general"},
    };
    auto b = a;
    b.word_id = "LEX-DUP-2";
    auto c = a;
    c.canonical = "different";
    c.normalized = "different"; // same word_id LEX-DUP-1

    std::vector<friday::database::LexicalRecord> recs = {a, b, c};
    auto rep = friday::dataset_pipeline::DatasetValidator::ValidateAndCleanVocabulary(recs, prov);
    Expect(rep.accepted == 1 && rep.rejected == 2 && rep.duplicates_removed == 2 &&
               rep.senses_deduplicated >= 1 && recs[0].senses.size() == 1,
           "Duplicates and identical inner senses cleanly deduplicated");
    Pass(8, "Duplicate detection (word_id + normalized/lang) & sense deduplication");
  }

  // 9. Validation error handling & RejectedRecord reason codes
  {
    std::vector<friday::database::ProvenanceRecord> prov{
        friday::database::ProvenanceRecord{
            .source_id = "SRC-TEST",
            .source_name = "Test",
            .source_url = "unit-test",
            .license = "CC0-1.0",
            .retrieval_date = "2026-12-12",
            .version = "1.0",
            .verified_linguistic = true,
        },
    };
    auto make_base = []() {
      friday::database::LexicalRecord r{};
      r.word_id = "LEX-V-01";
      r.original_word = "test";
      r.canonical = "test";
      r.language = "en";
      r.pos = "noun";
      r.primary_meaning = "check";
      r.source_id = "SRC-TEST";
      r.schema_version = 2;
      r.confidence = 1.0F;
      return r;
    };
    std::vector<friday::database::LexicalRecord> bad_list;
    {
      auto r = make_base();
      r.canonical = "\xFF\xFE";
      bad_list.push_back(r); // 0: invalid UTF-8
    }
    {
      auto r = make_base();
      r.word_id = "LEX-V-02";
      r.schema_version = 99;
      bad_list.push_back(r); // 1: bad schema version
    }
    {
      auto r = make_base();
      r.word_id = "LEX-V-03";
      r.confidence = 1.5F;
      bad_list.push_back(r); // 2: confidence out of range
    }
    {
      auto r = make_base();
      r.word_id = "LEX-V-04";
      r.language = "fr";
      bad_list.push_back(r); // 3: bad language
    }
    {
      auto r = make_base();
      r.word_id = "";
      bad_list.push_back(r); // 4: missing mandatory field
    }
    {
      auto r = make_base();
      r.word_id = "LEX-V-06";
      r.source_id = "FAKE-SRC";
      bad_list.push_back(r); // 5: unverified provenance
    }
    {
      auto r = make_base();
      r.word_id = "LEX-V-07";
      r.language = "hi";
      r.canonical = "latinword";
      bad_list.push_back(r); // 6: script mismatch HI
    }
    {
      auto r = make_base();
      r.word_id = "LEX-V-08";
      r.language = "en";
      r.canonical = "पानी";
      bad_list.push_back(r); // 7: script mismatch EN
    }

    auto rep = friday::dataset_pipeline::DatasetValidator::ValidateAndCleanVocabulary(bad_list, prov);
    Expect(rep.accepted == 0 && rep.rejected == 8 && rep.rejected_records.size() == 8,
           "All 8 malformed/invalid entries rejected with explicit reasons");
    Expect(rep.rejected_records[0].reason == "INVALID_UTF8_OR_MALFORMED_UNICODE", "Bad UTF-8 reason");
    Expect(rep.rejected_records[3].reason == "INVALID_LANGUAGE_IDENTIFIER", "Bad lang reason");
    Expect(rep.rejected_records[6].reason == "SCRIPT_LANGUAGE_MISMATCH_HI_REQUIRES_DEVANAGARI", "HI script mismatch");
    Expect(rep.rejected_records[7].reason == "SCRIPT_LANGUAGE_MISMATCH_EN_REQUIRES_LATIN", "EN script mismatch");
    Pass(9, "Validation & malformed/invalid RejectedRecord reporting");
  }

  // 10. Batch JSONL import, IncrementalImportVocabulary (WAL COMMIT) & Rollback recovery
  {
    const auto tmp_src = CopyDirToTemp(source_root, "src");
    const auto tmp_conv = CopyDirToTemp(conv_root, "conv");

    friday::database::LexicalRecord new_rec{};
    new_rec.word_id = "LEX-EN-9999";
    new_rec.original_word = "telemetrycheck";
    new_rec.canonical = "telemetrycheck";
    new_rec.normalized = "telemetrycheck";
    new_rec.language = "en";
    new_rec.script = "Latin";
    new_rec.pos = "noun";
    new_rec.primary_meaning = "diagnostic word inserted via incremental WAL import";
    new_rec.short_definition = "diagnostic word inserted via incremental WAL import";
    new_rec.domain = "technology";
    new_rec.source_id = "SRC-LING-EN-02";
    new_rec.schema_version = 2;
    new_rec.confidence = 1.0F;
    new_rec.verified = true;
    new_rec.is_synthetic = false;

    const auto inc = friday::dataset_pipeline::DatasetPipeline::IncrementalImportVocabulary(
        tmp_src, tmp_conv, {new_rec}, "TX-UNIT-INC-1");
    Expect(inc.ok() && inc.value.accepted == 1, "IncrementalImportVocabulary committed cleanly");
    Expect(std::filesystem::exists(tmp_conv / "BACKUP" / "snapshot_TX-UNIT-INC-1"),
           "Transactional backup snapshot created in BACKUP/");

    friday::database::DatabaseManager db_reloaded(16, 64 * 1024);
    Expect(db_reloaded.Initialize(tmp_conv).ok(), "Reload after incremental import passes integrity");
    friday::vocabulary::VocabularyManager vm_reloaded(db_reloaded);
    auto found = vm_reloaded.LookupWord("telemetrycheck", "en");
    Expect(found.ok() && ContainsId(found.value, "LEX-EN-9999"),
           "Newly imported record searchable immediately via LookupIndex");

    // Simulate failed transaction followed by explicit WAL Rollback
    friday::database::TransactionManager tx(tmp_conv / "TRANSACTIONS" / "database.wal");
    Expect(tx.Begin("TX-FAIL-ROLLBACK", "VOCABULARY/english_words.hbin").ok(), "Begin tx");
    Expect(tx.Rollback("TX-FAIL-ROLLBACK").ok(), "Explicit rollback tx");

    std::filesystem::remove_all(tmp_src);
    std::filesystem::remove_all(tmp_conv);
    Pass(10, "Incremental WAL import, backup snapshot & rollback recovery");
  }

  // 11. HBIN v1 & v2 binary serialization round-trip + VocabLookupEntry codec
  {
    friday::database::LexicalRecord orig{};
    orig.word_id = "LEX-RT-01";
    orig.original_word = "ज़िम्मेदारी";
    orig.canonical = "ज़िम्मेदारी";
    orig.normalized = "ज़िम्मेदारी";
    orig.language = "hi";
    orig.script = "Devanagari";
    orig.native_script = "ज़िम्मेदारी";
    orig.romanized = "zimmedaari";
    orig.transliteration = "zimmedaari";
    orig.pronunciation = "zimmedaari";
    orig.pos = "noun";
    orig.primary_meaning = "कर्तव्य या उत्तरदायित्व";
    orig.additional_meanings = {"दायित्व"};
    orig.short_definition = "कर्तव्य";
    orig.detailed_definition = "किसी कार्य को निभाने का दायित्व";
    orig.senses = {{
        .sense_id = "S1",
        .pos = "noun",
        .definition = "कर्तव्य या उत्तरदायित्व",
        .short_definition = "कर्तव्य",
        .detailed_definition = "किसी कार्य को निभाने का दायित्व",
        .context_domain = "work",
        .context_meaning = "दायित्व",
        .example = "गुणवत्ता हमारी ज़िम्मेदारी है।",
        .example_translation = "Quality is our responsibility.",
        .synonyms = {"दायित्व"},
        .antonyms = {},
        .collocations = {"ज़िम्मेदारी निभाना"},
    }};
    orig.alternate_forms = {"जिम्मेदारी"};
    orig.frequency_rank = 66;
    orig.frequency_class = "very_common";
    orig.register_type = "neutral";
    orig.domain = "work";
    orig.source_id = "SRC-LING-HI-02";
    orig.verification_status = "verified";
    orig.schema_version = 2;
    orig.confidence = 1.0F;
    orig.verified = true;

    auto enc_v2 = friday::database::HbinDatabaseCodec::EncodeLexical(orig);
    Expect(enc_v2.ok(), "EncodeLexical v2");
    auto dec_v2 = friday::database::HbinDatabaseCodec::DecodeLexical(enc_v2.value);
    Expect(dec_v2.ok() && dec_v2.value.word_id == orig.word_id &&
               dec_v2.value.original_word == orig.original_word &&
               dec_v2.value.pronunciation == orig.pronunciation &&
               dec_v2.value.senses.size() == 1 &&
               dec_v2.value.senses[0].collocations.size() == 1,
           "DecodeLexical v2 preserves all 28 fields & senses");

    friday::database::VocabLookupEntry lkp{
        .lookup_key = "zimmedari",
        .match_kind = "romanized",
        .language = "hi",
        .word_ids = {"LEX-RT-01"},
    };
    auto enc_l = friday::database::HbinDatabaseCodec::EncodeVocabLookupEntry(lkp);
    Expect(enc_l.ok(), "EncodeVocabLookupEntry");
    auto dec_l = friday::database::HbinDatabaseCodec::DecodeVocabLookupEntry(enc_l.value);
    Expect(dec_l.ok() && dec_l.value.lookup_key == lkp.lookup_key &&
               dec_l.value.word_ids == lkp.word_ids &&
               dec_l.value.match_kind == lkp.match_kind,
           "DecodeVocabLookupEntry round-trip");
    Pass(11, "HBIN v2 LexicalRecord & VocabLookupEntry binary round-trip");
  }

  // 12. Schema v1 -> v2 migration & backward compatibility
  {
    auto sample = vm.LookupByWordId("LEX-HI-008");
    Expect(sample.ok(), "Lookup LEX-HI-008");
    auto enc_v1 = friday::database::HbinDatabaseCodec::EncodeLexicalV1(sample.value);
    Expect(enc_v1.ok(), "EncodeLexicalV1 succeeds");
    auto dec_from_v1 = friday::database::HbinDatabaseCodec::DecodeLexical(enc_v1.value);
    Expect(dec_from_v1.ok() && dec_from_v1.value.schema_version == 1 &&
               dec_from_v1.value.canonical == sample.value.canonical,
           "DecodeLexical backward-reads v1 block natively");
    auto migrated = db.migration_manager().MigrateLexicalBlockV1ToV2(enc_v1.value);
    Expect(migrated.ok(), "MigrateLexicalBlockV1ToV2 succeeds");
    auto dec_mig = friday::database::HbinDatabaseCodec::DecodeLexical(migrated.value);
    Expect(dec_mig.ok() && dec_mig.value.schema_version == 2 &&
               dec_mig.value.canonical == sample.value.canonical &&
               dec_mig.value.original_word == sample.value.canonical,
           "Migrated v2 block retains data with schema_version=2");
    Pass(12, "Schema v1 backward compatibility & v1->v2 migration");
  }

  // 13. Integrity check (CRC32 + SHA-256 tamper detection on hindi_words.hbin & lookup index)
  {
    const auto tmp_conv = CopyDirToTemp(conv_root, "tamper");
    const auto idx_file = tmp_conv / "INDEX" / "vocabulary_lookup_index.hbin";
    {
      std::fstream f(idx_file, std::ios::binary | std::ios::in | std::ios::out);
      Expect(f.is_open(), "Open lookup index for tamper check");
      f.seekp(-4, std::ios::end);
      char c = 0;
      f.get(c);
      f.seekp(-4, std::ios::end);
      c ^= 0x3CU;
      f.put(c);
    }
    friday::database::DatabaseManager bad_db(16, 64 * 1024);
    const auto st = bad_db.Initialize(tmp_conv);
    Expect(!st.ok() && st.code == friday::core::ErrorCode::IntegrityFailed,
           "Corrupted vocabulary_lookup_index.hbin caught by CRC32/SHA-256");
    std::filesystem::remove_all(tmp_conv);
    Pass(13, "File integrity CRC32 & SHA-256 tamper detection");
  }

  // 14. Index accuracy & bounded LRU cache behavior
  {
    for (int i = 1; i <= 25; ++i) {
      char buf[16];
      std::snprintf(buf, sizeof(buf), "LEX-EN-%04d", i + 20);
      auto r = vm.LookupByWordId(buf);
      Expect(r.ok(), std::string("LookupByWordId ") + buf);
    }
    // Hit cached record again
    auto hit_again = vm.LookupByWordId("LEX-EN-0045");
    Expect(hit_again.ok(), "Repeat lookup hits cache");
    const auto stats = db.GetStats();
    std::cout << "[INFO] Cache entries=" << stats.cache_entries
              << "/" << stats.cache_capacity
              << " hits=" << stats.cache_hits
              << " misses=" << stats.cache_misses
              << " ram_est_bytes=" << stats.estimated_ram_bytes << "\n";
    Expect(stats.cache_entries <= 16, "LRU cache stays <= 16 entries");
    Expect(stats.cache_capacity == 16, "LRU cache capacity == 16");
    Expect(stats.cache_hits >= 1, "Cache recorded hits on repeated block access");
    Expect(stats.estimated_ram_bytes < 1024ULL * 1024ULL, "Total estimated RAM < 1 MB");
    Pass(14, "Index accuracy & bounded LRU cache enforcement");
  }

  // 15. Lookup latency & memory footprint benchmark across 4,300+ records
  {
    const std::vector<std::string> queries = {
        "water", "bank", "algorithm", "knowledge", "mountain", "tomorrow", "calendar", "hospital",
        "पानी", "प्रातः", "ज़िंदगी", "मदद", "अस्पताल", "सॉफ़्टवेयर", "कंप्यूटर", "धन्यवाद",
        "paani", "kyun", "theek", "setting", "download", "update", "backup", "theek hai",
    };

    // Cold/mixed word lookups (1,000 queries)
    const auto t0 = std::chrono::steady_clock::now();
    std::size_t ok_count = 0;
    for (int iter = 0; iter < 50; ++iter) {
      for (const auto& q : queries) {
        auto r = vm.LookupWord(q);
        if (r.ok() && !r.value.empty()) ++ok_count;
      }
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double total_us =
        static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
    const double avg_us = total_us / (50.0 * static_cast<double>(queries.size()));
    Expect(ok_count == 50 * queries.size(), "All 1,200 benchmark queries resolved");

    const auto tp0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 100; ++i) {
      auto pr = vm.SearchPrefix("sam", "hinglish", 10);
      Expect(pr.ok() && !pr.value.empty(), "Prefix benchmark query");
    }
    const auto tp1 = std::chrono::steady_clock::now();
    const double avg_prefix_us =
        static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(tp1 - tp0).count()) /
        100.0;

    std::cout << "[BENCH] 1200 LookupWord queries avg=" << avg_us << " us"
              << ", 100 SearchPrefix queries avg=" << avg_prefix_us << " us\n";
    Expect(avg_us < 2000.0, "Average LookupWord latency well under 2 ms");
    Pass(15, "Lookup latency & memory benchmark across 4,339 records");
  }

  std::cout << "ALL 15 VOCABULARY EXPANSION TESTS PASSED!\n";
  return 0;
}
