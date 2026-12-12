#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace friday::database {

// Extended HBIN v1.0 block types for Conversational Knowledge Database.
// Preserves full HBIN v1.0 32-byte FileHeader + 20-byte BlockHeader compatibility.
enum class DbBlockType : std::uint16_t {
  // CORE
  ManifestEntry = 0x1001,
  SchemaEntry = 0x1002,
  VersionEntry = 0x1003,
  IntegrityEntry = 0x1004,
  EntityEntry = 0x1005,
  RelationEntry = 0x1006,

  // ALPHABET
  CharacterEntry = 0x1101,
  PhoneticUnitEntry = 0x1102,
  GraphemeEntry = 0x1103,

  // VOCABULARY
  LexicalEntry = 0x1201,
  WordFormEntry = 0x1202,
  FrequencyEntry = 0x1203,
  SpellingVariantEntry = 0x1204,
  AbbreviationEntry = 0x1205,
  VocabLookupEntry = 0x1206,

  // MORPHOLOGY
  MorphemeEntry = 0x1301,
  InflectionPatternEntry = 0x1302,
  WordFormationEntry = 0x1303,
  MorphLookupEntry = 0x1304,

  // GRAMMAR & SENTENCE
  GrammarRuleEntry = 0x1401,
  SentencePatternEntry = 0x1402,
  GrammarLookupEntry = 0x1403,

  // SEMANTICS
  SemanticSenseEntry = 0x1501,
  SemanticRelationEntry = 0x1502,
  ConceptEntry = 0x1503,
  FigurativeEntry = 0x1504,

  // INTENT & DIALOGUE & CONTEXT & PRAGMATICS & RESPONSE
  IntentEntry = 0x1601,
  DialogueTurnEntry = 0x1701,
  ContextRuleEntry = 0x1801,
  MultilingualEntry = 0x1901,
  PragmaticEntry = 0x1A01,
  ResponseKnowledgeEntry = 0x1B01,

  // TRAINING DATA & PROVENANCE
  DatasetSampleEntry = 0x1C01,
  DatasetManifestEntry = 0x1C02,
  DatasetStatsEntry = 0x1C03,
  ProvenanceEntry = 0x1C04,

  // INDEX & SYSTEM
  GlobalIndexEntry = 0x1D01,
  SchemaVersionEntry = 0x1E01,
  MigrationEntry = 0x1E02,
  HealthEntry = 0x1E03,

  // RUNTIME CONFIGURATION
  RuntimeConfigEntry = 0x1F01,
};

enum class DbFileType : std::uint16_t {
  DbCore = 0x0010,
  DbAlphabet = 0x0011,
  DbVocabulary = 0x0012,
  DbMorphology = 0x0013,
  DbGrammar = 0x0014,
  DbSemantics = 0x0015,
  DbSentence = 0x0016,
  DbIntent = 0x0017,
  DbDialogue = 0x0018,
  DbContext = 0x0019,
  DbMultilingual = 0x001A,
  DbPragmatics = 0x001B,
  DbResponse = 0x001C,
  DbTrainingShard = 0x001D,
  DbIndex = 0x001E,
  DbSystem = 0x001F,
  DbConfig = 0x0020,
};

struct CharacterRecord {
  std::string char_id;
  std::uint32_t codepoint{0};
  std::string utf8_char;
  std::string script;         // Latin | Devanagari | Common
  std::string category;       // vowel | consonant | matra | virama | digit | punctuation | whitespace
  std::string case_fold;
  std::string phonetic_ipa;
  std::string romanized;
  bool is_combining{false};
  bool is_word_boundary{false};
  std::string source_id;
};

struct LexicalSense {
  std::string sense_id;
  std::string pos;
  std::string definition;           // Primary sense meaning (backward-compatible)
  std::string short_definition;
  std::string detailed_definition;
  std::string context_domain;
  std::string context_meaning;
  std::string example;
  std::string example_translation;
  std::vector<std::string> synonyms;
  std::vector<std::string> antonyms;
  std::vector<std::string> collocations;
};

