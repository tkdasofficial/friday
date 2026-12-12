#include "friday/dataset_pipeline/dataset_pipeline.hpp"

#include <cctype>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "friday/tokenizer/unicode_processor.hpp"

namespace friday::dataset_pipeline {

namespace {

struct JsonValue {
  enum class Type { Null, Bool, Number, String, Array, Object };
  Type type{Type::Null};
  bool bool_val{false};
  double num_val{0.0};
  std::string str_val;
  std::vector<JsonValue> arr_val;
  std::unordered_map<std::string, JsonValue> obj_val;

  [[nodiscard]] std::string AsString(const std::string& def = "") const {
    return type == Type::String ? str_val : def;
  }
  [[nodiscard]] bool AsBool(bool def = false) const {
    return type == Type::Bool ? bool_val : def;
  }
  [[nodiscard]] double AsDouble(double def = 0.0) const {
    return type == Type::Number ? num_val : def;
  }
  [[nodiscard]] std::uint32_t AsUInt(std::uint32_t def = 0) const {
    return type == Type::Number ? static_cast<std::uint32_t>(num_val) : def;
  }
  [[nodiscard]] std::vector<std::string> AsStringArray() const {
    std::vector<std::string> out;
    if (type != Type::Array) return out;
    out.reserve(arr_val.size());
    for (const auto& item : arr_val) {
      if (item.type == Type::String) out.push_back(item.str_val);
    }
    return out;
  }
  [[nodiscard]] const JsonValue& Field(const std::string& key) const {
    static const JsonValue kNull{};
    if (type != Type::Object) return kNull;
    auto it = obj_val.find(key);
    return it == obj_val.end() ? kNull : it->second;
  }
};

class JsonParser {
 public:
  explicit JsonParser(std::string_view src) : src_(src) {}

  [[nodiscard]] bool Parse(JsonValue& out) {
    SkipWs();
    if (!ParseValue(out)) return false;
    SkipWs();
    return pos_ == src_.size();
  }

 private:
  void SkipWs() {
    while (pos_ < src_.size() &&
           std::isspace(static_cast<unsigned char>(src_[pos_]))) {
      ++pos_;
    }
  }

  bool ParseValue(JsonValue& out) {
    SkipWs();
    if (pos_ >= src_.size()) return false;
    const char c = src_[pos_];
    if (c == '{') return ParseObject(out);
    if (c == '[') return ParseArray(out);
    if (c == '"') {
      out.type = JsonValue::Type::String;
      return ParseString(out.str_val);
    }
    if (c == 't' && src_.substr(pos_, 4) == "true") {
      pos_ += 4;
      out.type = JsonValue::Type::Bool;
      out.bool_val = true;
      return true;
    }
    if (c == 'f' && src_.substr(pos_, 5) == "false") {
      pos_ += 5;
      out.type = JsonValue::Type::Bool;
      out.bool_val = false;
      return true;
    }
    if (c == 'n' && src_.substr(pos_, 4) == "null") {
      pos_ += 4;
      out.type = JsonValue::Type::Null;
      return true;
    }
    if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
      return ParseNumber(out);
    }
    return false;
  }

  bool ParseHex4(std::uint32_t& out) {
    if (pos_ + 4 > src_.size()) return false;
    std::uint32_t val = 0;
    for (int i = 0; i < 4; ++i) {
      const char ch = src_[pos_++];
      val <<= 4U;
      if (ch >= '0' && ch <= '9') val |= static_cast<std::uint32_t>(ch - '0');
      else if (ch >= 'a' && ch <= 'f') val |= static_cast<std::uint32_t>(10 + ch - 'a');
      else if (ch >= 'A' && ch <= 'F') val |= static_cast<std::uint32_t>(10 + ch - 'A');
      else return false;
    }
    out = val;
    return true;
  }

  bool ParseString(std::string& out) {
    if (pos_ >= src_.size() || src_[pos_] != '"') return false;
    ++pos_;
    out.clear();
    while (pos_ < src_.size()) {
      const char c = src_[pos_++];
      if (c == '"') return true;
      if (c == '\\') {
        if (pos_ >= src_.size()) return false;
        const char esc = src_[pos_++];
        switch (esc) {
          case '"': out.push_back('"'); break;
          case '\\': out.push_back('\\'); break;
          case '/': out.push_back('/'); break;
          case 'b': out.push_back('\b'); break;
          case 'f': out.push_back('\f'); break;
          case 'n': out.push_back('\n'); break;
          case 'r': out.push_back('\r'); break;
          case 't': out.push_back('\t'); break;
          case 'u': {
            std::uint32_t cp = 0;
            if (!ParseHex4(cp)) return false;
            if (cp >= 0xD800U && cp <= 0xDBFFU) {
              if (pos_ + 6 <= src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                pos_ += 2;
                std::uint32_t low = 0;
                if (!ParseHex4(low) || low < 0xDC00U || low > 0xDFFFU) return false;
                cp = 0x10000U + (((cp - 0xD800U) << 10U) | (low - 0xDC00U));
              } else {
                return false;
              }
            }
            out += tokenizer::UnicodeProcessor::EncodeUtf8(cp);
            break;
          }
          default: out.push_back(esc); break;
        }
      } else {
        out.push_back(c);
      }
    }
    return false;
  }

  bool ParseNumber(JsonValue& out) {
    const std::size_t start = pos_;
    if (src_[pos_] == '-') ++pos_;
    while (pos_ < src_.size() &&
           (std::isdigit(static_cast<unsigned char>(src_[pos_])) || src_[pos_] == '.' ||
            src_[pos_] == 'e' || src_[pos_] == 'E' || src_[pos_] == '+' || src_[pos_] == '-')) {
      ++pos_;
    }
    std::string num_str(src_.substr(start, pos_ - start));
    out.type = JsonValue::Type::Number;
    out.num_val = std::stod(num_str);
    return true;
  }