struct LexicalRecord {
  std::string word_id;
  std::string original_word;        // Original authored word representation
  std::string canonical;            // Canonical form (matches original_word when present)
  std::string normalized;           // Normalized lookup representation
  std::string language;             // en | hi | hinglish
  std::string script;               // Latin | Devanagari | Mixed
  std::string native_script;        // Devanagari for HI/Romanized HI; Latin for EN
  std::string romanized;            // Romanized form for HI/Hinglish
  std::string transliteration;      // Backward-compatible alias synced with romanized
  std::string pronunciation;        // Readable pronunciation representation where verified
  std::string ipa;                  // Optional verified IPA transcription
  std::string syllables;            // Syllable breakdown where applicable
  std::string pos;                  // Part(s) of speech (pipe-separated if multiple)
  std::string primary_meaning;      // Primary meaning summary
  std::vector<std::string> additional_meanings;
  std::string short_definition;
  std::string detailed_definition;
  std::vector<LexicalSense> senses;
  std::string root_word;
  std::string prefixes;
  std::string suffixes;
  std::vector<std::string> inflected_forms;
  std::vector<std::string> derived_forms;
  std::vector<std::string> alternate_forms;   // Alternate spellings / Romanized variants
  std::vector<std::string> collocations;      // Common word collocations
  std::uint32_t frequency_rank{0};
  std::string frequency_class;      // very_common | common | uncommon | rare
  std::string register_type;        // formal | informal | neutral | polite | slang
  std::string domain;
  std::string dialect_region;       // Regional/dialect tag where verified
  bool is_slang{false};
  std::string slang_category;
  std::vector<std::string> related_word_ids;
  std::string source_id;
  std::string verification_status{"verified"};  // verified | curated | synthetic_verified | unverified
  std::uint16_t schema_version{2};
  float confidence{1.0F};
  bool verified{true};
  bool is_synthetic{false};
};

struct VocabLookupEntry {
  std::string lookup_key;
  std::string match_kind;           // canonical | normalized | romanized | variant | inflection | pronunciation
  std::string language;             // en | hi | hinglish
  std::vector<std::string> word_ids;
};

struct MorphologyRecord {
  // V1 core fields (preserved for backward compatibility)
  std::string morph_id;
  std::string language;             // en | hi | hinglish
  std::string morph_type;           // root | prefix | suffix | inflection | derivation | compound | word_formation | conjugation | declension
  std::string morpheme;             // primary affix or pattern marker
  std::string base_form;            // base word / citation input
  std::string transformed_form;     // inflected / derived surface form
  std::string grammatical_features; // e.g. "number=plural;gender=fem;tense=present"
  std::string example;              // primary example sentence
  std::string source_id;
  bool verified{true};

  // V2 expanded fields (Morphology Database Expansion v1)
  std::string base_word_id;         // Foreign key to LexicalRecord::word_id (optional)
  std::string script;               // Latin | Devanagari | Mixed
  std::string root_word;            // Linguistic root / Sanskrit-Hindi dhatu / English root
  std::string lemma;                // Dictionary citation form
  std::string stem;                 // Inflectional stem
  std::string inflected_form;       // Exact inflected/derived form (synced with transformed_form)
  std::string normalized_form;      // Unicode NFC normalized lookup form
  std::string romanized_form;       // Romanized form for Hindi / Hinglish
  std::string pos;                  // Part of speech of the form
  std::string morph_category;       // plural | past | past_participle | present_participle | 3sg_present | comparative | superlative | gender_fem | oblique_sg | oblique_pl | causative | prefix | suffix | derivation | compound | ...
  std::string inflection_type;      // regular | irregular | suppletive | stem_change | affixal | invariant | code_switched
  std::string prefix;
  std::string suffix;
  std::string derivation_info;
  std::string transformation_rule;
  bool is_irregular{false};
  std::vector<std::string> alternate_spellings; // Hinglish/Hindi spelling variants mapped to this grammatical form
  std::vector<std::string> examples;
  std::vector<std::string> related_word_ids;    // Linked LexicalRecord word_ids
  std::string verification_status{"verified"};  // verified | curated | synthetic_verified | unverified
  float confidence{1.0F};
  bool is_synthetic{false};
  std::uint16_t schema_version{2};
};

struct MorphLookupEntry {
  std::string lookup_key;
  std::string match_kind;           // inflected | lemma | root | stem | romanized | variant | word_id | pos
  std::string language;             // en | hi | hinglish
  std::vector<std::string> morph_ids;
};