  bool ParseArray(JsonValue& out) {
    ++pos_;  // '['
    out.type = JsonValue::Type::Array;
    out.arr_val.clear();
    SkipWs();
    if (pos_ < src_.size() && src_[pos_] == ']') {
      ++pos_;
      return true;
    }
    while (pos_ < src_.size()) {
      JsonValue item;
      if (!ParseValue(item)) return false;
      out.arr_val.push_back(std::move(item));
      SkipWs();
      if (pos_ < src_.size() && src_[pos_] == ',') {
        ++pos_;
        continue;
      }
      if (pos_ < src_.size() && src_[pos_] == ']') {
        ++pos_;
        return true;
      }
      return false;
    }
    return false;
  }

  bool ParseObject(JsonValue& out) {
    ++pos_;  // '{'
    out.type = JsonValue::Type::Object;
    out.obj_val.clear();
    SkipWs();
    if (pos_ < src_.size() && src_[pos_] == '}') {
      ++pos_;
      return true;
    }
    while (pos_ < src_.size()) {
      SkipWs();
      std::string key;
      if (!ParseString(key)) return false;
      SkipWs();
      if (pos_ >= src_.size() || src_[pos_] != ':') return false;
      ++pos_;
      JsonValue val;
      if (!ParseValue(val)) return false;
      out.obj_val.emplace(std::move(key), std::move(val));
      SkipWs();
      if (pos_ < src_.size() && src_[pos_] == ',') {
        ++pos_;
        continue;
      }
      if (pos_ < src_.size() && src_[pos_] == '}') {
        ++pos_;
        return true;
      }
      return false;
    }
    return false;
  }

  std::string_view src_;
  std::size_t pos_{0};
};

std::vector<std::string> SplitDelim(std::string_view s, char delim) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (start <= s.size()) {
    const std::size_t end = s.find(delim, start);
    if (end == std::string_view::npos) {
      parts.emplace_back(s.substr(start));
      break;
    }
    parts.emplace_back(s.substr(start, end - start));
    start = end + 1;
  }
  return parts;
}

std::vector<std::string> CleanPipeList(std::string_view s) {
  std::vector<std::string> out;
  if (s.empty() || s == "-") return out;
  for (auto& item : SplitDelim(s, '|')) {
    if (!item.empty() && item != "-") {
      out.push_back(std::move(item));
    }
  }
  return out;
}

core::Result<std::vector<JsonValue>> ReadJsonlFile(const std::filesystem::path& path) {
  std::ifstream in(path);
  if (!in.is_open()) {
    return core::Result<std::vector<JsonValue>>::Error(core::ErrorCode::NotFound,
                                                      "Missing JSONL file: " + path.string());
  }
  std::vector<JsonValue> rows;
  std::string line;
  std::size_t lineno = 0;
  while (std::getline(in, line)) {
    ++lineno;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    bool blank = true;
    for (unsigned char c : line) {
      if (!std::isspace(c)) {
        blank = false;
        break;
      }
    }
    if (blank) continue;
    JsonParser parser(line);
    JsonValue obj;
    if (!parser.Parse(obj) || obj.type != JsonValue::Type::Object) {
      return core::Result<std::vector<JsonValue>>::Error(
          core::ErrorCode::StorageCorruption,
          "Malformed JSONL at " + path.filename().string() + ":" + std::to_string(lineno));
    }
    rows.push_back(std::move(obj));
  }
  return core::Result<std::vector<JsonValue>>::Ok(std::move(rows));
}

std::string InferFrequencyClass(std::uint32_t rank) {
  if (rank == 0) return "";
  if (rank <= 150) return "very_common";
  if (rank <= 600) return "common";
  if (rank <= 2000) return "uncommon";
  return "rare";
}