struct GrammarRecord {
  // V1 core fields (preserved for backward compatibility)
  std::string grammar_id;
  std::string language;       // en | hi | hinglish
  std::string category;       // nouns | verbs | postpositions | tenses | agreement | exceptions ...
  std::string title;
  std::string rule_statement;
  std::string structure_pattern;
  std::string positive_example;
  std::string negative_example;
  std::string correction_example;
  std::string exception_note;
  std::string source_id;
  bool verified{true};

  // V2 expanded fields (Grammar Database Expansion v1)
  std::string subcategory;
  std::string script;         // Latin | Devanagari | Mixed
  std::vector<std::string> applicable_pos;
  std::vector<std::string> required_features;
  std::string word_order_constraints;
  std::string agreement_conditions;
  std::vector<std::string> vocabulary_dependencies;
  std::vector<std::string> morphology_dependencies;
  std::vector<std::string> positive_examples;
  std::vector<std::string> negative_examples;
  std::vector<std::string> exception_cases;
  std::vector<std::string> related_rule_ids;
  std::string verification_status{"verified"};
  float confidence{1.0F};
  std::uint16_t schema_version{2};
  bool is_synthetic{false};
};

struct SentencePatternRecord {
  // V1 core fields (preserved for backward compatibility)
  std::string pattern_id;
  std::string language;
  std::string sentence_type;  // question | statement | command | negative | conditional | complex
  std::string pattern_template;
  std::string word_order;     // SVO | SOV | Mixed
  std::string dependency_notes;
  std::string example;
  std::string equivalent_concept_id;
  std::string source_id;
  bool is_synthetic{false};

  // V2 expanded fields (Grammar Database Expansion v1)
  std::string script;         // Latin | Devanagari | Mixed
  std::vector<std::string> phrase_structures;
  std::string clause_structure;
  std::string subject_predicate_pattern;
  std::vector<std::string> agreement_rules;
  std::string word_order_rules;
  std::vector<std::string> related_grammar_ids;
  std::vector<std::string> examples;
  std::string verification_status{"verified"};
  float confidence{1.0F};
  std::uint16_t schema_version{2};
};

struct GrammarLookupEntry {
  std::string lookup_key;
  std::string match_kind;     // category | subcategory | pos | pattern_token | sentence_type | word_order
  std::string language;       // en | hi | hinglish
  std::vector<std::string> record_ids;
};

struct SemanticRecord {
  std::string semantic_id;
  std::string relation_type;  // meaning | polysemy | synonym | antonym | homonym | homophone | role | concept | idiom | metaphor | phrasal | cause_effect | part_whole
  std::string source_term;
  std::string target_term;
  std::string concept_id;
  std::string explanation;
  std::string context_cue;
  bool interchangeable{false};
  std::string language;
  std::string source_id;
  bool verified{true};
};

struct IntentRecord {
  std::string intent_id;
  std::string intent_name;
  std::string category;       // question | request | command | confirmation | correction | emotional | conversational | indirect
  std::string description;
  std::string language;
  std::vector<std::string> examples;
  std::vector<std::string> required_slots;
  std::string context_requirement;
  std::vector<std::string> related_intents;
  std::string ambiguity_condition;
  std::string expected_response_category;
  std::string source_id;
  bool is_synthetic{false};
};

struct DialogueTurnRecord {
  std::string conversation_id;
  std::uint32_t turn_id{0};
  std::string speaker_role;   // user | assistant
  std::string original_text;
  std::string language;
  std::string normalized_text;
  std::string intent;
  std::vector<std::string> entities;
  std::vector<std::string> context_references;
  std::string expected_response_category;
  std::string grammar_annotation;
  std::string semantic_annotation;
  std::string source_id;
  bool is_synthetic{false};
};

struct ContextKnowledgeRecord {
  std::string context_id;
  std::string context_type;   // contextual_meaning | reference_resolution | pronoun_resolution | temporal | ambiguity | topic_continuity
  std::string language;
  std::string prior_turn;
  std::string current_turn;
  std::string resolved_target;
  std::string disambiguation_question;
  std::string explanation;
  std::string source_id;
  bool is_synthetic{false};
};

struct MultilingualRecord {
  std::string multi_id;
  std::string record_kind;    // language | detection | mapping | hinglish_pattern | code_switch | transliteration | equivalence | grammar_diff
  std::string concept_id;
  std::string english_text;
  std::string hindi_devanagari;
  std::string hinglish_roman;
  std::string grammar_note;
  std::string script_hint;
  std::string source_id;
  bool verified{true};
};