database::LexicalRecord ParseLexicalFromJson(const JsonValue& j) {
  database::LexicalRecord r{};
  r.word_id = j.Field("word_id").AsString();
  r.original_word = j.Field("original_word").AsString();
  r.canonical = j.Field("canonical").AsString();
  if (r.original_word.empty()) r.original_word = r.canonical;
  if (r.canonical.empty()) r.canonical = r.original_word;

  r.normalized = j.Field("normalized").AsString();
  if (r.normalized.empty() && !r.canonical.empty()) {
    r.normalized = tokenizer::UnicodeProcessor::Normalize(r.canonical).normalized_text;
  }
  r.language = j.Field("language").AsString();
  r.script = j.Field("script").AsString();
  r.native_script = j.Field("native_script").AsString();
  r.romanized = j.Field("romanized").AsString();
  r.transliteration = j.Field("transliteration").AsString();
  if (r.romanized.empty()) r.romanized = r.transliteration;
  if (r.transliteration.empty()) r.transliteration = r.romanized;

  r.pronunciation = j.Field("pronunciation").AsString();
  r.ipa = j.Field("ipa").AsString();
  r.syllables = j.Field("syllables").AsString();
  r.pos = j.Field("pos").AsString();
  r.primary_meaning = j.Field("primary_meaning").AsString();
  r.additional_meanings = j.Field("additional_meanings").AsStringArray();
  r.short_definition = j.Field("short_definition").AsString();
  r.detailed_definition = j.Field("detailed_definition").AsString();

  const auto& senses_arr = j.Field("senses");
  if (senses_arr.type == JsonValue::Type::Array) {
    std::size_t idx = 1;
    for (const auto& sj : senses_arr.arr_val) {
      if (sj.type != JsonValue::Type::Object) continue;
      database::LexicalSense s{};
      s.sense_id = sj.Field("sense_id").AsString("S" + std::to_string(idx));
      s.pos = sj.Field("pos").AsString(r.pos);
      s.definition = sj.Field("definition").AsString();
      s.short_definition = sj.Field("short_definition").AsString();
      s.detailed_definition = sj.Field("detailed_definition").AsString();
      if (s.definition.empty()) s.definition = s.short_definition;
      s.context_domain = sj.Field("context_domain").AsString();
      s.context_meaning = sj.Field("context_meaning").AsString();
      s.example = sj.Field("example").AsString();
      s.example_translation = sj.Field("example_translation").AsString();
      s.synonyms = sj.Field("synonyms").AsStringArray();
      s.antonyms = sj.Field("antonyms").AsStringArray();
      s.collocations = sj.Field("collocations").AsStringArray();
      r.senses.push_back(std::move(s));
      ++idx;
    }
  }

  // Hydrate primary/additional meanings and sense fallback cleanly without fabrication
  if (r.senses.empty() && (!r.primary_meaning.empty() || !r.short_definition.empty())) {
    database::LexicalSense s{};
    s.sense_id = "S1";
    s.pos = r.pos;
    s.definition = !r.primary_meaning.empty() ? r.primary_meaning : r.short_definition;
    s.short_definition = r.short_definition;
    s.detailed_definition = r.detailed_definition;
    s.context_domain = j.Field("domain").AsString();
    const auto ex = j.Field("usage_examples").AsStringArray();
    const auto ex_tr = j.Field("example_translations").AsStringArray();
    if (!ex.empty()) s.example = ex[0];
    if (!ex_tr.empty()) s.example_translation = ex_tr[0];
    s.synonyms = j.Field("synonyms").AsStringArray();
    s.antonyms = j.Field("antonyms").AsStringArray();
    s.collocations = j.Field("collocations").AsStringArray();
    r.senses.push_back(std::move(s));
  }
  if (r.primary_meaning.empty() && !r.senses.empty()) {
    r.primary_meaning = r.senses[0].definition;
  }
  if (r.short_definition.empty() && !r.senses.empty()) {
    r.short_definition = !r.senses[0].short_definition.empty() ? r.senses[0].short_definition
                                                               : r.senses[0].definition;
  }
  if (r.additional_meanings.empty() && r.senses.size() > 1) {
    for (std::size_t i = 1; i < r.senses.size(); ++i) {
      if (!r.senses[i].definition.empty()) {
        r.additional_meanings.push_back(r.senses[i].definition);
      }
    }
  }

  r.root_word = j.Field("root_word").AsString();
  r.prefixes = j.Field("prefixes").AsString();
  r.suffixes = j.Field("suffixes").AsString();
  r.inflected_forms = j.Field("inflected_forms").AsStringArray();
  r.derived_forms = j.Field("derived_forms").AsStringArray();
  r.alternate_forms = j.Field("alternate_forms").AsStringArray();
  r.collocations = j.Field("collocations").AsStringArray();
  r.frequency_rank = j.Field("frequency_rank").AsUInt(0);
  r.frequency_class = j.Field("frequency_class").AsString();
  if (r.frequency_class.empty()) r.frequency_class = InferFrequencyClass(r.frequency_rank);
  r.register_type = j.Field("register_type").AsString("neutral");
  r.domain = j.Field("domain").AsString("general");
  r.dialect_region = j.Field("dialect_region").AsString();
  r.is_slang = j.Field("is_slang").AsBool(r.register_type == "slang" || r.domain == "slang");
  r.slang_category = j.Field("slang_category").AsString();
  r.related_word_ids = j.Field("related_word_ids").AsStringArray();
  r.source_id = j.Field("source_id").AsString();
  r.verification_status = j.Field("verification_status").AsString("verified");
  const auto sv = j.Field("schema_version").AsUInt(2);
  r.schema_version = static_cast<std::uint16_t>(sv);
  r.confidence = static_cast<float>(j.Field("confidence").AsDouble(1.0));
  r.verified = j.Field("verified").AsBool(true);
  r.is_synthetic = j.Field("is_synthetic").AsBool(false);
  return r;
}

database::MorphologyRecord ParseMorphologyFromJson(const JsonValue& j) {
  database::MorphologyRecord r{};
  r.morph_id = j.Field("morph_id").AsString();
  r.language = j.Field("language").AsString();
  r.morph_type = j.Field("morph_type").AsString();
  r.morpheme = j.Field("morpheme").AsString();
  r.base_form = j.Field("base_form").AsString();
  r.lemma = j.Field("lemma").AsString();
  if (r.base_form.empty()) r.base_form = r.lemma;
  if (r.lemma.empty()) r.lemma = r.base_form;

  r.transformed_form = j.Field("transformed_form").AsString();
  r.inflected_form = j.Field("inflected_form").AsString();
  if (r.transformed_form.empty()) r.transformed_form = r.inflected_form;
  if (r.inflected_form.empty()) r.inflected_form = r.transformed_form;

  r.normalized_form = j.Field("normalized_form").AsString();
  if (r.normalized_form.empty() && !r.inflected_form.empty()) {
    r.normalized_form = tokenizer::UnicodeProcessor::Normalize(r.inflected_form).normalized_text;
  }

  r.grammatical_features = j.Field("grammatical_features").AsString();
  r.example = j.Field("example").AsString();
  r.examples = j.Field("examples").AsStringArray();
  if (r.example.empty() && !r.examples.empty()) r.example = r.examples.front();
  if (r.examples.empty() && !r.example.empty()) r.examples.push_back(r.example);

  r.source_id = j.Field("source_id").AsString();
  r.verified = j.Field("verified").AsBool(true);

  r.base_word_id = j.Field("base_word_id").AsString();
  r.script = j.Field("script").AsString();
  r.root_word = j.Field("root_word").AsString();
  if (r.root_word.empty()) r.root_word = r.lemma;
  r.stem = j.Field("stem").AsString();
  if (r.stem.empty()) r.stem = r.root_word;
  r.romanized_form = j.Field("romanized_form").AsString();
  r.pos = j.Field("pos").AsString();
  r.morph_category = j.Field("morph_category").AsString();
  if (r.morph_category.empty()) r.morph_category = r.morph_type;
  r.inflection_type = j.Field("inflection_type").AsString();
  if (r.inflection_type.empty()) {
    r.inflection_type =
        (r.morph_type == "prefix" || r.morph_type == "suffix") ? "affixal" : "regular";
  }
  r.prefix = j.Field("prefix").AsString();
  if (r.prefix.empty() && r.morph_type == "prefix") r.prefix = r.morpheme;
  r.suffix = j.Field("suffix").AsString();
  if (r.suffix.empty() && r.morph_type == "suffix") r.suffix = r.morpheme;
  r.derivation_info = j.Field("derivation_info").AsString();
  r.transformation_rule = j.Field("transformation_rule").AsString();
  r.is_irregular = j.Field("is_irregular").AsBool(false);
  r.alternate_spellings = j.Field("alternate_spellings").AsStringArray();
  r.related_word_ids = j.Field("related_word_ids").AsStringArray();
  r.verification_status = j.Field("verification_status").AsString(r.verified ? "verified" : "unverified");
  r.confidence = static_cast<float>(j.Field("confidence").AsDouble(1.0));
  r.is_synthetic = j.Field("is_synthetic").AsBool(false);
  r.schema_version = static_cast<std::uint16_t>(j.Field("schema_version").AsUInt(2));
  return r;
}

database::GrammarRecord ParseGrammarFromJson(const JsonValue& j) {
  database::GrammarRecord r{};
  r.grammar_id = j.Field("grammar_id").AsString();
  r.language = j.Field("language").AsString();
  r.category = j.Field("category").AsString();
  r.subcategory = j.Field("subcategory").AsString(r.category);
  r.script = j.Field("script").AsString();
  if (r.script.empty()) {
    r.script = (r.language == "hi") ? "Devanagari" : "Latin";
  }
  r.title = j.Field("title").AsString();
  r.rule_statement = j.Field("rule_statement").AsString();
  r.structure_pattern = j.Field("structure_pattern").AsString();
  r.applicable_pos = j.Field("applicable_pos").AsStringArray();
  r.required_features = j.Field("required_features").AsStringArray();
  r.word_order_constraints = j.Field("word_order_constraints").AsString();
  r.agreement_conditions = j.Field("agreement_conditions").AsString();
  r.vocabulary_dependencies = j.Field("vocabulary_dependencies").AsStringArray();
  r.morphology_dependencies = j.Field("morphology_dependencies").AsStringArray();

  r.positive_example = j.Field("positive_example").AsString();
  r.positive_examples = j.Field("positive_examples").AsStringArray();
  if (r.positive_example.empty() && !r.positive_examples.empty()) {
    r.positive_example = r.positive_examples.front();
  }
  if (r.positive_examples.empty() && !r.positive_example.empty()) {
    r.positive_examples.push_back(r.positive_example);
  }

  r.negative_example = j.Field("negative_example").AsString();
  r.negative_examples = j.Field("negative_examples").AsStringArray();
  if (r.negative_example.empty() && !r.negative_examples.empty()) {
    r.negative_example = r.negative_examples.front();
  }
  if (r.negative_examples.empty() && !r.negative_example.empty()) {
    r.negative_examples.push_back(r.negative_example);
  }

  r.correction_example = j.Field("correction_example").AsString();
  r.exception_note = j.Field("exception_note").AsString();
  r.exception_cases = j.Field("exception_cases").AsStringArray();
  if (r.exception_note.empty() && !r.exception_cases.empty()) {
    r.exception_note = r.exception_cases.front();
  }
  if (r.exception_cases.empty() && !r.exception_note.empty()) {
    r.exception_cases.push_back(r.exception_note);
  }

  r.related_rule_ids = j.Field("related_rule_ids").AsStringArray();
  r.source_id = j.Field("source_id").AsString();
  r.verified = j.Field("verified").AsBool(true);
  r.is_synthetic = j.Field("is_synthetic").AsBool(false);
  r.verification_status = j.Field("verification_status")
                              .AsString(r.is_synthetic ? "synthetic_verified"
                                                       : (r.verified ? "verified" : "unverified"));
  r.confidence = static_cast<float>(j.Field("confidence").AsDouble(1.0));
  r.schema_version = static_cast<std::uint16_t>(j.Field("schema_version").AsUInt(2));
  return r;
}

database::SentencePatternRecord ParseSentencePatternFromJson(const JsonValue& j) {
  database::SentencePatternRecord r{};
  r.pattern_id = j.Field("pattern_id").AsString();
  r.language = j.Field("language").AsString();
  r.script = j.Field("script").AsString();
  if (r.script.empty()) {
    r.script = (r.language == "hi") ? "Devanagari" : "Latin";
  }
  r.sentence_type = j.Field("sentence_type").AsString();
  r.pattern_template = j.Field("pattern_template").AsString();
  r.word_order = j.Field("word_order").AsString();
  r.phrase_structures = j.Field("phrase_structures").AsStringArray();
  r.clause_structure = j.Field("clause_structure").AsString();
  r.subject_predicate_pattern = j.Field("subject_predicate_pattern").AsString();
  r.agreement_rules = j.Field("agreement_rules").AsStringArray();
  r.word_order_rules = j.Field("word_order_rules").AsString();
  r.dependency_notes = j.Field("dependency_notes").AsString();
  r.related_grammar_ids = j.Field("related_grammar_ids").AsStringArray();

  r.example = j.Field("example").AsString();
  r.examples = j.Field("examples").AsStringArray();
  if (r.example.empty() && !r.examples.empty()) r.example = r.examples.front();
  if (r.examples.empty() && !r.example.empty()) r.examples.push_back(r.example);

  r.equivalent_concept_id = j.Field("equivalent_concept_id").AsString();
  r.source_id = j.Field("source_id").AsString();
  r.is_synthetic = j.Field("is_synthetic").AsBool(false);
  r.verification_status =
      j.Field("verification_status").AsString(r.is_synthetic ? "synthetic_verified" : "verified");
  r.confidence = static_cast<float>(j.Field("confidence").AsDouble(1.0));
  r.schema_version = static_cast<std::uint16_t>(j.Field("schema_version").AsUInt(2));
  return r;
}

}  // namespace