struct PragmaticsRecord {
  std::string prag_id;
  std::string category;       // politeness | tone | implied | indirect_request | expectation | sarcasm | discourse
  std::string language;
  std::string surface_expression;
  std::string intended_meaning;
  std::string register_level;
  std::string response_guidance;
  std::string source_id;
  bool is_synthetic{false};
};

struct ResponseKnowledgeRecord {
  std::string resp_id;
  std::string category;       // construction | grammar_gen | template | variation | relevance | validation | uncertainty
  std::string language;
  std::string intent;
  std::string pattern;
  std::vector<std::string> variations;
  std::string coherence_rule;
  std::string source_id;
  bool is_synthetic{false};
};

struct DatasetSampleRecord {
  std::string sample_id;
  std::string split;          // raw | cleaned | normalized | annotated | train | validation | test
  std::string language;
  std::string input_text;
  std::vector<std::string> context_turns;
  std::string intent;
  std::string target_response;
  float quality_score{1.0F};
  std::string source_id;
  std::string license;
  bool is_synthetic{false};
};

struct ProvenanceRecord {
  std::string source_id;
  std::string source_name;
  std::string source_url;
  std::string license;
  std::string retrieval_date;
  std::string version;
  std::string attribution;
  std::string processing_history;
  bool verified_linguistic{true};
};

struct DbIndexEntry {
  std::string record_id;
  std::string domain;         // ALPHABET | VOCABULARY | MORPHOLOGY | GRAMMAR | SEMANTICS | SENTENCE | INTENT | DIALOGUE | CONTEXT | MULTILINGUAL | PRAGMATICS | RESPONSE | TRAINING_DATA
  std::string sub_key;        // canonical word, category, intent name, etc.
  std::string language;
  std::string relative_path;
  std::uint64_t block_offset{0};
  std::uint32_t block_total_size{0};
  std::uint16_t block_type{0};
};

struct DbIntegrityEntry {
  std::string relative_path;
  std::uint64_t file_size{0};
  std::uint32_t record_count{0};
  std::uint32_t header_crc32{0};
  std::uint32_t payload_crc32{0};
  std::array<std::uint8_t, 32> sha256_digest{};
};

struct DbManifestEntry {
  std::string relative_path;
  std::string domain;
  std::uint32_t record_count{0};
  std::uint16_t file_type{0};
  std::string schema_version;
};

struct DbVersionInfo {
  std::string db_id{"FRIDAY-CONVERSATIONAL-DB"};
  std::string db_version{"1.0.0"};
  std::uint32_t db_version_packed{(1U << 16U)};
  std::uint16_t hbin_schema_major{1};
  std::uint16_t hbin_schema_minor{0};
  std::uint32_t total_files{0};
  std::uint32_t total_records{0};
  std::string created_date{"2026-12-12"};
};

struct DbStats {
  bool initialized{false};
  bool integrity_verified{false};
  std::uint32_t total_files{0};
  std::uint32_t total_indexed_records{0};
  std::uint32_t cache_entries{0};
  std::uint32_t cache_capacity{0};
  std::uint64_t cache_hits{0};
  std::uint64_t cache_misses{0};
  std::uint64_t disk_block_reads{0};
  std::uint64_t estimated_ram_bytes{0};
  std::string db_version;
};

struct RuntimeConfig {
  std::string config_id{"FRIDAY-RUNTIME-CONFIG"};
  std::uint16_t schema_version{1};
  std::string version{"1.0.0"};
  std::string environment{"production"};
  std::string assistant_identity{"FRIDAY"};
  std::string voice_profile{"female_default"};
  bool offline_only{true};
  bool assistant_enabled_by_default{false};
  bool strict_integrity_check{true};
  std::uint32_t rules_cache_capacity{32};
  std::uint32_t db_cache_entries{64};
  std::uint32_t db_cache_max_bytes{262144};
  std::uint32_t audio_sample_rate_hz{16000};
  std::uint16_t audio_channels{1};
  std::uint16_t audio_frame_ms{20};
  std::uint32_t vad_silence_threshold_ms{800};
  bool echo_cancellation_enabled{true};
  bool barge_in_enabled{true};
  std::string default_language{"auto"};
  std::vector<std::string> supported_languages{"en", "hi", "hinglish"};
  std::uint16_t max_context_turns{4};
  std::uint32_t max_memory_budget_mb{64};
  bool migrated_from_v1{false};
};

}  // namespace friday::database