core::Result<std::vector<database::CharacterRecord>>
DatasetImporter::GenerateUnicodeBaselineCharacters() {
  std::vector<database::CharacterRecord> chars;

  auto push_cp = [&](const std::string& id, std::uint32_t cp, const std::string& script,
                     const std::string& category, const std::string& fold,
                     const std::string& ipa, const std::string& roman, bool comb, bool bound) {
    database::CharacterRecord r{};
    r.char_id = id;
    r.codepoint = cp;
    r.utf8_char = tokenizer::UnicodeProcessor::EncodeUtf8(cp);
    r.script = script;
    r.category = category;
    r.case_fold = fold;
    r.phonetic_ipa = ipa;
    r.romanized = roman;
    r.is_combining = comb;
    r.is_word_boundary = bound;
    r.source_id = "SRC-UNI-15";
    chars.push_back(std::move(r));
  };

  // Latin uppercase A-Z & lowercase a-z
  for (std::uint32_t cp = 'A'; cp <= 'Z'; ++cp) {
    const bool is_vow = (cp == 'A' || cp == 'E' || cp == 'I' || cp == 'O' || cp == 'U');
    char id_buf[24];
    std::snprintf(id_buf, sizeof(id_buf), "CHR-LAT-%04X", cp);
    std::string fold(1, static_cast<char>(cp + 32));
    push_cp(id_buf, cp, "Latin", is_vow ? "vowel" : "consonant", fold, "", fold, false, false);
  }
  for (std::uint32_t cp = 'a'; cp <= 'z'; ++cp) {
    const bool is_vow = (cp == 'a' || cp == 'e' || cp == 'i' || cp == 'o' || cp == 'u');
    char id_buf[24];
    std::snprintf(id_buf, sizeof(id_buf), "CHR-LAT-%04X", cp);
    std::string lower(1, static_cast<char>(cp));
    push_cp(id_buf, cp, "Latin", is_vow ? "vowel" : "consonant", lower, "", lower, false, false);
  }
  // ASCII digits & punctuation/whitespace
  for (std::uint32_t cp = '0'; cp <= '9'; ++cp) {
    char id_buf[24];
    std::snprintf(id_buf, sizeof(id_buf), "CHR-DIG-%04X", cp);
    std::string ch(1, static_cast<char>(cp));
    push_cp(id_buf, cp, "Common", "digit", ch, "", ch, false, false);
  }
  for (std::uint32_t cp : std::vector<std::uint32_t>{' ', '.', ',', '?', '!', '-', '\'', ':', ';'}) {
    char id_buf[24];
    std::snprintf(id_buf, sizeof(id_buf), "CHR-COM-%04X", cp);
    const std::string cat = (cp == ' ') ? "whitespace" : "punctuation";
    push_cp(id_buf, cp, "Common", cat, "", "", "", false, true);
  }

  // Devanagari core block (U+0901..U+094D, digits U+0966..U+096F, dandas U+0964..U+0965)
  for (std::uint32_t cp = 0x0901U; cp <= 0x094DU; ++cp) {
    if ((cp >= 0x090DU && cp <= 0x090EU) || cp == 0x0912U || cp == 0x0929U ||
        cp == 0x0931U || cp == 0x0934U || (cp >= 0x093AU && cp <= 0x093BU) ||
        cp == 0x093DU || cp == 0x0946U || cp == 0x094AU) {
      continue;  // Keep core modern Hindi Devanagari subset
    }
    char id_buf[24];
    std::snprintf(id_buf, sizeof(id_buf), "CHR-DEV-%04X", cp);
    std::string cat = "consonant";
    bool comb = false;
    bool bound = false;
    if (cp == 0x094DU) {
      cat = "virama";
      comb = true;
    } else if (tokenizer::UnicodeProcessor::IsDevanagariMatra(cp)) {
      cat = (cp <= 0x0903U || cp == 0x093CU) ? "diacritic" : "matra";
      comb = true;
    } else if (cp >= 0x0905U && cp <= 0x0914U) {
      cat = "vowel";
    }
    push_cp(id_buf, cp, "Devanagari", cat, "", "", "", comb, bound);
  }
  push_cp("CHR-DEV-0964", 0x0964U, "Devanagari", "punctuation", "", "", ".", false, true);
  push_cp("CHR-DEV-0965", 0x0965U, "Devanagari", "punctuation", "", "", "||", false, true);
  for (std::uint32_t cp = 0x0966U; cp <= 0x096FU; ++cp) {
    char id_buf[24];
    std::snprintf(id_buf, sizeof(id_buf), "CHR-DEV-%04X", cp);
    std::string dig(1, static_cast<char>('0' + (cp - 0x0966U)));
    push_cp(id_buf, cp, "Devanagari", "digit", dig, "", dig, false, false);
  }

  return core::Result<std::vector<database::CharacterRecord>>::Ok(std::move(chars));
}

core::Result<std::vector<database::LexicalRecord>> DatasetImporter::ImportVocabularyJsonlFile(
    const std::filesystem::path& jsonl_path) {
  auto rows = ReadJsonlFile(jsonl_path);
  if (!rows.ok()) {
    return core::Result<std::vector<database::LexicalRecord>>::Error(rows.status.code,
                                                                     rows.status.message);
  }
  std::vector<database::LexicalRecord> records;
  records.reserve(rows.value.size());
  for (const auto& j : rows.value) {
    records.push_back(ParseLexicalFromJson(j));
  }
  return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(records));
}

core::Result<std::vector<database::MorphologyRecord>> DatasetImporter::ImportMorphologyJsonlFile(
    const std::filesystem::path& jsonl_path) {
  auto rows = ReadJsonlFile(jsonl_path);
  if (!rows.ok()) {
    return core::Result<std::vector<database::MorphologyRecord>>::Error(rows.status.code,
                                                                         rows.status.message);
  }
  std::vector<database::MorphologyRecord> records;
  records.reserve(rows.value.size());
  for (const auto& j : rows.value) {
    records.push_back(ParseMorphologyFromJson(j));
  }
  return core::Result<std::vector<database::MorphologyRecord>>::Ok(std::move(records));
}

core::Result<std::vector<database::GrammarRecord>> DatasetImporter::ImportGrammarJsonlFile(
    const std::filesystem::path& jsonl_path) {
  auto rows = ReadJsonlFile(jsonl_path);
  if (!rows.ok()) {
    return core::Result<std::vector<database::GrammarRecord>>::Error(rows.status.code,
                                                                     rows.status.message);
  }
  std::vector<database::GrammarRecord> records;
  records.reserve(rows.value.size());
  for (const auto& j : rows.value) {
    records.push_back(ParseGrammarFromJson(j));
  }
  return core::Result<std::vector<database::GrammarRecord>>::Ok(std::move(records));
}

core::Result<std::vector<database::SentencePatternRecord>>
DatasetImporter::ImportSentencePatternsJsonlFile(const std::filesystem::path& jsonl_path) {
  auto rows = ReadJsonlFile(jsonl_path);
  if (!rows.ok()) {
    return core::Result<std::vector<database::SentencePatternRecord>>::Error(rows.status.code,
                                                                             rows.status.message);
  }
  std::vector<database::SentencePatternRecord> records;
  records.reserve(rows.value.size());
  for (const auto& j : rows.value) {
    records.push_back(ParseSentencePatternFromJson(j));
  }
  return core::Result<std::vector<database::SentencePatternRecord>>::Ok(std::move(records));
}

core::Result<std::vector<database::LexicalRecord>> DatasetImporter::ImportVocabularyTsvFile(
    const std::filesystem::path& tsv_path) {
  std::ifstream in(tsv_path);
  if (!in.is_open()) {
    return core::Result<std::vector<database::LexicalRecord>>::Error(
        core::ErrorCode::NotFound, "Missing TSV file: " + tsv_path.string());
  }
  std::vector<database::LexicalRecord> out;
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    auto cols = SplitDelim(line, '\t');
    if (cols.size() < 24) {
      return core::Result<std::vector<database::LexicalRecord>>::Error(
          core::ErrorCode::StorageCorruption,
          "Malformed TSV row in " + tsv_path.filename().string());
    }
    database::LexicalRecord r{};
    r.word_id = cols[0];
    r.original_word = cols[1];
    r.canonical = cols[1];
    r.normalized = tokenizer::UnicodeProcessor::Normalize(r.canonical).normalized_text;
    r.language = cols[2];
    r.script = cols[3];
    r.native_script = (r.language == "hi" || r.language == "en") ? r.canonical : "";
    r.transliteration = (cols[4] == "-") ? "" : cols[4];
    r.romanized = r.transliteration;
    r.ipa = (cols[5] == "-") ? "" : cols[5];
    r.pos = cols[6];
    const auto syns = CleanPipeList(cols[13]);
    const auto ants = CleanPipeList(cols[14]);
    const auto exs = CleanPipeList(cols[15]);
    std::size_t sidx = 0;
    for (const auto& raw_sense : CleanPipeList(cols[7])) {
      database::LexicalSense s{};
      const auto colon = raw_sense.find(':');
      const auto dbl_colon = raw_sense.find("::");
      const auto lb = raw_sense.find('[');
      const auto rb = raw_sense.find(']');
      s.sense_id = (colon != std::string::npos) ? raw_sense.substr(0, colon)
                                                : ("S" + std::to_string(sidx + 1));
      s.pos = r.pos;
      const std::size_t def_start = (colon != std::string::npos) ? colon + 1 : 0;
      const std::size_t def_end =
          (lb != std::string::npos) ? lb
                                    : ((dbl_colon != std::string::npos) ? dbl_colon : raw_sense.size());
      if (def_end > def_start) {
        s.definition = raw_sense.substr(def_start, def_end - def_start);
        s.short_definition = s.definition;
      }
      if (lb != std::string::npos && rb != std::string::npos && rb > lb) {
        s.context_domain = raw_sense.substr(lb + 1, rb - lb - 1);
      }
      if (dbl_colon != std::string::npos && dbl_colon + 2 < raw_sense.size()) {
        s.example = raw_sense.substr(dbl_colon + 2);
      } else if (sidx < exs.size()) {
        s.example = exs[sidx];
      }
      s.synonyms = syns;
      s.antonyms = ants;
      r.senses.push_back(std::move(s));
      ++sidx;
    }
    if (!r.senses.empty()) {
      r.primary_meaning = r.senses[0].definition;
      r.short_definition = r.senses[0].definition;
      for (std::size_t i = 1; i < r.senses.size(); ++i) {
        r.additional_meanings.push_back(r.senses[i].definition);
      }
    }
    r.root_word = (cols[8] == "-") ? "" : cols[8];
    if (r.language == "hinglish" && r.native_script.empty() &&
        tokenizer::UnicodeProcessor::DetectDominantScript(r.root_word) ==
            tokenizer::ScriptType::Devanagari) {
      r.native_script = r.root_word;
    }
    r.prefixes = (cols[9] == "-") ? "" : cols[9];
    r.suffixes = (cols[10] == "-") ? "" : cols[10];
    r.inflected_forms = CleanPipeList(cols[11]);
    r.derived_forms = CleanPipeList(cols[12]);
    if (r.language == "hinglish") {
      for (const auto& form : r.inflected_forms) {
        if (form != r.canonical) r.alternate_forms.push_back(form);
      }
    }
    r.frequency_rank = static_cast<std::uint32_t>(std::stoul(cols[16]));
    r.frequency_class = InferFrequencyClass(r.frequency_rank);
    r.register_type = cols[17];
    r.domain = cols[18];
    r.is_slang = (r.register_type == "slang" || r.domain == "slang");
    r.related_word_ids = CleanPipeList(cols[19]);
    r.source_id = cols[20];
    r.confidence = std::stof(cols[21]);
    r.verified = (cols[22] == "1" || cols[22] == "true");
    r.is_synthetic = (cols[23] == "1" || cols[23] == "true");
    r.verification_status = r.is_synthetic ? "synthetic_verified"
                          : (r.verified ? "verified" : "unverified");
    r.schema_version = 2;
    out.push_back(std::move(r));
  }
  return core::Result<std::vector<database::LexicalRecord>>::Ok(std::move(out));
}

core::Result<SourceBundle> DatasetImporter::ImportSourceDirectory(
    const std::filesystem::path& source_root) {
  SourceBundle bundle{};

  auto chars = GenerateUnicodeBaselineCharacters();
  if (!chars.ok()) {
    return core::Result<SourceBundle>::Error(chars.status.code, chars.status.message);
  }
  bundle.characters = std::move(chars.value);

  // 1. Provenance
  {
    auto rows = ReadJsonlFile(source_root / "source_manifest" / "provenance.jsonl");
    if (!rows.ok()) return core::Result<SourceBundle>::Error(rows.status.code, rows.status.message);
    for (const auto& j : rows.value) {
      database::ProvenanceRecord p{};
      p.source_id = j.Field("source_id").AsString();
      p.source_name = j.Field("source_name").AsString();
      p.source_url = j.Field("source_url").AsString();
      p.license = j.Field("license").AsString();
      p.retrieval_date = j.Field("retrieval_date").AsString();
      p.version = j.Field("version").AsString();
      p.attribution = j.Field("attribution").AsString();
      p.processing_history = j.Field("processing_history").AsString();
      p.verified_linguistic = j.Field("verified_linguistic").AsBool(true);
      bundle.provenance.push_back(std::move(p));
    }
  }

  // 2. Vocabulary TSV (baseline 36 records) + Expanded JSONL datasets
  {
    auto core_vocab = ImportVocabularyTsvFile(source_root / "vocabulary" / "core_vocabulary.tsv");
    if (!core_vocab.ok()) {
      return core::Result<SourceBundle>::Error(core_vocab.status.code, core_vocab.status.message);
    }
    bundle.vocabulary = std::move(core_vocab.value);

    for (const char* fname : {"english_vocabulary.jsonl", "hindi_vocabulary.jsonl",
                              "hinglish_vocabulary.jsonl", "custom_vocabulary.jsonl"}) {
      const auto jsonl_path = source_root / "vocabulary" / fname;
      std::error_code ec;
      if (std::filesystem::exists(jsonl_path, ec)) {
        auto extra = ImportVocabularyJsonlFile(jsonl_path);
        if (!extra.ok()) {
          return core::Result<SourceBundle>::Error(extra.status.code, extra.status.message);
        }
        bundle.vocabulary.reserve(bundle.vocabulary.size() + extra.value.size());
        for (auto& rec : extra.value) {
          bundle.vocabulary.push_back(std::move(rec));
        }
      }
    }
  }

  // 3. Morphology JSONL (baseline + expanded EN/HI/Hinglish datasets)
  {
    auto base_morph = ImportMorphologyJsonlFile(source_root / "vocabulary" / "morphology_rules.jsonl");
    if (!base_morph.ok()) {
      return core::Result<SourceBundle>::Error(base_morph.status.code, base_morph.status.message);
    }
    bundle.morphology = std::move(base_morph.value);

    for (const char* fname : {"english_morphology.jsonl", "hindi_morphology.jsonl",
                              "hinglish_morphology.jsonl", "custom_morphology.jsonl"}) {
      const auto jsonl_path = source_root / "morphology" / fname;
      std::error_code ec;
      if (std::filesystem::exists(jsonl_path, ec)) {
        auto extra = ImportMorphologyJsonlFile(jsonl_path);
        if (!extra.ok()) {
          return core::Result<SourceBundle>::Error(extra.status.code, extra.status.message);
        }
        bundle.morphology.reserve(bundle.morphology.size() + extra.value.size());
        for (auto& rec : extra.value) {
          bundle.morphology.push_back(std::move(rec));
        }
      }
    }
  }

  // 4. Grammar JSONL (baseline + expanded EN/HI/Hinglish datasets)
  {
    auto base_gram = ImportGrammarJsonlFile(source_root / "grammar" / "grammar_rules.jsonl");
    if (!base_gram.ok()) {
      return core::Result<SourceBundle>::Error(base_gram.status.code, base_gram.status.message);
    }
    bundle.grammar = std::move(base_gram.value);

    for (const char* fname : {"english_grammar.jsonl", "hindi_grammar.jsonl",
                              "hinglish_grammar.jsonl", "custom_grammar.jsonl"}) {
      const auto jsonl_path = source_root / "grammar" / fname;
      std::error_code ec;
      if (std::filesystem::exists(jsonl_path, ec)) {
        auto extra = ImportGrammarJsonlFile(jsonl_path);
        if (!extra.ok()) {
          return core::Result<SourceBundle>::Error(extra.status.code, extra.status.message);
        }
        bundle.grammar.reserve(bundle.grammar.size() + extra.value.size());
        for (auto& rec : extra.value) {
          bundle.grammar.push_back(std::move(rec));
        }
      }
    }
  }

  // 5. Semantics JSONL
  {
    auto rows = ReadJsonlFile(source_root / "semantics" / "semantic_relations.jsonl");
    if (!rows.ok()) return core::Result<SourceBundle>::Error(rows.status.code, rows.status.message);
    for (const auto& j : rows.value) {
      database::SemanticRecord r{};
      r.semantic_id = j.Field("semantic_id").AsString();
      r.relation_type = j.Field("relation_type").AsString();
      r.source_term = j.Field("source_term").AsString();
      r.target_term = j.Field("target_term").AsString();
      r.concept_id = j.Field("concept_id").AsString();
      r.explanation = j.Field("explanation").AsString();
      r.context_cue = j.Field("context_cue").AsString();
      r.interchangeable = j.Field("interchangeable").AsBool(false);
      r.language = j.Field("language").AsString();
      r.source_id = j.Field("source_id").AsString();
      r.verified = j.Field("verified").AsBool(true);
      bundle.semantics.push_back(std::move(r));
    }
  }

  // 6. Multilingual JSONL
  {
    auto rows = ReadJsonlFile(source_root / "multilingual" / "multilingual_knowledge.jsonl");
    if (!rows.ok()) return core::Result<SourceBundle>::Error(rows.status.code, rows.status.message);
    for (const auto& j : rows.value) {
      database::MultilingualRecord r{};
      r.multi_id = j.Field("multi_id").AsString();
      r.record_kind = j.Field("record_kind").AsString();
      r.concept_id = j.Field("concept_id").AsString();
      r.english_text = j.Field("english_text").AsString();
      r.hindi_devanagari = j.Field("hindi_devanagari").AsString();
      r.hinglish_roman = j.Field("hinglish_roman").AsString();
      r.grammar_note = j.Field("grammar_note").AsString();
      r.script_hint = j.Field("script_hint").AsString();
      r.source_id = j.Field("source_id").AsString();
      r.verified = j.Field("verified").AsBool(true);
      bundle.multilingual.push_back(std::move(r));
    }
  }

  // 7. Conversational Knowledge JSONL (sentence, intent, dialogue, context, pragmatics, response)
  {
    auto rows = ReadJsonlFile(source_root / "dialogue" / "conversational_knowledge.jsonl");
    if (!rows.ok()) return core::Result<SourceBundle>::Error(rows.status.code, rows.status.message);
    for (const auto& j : rows.value) {
      const std::string kind = j.Field("kind").AsString();
      if (kind == "sentence_pattern") {
        bundle.sentence_patterns.push_back(ParseSentencePatternFromJson(j));
      } else if (kind == "intent") {
        database::IntentRecord r{};
        r.intent_id = j.Field("intent_id").AsString();
        r.intent_name = j.Field("intent_name").AsString();
        r.category = j.Field("category").AsString();
        r.description = j.Field("description").AsString();
        r.language = j.Field("language").AsString();
        r.examples = j.Field("examples").AsStringArray();
        r.required_slots = j.Field("required_slots").AsStringArray();
        r.context_requirement = j.Field("context_requirement").AsString();
        r.related_intents = j.Field("related_intents").AsStringArray();
        r.ambiguity_condition = j.Field("ambiguity_condition").AsString();
        r.expected_response_category = j.Field("expected_response_category").AsString();
        r.source_id = j.Field("source_id").AsString();
        r.is_synthetic = j.Field("is_synthetic").AsBool(false);
        bundle.intents.push_back(std::move(r));
      } else if (kind == "dialogue") {
        database::DialogueTurnRecord r{};
        r.conversation_id = j.Field("conversation_id").AsString();
        r.turn_id = j.Field("turn_id").AsUInt();
        r.speaker_role = j.Field("speaker_role").AsString();
        r.original_text = j.Field("original_text").AsString();
        r.language = j.Field("language").AsString();
        r.normalized_text = j.Field("normalized_text").AsString();
        r.intent = j.Field("intent").AsString();
        r.entities = j.Field("entities").AsStringArray();
        r.context_references = j.Field("context_references").AsStringArray();
        r.expected_response_category = j.Field("expected_response_category").AsString();
        r.grammar_annotation = j.Field("grammar_annotation").AsString();
        r.semantic_annotation = j.Field("semantic_annotation").AsString();
        r.source_id = j.Field("source_id").AsString();
        r.is_synthetic = j.Field("is_synthetic").AsBool(false);
        bundle.dialogue_turns.push_back(std::move(r));
      } else if (kind == "context") {
        database::ContextKnowledgeRecord r{};
        r.context_id = j.Field("context_id").AsString();
        r.context_type = j.Field("context_type").AsString();
        r.language = j.Field("language").AsString();
        r.prior_turn = j.Field("prior_turn").AsString();
        r.current_turn = j.Field("current_turn").AsString();
        r.resolved_target = j.Field("resolved_target").AsString();
        r.disambiguation_question = j.Field("disambiguation_question").AsString();
        r.explanation = j.Field("explanation").AsString();
        r.source_id = j.Field("source_id").AsString();
        r.is_synthetic = j.Field("is_synthetic").AsBool(false);
        bundle.context_rules.push_back(std::move(r));
      } else if (kind == "pragmatics") {
        database::PragmaticsRecord r{};
        r.prag_id = j.Field("prag_id").AsString();
        r.category = j.Field("category").AsString();
        r.language = j.Field("language").AsString();
        r.surface_expression = j.Field("surface_expression").AsString();
        r.intended_meaning = j.Field("intended_meaning").AsString();
        r.register_level = j.Field("register_level").AsString();
        r.response_guidance = j.Field("response_guidance").AsString();
        r.source_id = j.Field("source_id").AsString();
        r.is_synthetic = j.Field("is_synthetic").AsBool(false);
        bundle.pragmatics.push_back(std::move(r));
      } else if (kind == "response") {
        database::ResponseKnowledgeRecord r{};
        r.resp_id = j.Field("resp_id").AsString();
        r.category = j.Field("category").AsString();
        r.language = j.Field("language").AsString();
        r.intent = j.Field("intent").AsString();
        r.pattern = j.Field("pattern").AsString();
        r.variations = j.Field("variations").AsStringArray();
        r.coherence_rule = j.Field("coherence_rule").AsString();
        r.source_id = j.Field("source_id").AsString();
        r.is_synthetic = j.Field("is_synthetic").AsBool(false);
        bundle.response_knowledge.push_back(std::move(r));
      }
    }
  }

  // 7b. Expanded Sentence Patterns JSONL (under grammar/)
  for (const char* fname : {"sentence_patterns.jsonl", "custom_sentence_patterns.jsonl"}) {
    const auto sp_path = source_root / "grammar" / fname;
    std::error_code ec;
    if (std::filesystem::exists(sp_path, ec)) {
      auto extra = ImportSentencePatternsJsonlFile(sp_path);
      if (!extra.ok()) {
        return core::Result<SourceBundle>::Error(extra.status.code, extra.status.message);
      }
      bundle.sentence_patterns.reserve(bundle.sentence_patterns.size() + extra.value.size());
      for (auto& rec : extra.value) {
        bundle.sentence_patterns.push_back(std::move(rec));
      }
    }
  }

  // 8. Training Corpus JSONL
  {
    auto rows = ReadJsonlFile(source_root / "training_corpus" / "conversational_corpus.jsonl");
    if (!rows.ok()) return core::Result<SourceBundle>::Error(rows.status.code, rows.status.message);
    for (const auto& j : rows.value) {
      database::DatasetSampleRecord r{};
      r.sample_id = j.Field("sample_id").AsString();
      r.split = "raw";
      r.language = j.Field("language").AsString();
      r.input_text = j.Field("input").AsString();
      r.context_turns = j.Field("context").AsStringArray();
      r.intent = j.Field("intent").AsString();
      r.target_response = j.Field("target_response").AsString();
      r.quality_score = static_cast<float>(j.Field("quality_score").AsDouble(1.0));
      r.source_id = j.Field("source_id").AsString();
      r.license = j.Field("license").AsString();
      r.is_synthetic = j.Field("is_synthetic").AsBool(false);
      bundle.corpus_samples.push_back(std::move(r));
    }
  }

  return core::Result<SourceBundle>::Ok(std::move(bundle));
}

}  // namespace friday::dataset_pipeline
