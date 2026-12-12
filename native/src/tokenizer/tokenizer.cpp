#include "friday/tokenizer/tokenizer.hpp"

#include <algorithm>
#include <array>
#include <sstream>

#include "friday/database/hbin_database_io.hpp"

namespace friday::tokenizer {

namespace {

constexpr std::uint32_t kPadId = 0;
constexpr std::uint32_t kUnkId = 1;
constexpr std::uint32_t kBosId = 2;
constexpr std::uint32_t kEosId = 3;
constexpr std::uint32_t kSepId = 4;
constexpr std::uint32_t kByteOffset = 16;  // [16..271] reserved for raw UTF-8 byte fallback

bool IsHinglishCue(std::string_view lower_roman) {
  static constexpr std::array<std::string_view, 28> kHinglishWords = {
      "namaste", "namastey", "kaise", "kahan", "kya", "haan", "nahi",
      "theek",   "aap",      "tum",   "mujhe", "mera", "mere", "meri",
      "paani",   "pani",     "chahiye", "chaahiye", "accha", "acha", "samajh",
      "baat",    "kal",      "aaj",   "abhi",  "thoda", "karo", "ho",
  };
  return std::find(kHinglishWords.begin(), kHinglishWords.end(), lower_roman) !=
         kHinglishWords.end();
}

}  // namespace

Tokenizer::Tokenizer() {
  id_to_piece_.reserve(512);
  // Reserve IDs 0..15 special symbols
  const std::array<const char*, 16> kSpecial = {
      "<pad>",     "<unk>",     "<bos>",     "<eos>",     "<sep>",     "<lang_en>",
      "<lang_hi>", "<lang_hg>", "<num>",     "<punct>",   "<sp6>",     "<sp7>",
      "<sp8>",     "<sp9>",     "<sp10>",    "<sp11>",
  };
  for (std::uint32_t i = 0; i < 16; ++i) {
    id_to_piece_.emplace_back(kSpecial[i]);
    piece_to_id_.emplace(id_to_piece_.back(), i);
  }
  // Reserve IDs 16..271 for deterministic UTF-8 byte fallback
  for (std::uint32_t b = 0; b < 256; ++b) {
    char hex[10];
    std::snprintf(hex, sizeof(hex), "<0x%02X>", b);
    const std::uint32_t id = kByteOffset + b;
    id_to_piece_.emplace_back(hex);
    piece_to_id_.emplace(id_to_piece_.back(), id);
  }
  SeedCoreMultilingualPieces();
}

void Tokenizer::SeedCoreMultilingualPieces() {
  static constexpr auto kCorePieces = std::to_array<const char*>({
      // English subwords, affixes & high-freq words
      "the", "is", "are", "you", "where", "what", "why", "how", "can", "could",
      "would", "please", "need", "want", "give", "me", "something", "light", "lights",
      "water", "phone", "gaming", "good", "hello", "help", "un", "re", "pre",
      "dis", "ing", "ed", "ly", "ness", "tion", "ment", "s", "es", "er", "est",
      "I", "a", "an", "to", "for", "of", "in", "on", "with", "that", "this", "it",
      // Hindi Devanagari frequent morphemes & words
      "नमस्ते", "पानी", "चाहिए", "मुझे", "तुम", "आप", "कहाँ", "जा", "रहे", "हो",
      "हैं", "है", "एक", "फोन", "जो", "गेमिंग", "के", "लिए", "अच्छा", "उत्तर",
      "कल", "प्रश्न", "कृपया", "नहीं", "हाँ", "ठीक", "कर", "ते", "ना", "ओं",
      // Hinglish Roman words & variants
      "namaste", "paani", "chahiye", "mujhe", "tum", "aap", "kahan", "ja",
      "rahe", "ho", "kaise", "kya", "theek", "accha",
  });
  for (const char* p : kCorePieces) {
    (void)RegisterSubwordPiece(p);
  }
}

core::Status Tokenizer::RegisterSubwordPiece(const std::string& piece) {
  if (piece.empty()) {
    return core::Status::Error(core::ErrorCode::InvalidArgument, "Empty token piece");
  }
  if (piece_to_id_.find(piece) != piece_to_id_.end()) {
    return core::Status::Ok();  // Never mutate an already assigned token ID!
  }
  const auto new_id = static_cast<std::uint32_t>(id_to_piece_.size());
  id_to_piece_.push_back(piece);
  piece_to_id_.emplace(piece, new_id);
  return core::Status::Ok();
}

core::Status Tokenizer::BuildFromDatabase(database::DatabaseManager& db) {
  const auto vocab_entries = db.QueryDomain("VOCABULARY");
  for (const auto& idx : vocab_entries) {
    if (!idx.sub_key.empty()) {
      (void)RegisterSubwordPiece(idx.sub_key);
      if (idx.language == "en" || idx.language == "hinglish") {
        (void)RegisterSubwordPiece(UnicodeProcessor::ToLowerAscii(idx.sub_key));
      }
    }
  }
  // Sequentially register inflected/variant forms without thrashing DatabaseManager's bounded LRU cache.
  const auto register_vocab_file = [&](const std::filesystem::path& file_path) {
    std::error_code ec;
    if (!std::filesystem::exists(file_path, ec)) return;
    auto blocks = database::HbinDatabaseReader::ReadAllBlocks(file_path, 32U * 1024U * 1024U);
    if (!blocks.ok()) return;
    for (const auto& blk : blocks.value) {
      auto dec = database::HbinDatabaseCodec::DecodeLexical(blk);
      if (!dec.ok()) continue;
      if (!dec.value.canonical.empty()) (void)RegisterSubwordPiece(dec.value.canonical);
      if (!dec.value.normalized.empty()) (void)RegisterSubwordPiece(dec.value.normalized);
      if (!dec.value.romanized.empty()) (void)RegisterSubwordPiece(dec.value.romanized);
      for (const auto& f : dec.value.inflected_forms) {
        (void)RegisterSubwordPiece(f);
      }
      for (const auto& d : dec.value.derived_forms) {
        (void)RegisterSubwordPiece(d);
      }
      for (const auto& a : dec.value.alternate_forms) {
        (void)RegisterSubwordPiece(a);
      }
    }
  };
  register_vocab_file(db.root() / "VOCABULARY" / "common_words.hbin");
  register_vocab_file(db.root() / "VOCABULARY" / "spelling_variants.hbin");

  const auto morph_entries = db.QueryDomain("MORPHOLOGY");
  for (const auto& idx : morph_entries) {
    auto blk = db.LoadRecordBlock(idx.record_id);
    if (blk.ok()) {
      auto dec = database::HbinDatabaseCodec::DecodeMorphology(blk.value);
      if (dec.ok()) {
        std::string m = dec.value.morpheme;
        if (!m.empty() && m.front() == '-') m.erase(0, 1);
        if (!m.empty() && m.back() == '-') m.pop_back();
        if (!m.empty()) (void)RegisterSubwordPiece(m);
        if (!dec.value.base_form.empty()) (void)RegisterSubwordPiece(dec.value.base_form);
        if (!dec.value.transformed_form.empty()) {
          (void)RegisterSubwordPiece(dec.value.transformed_form);
        }
      }
    }
  }
  return core::Status::Ok();
}

core::Status Tokenizer::CheckVersionCompatibility(
    std::string_view expected_vocab_version,
    std::string_view expected_norm_version) const noexcept {
  if (expected_vocab_version != vocab_version_ || expected_norm_version != norm_version_) {
    return core::Status::Error(core::ErrorCode::SchemaIncompatible,
                               "Tokenizer or normalization version mismatch");
  }
  return core::Status::Ok();
}

std::uint32_t Tokenizer::LookupPieceId(std::string_view piece) const noexcept {
  auto it = piece_to_id_.find(std::string(piece));
  if (it != piece_to_id_.end()) {
    return it->second;
  }
  return kUnkId;
}

std::string Tokenizer::DetectSpanLanguage(const WordSpan& span, std::string_view hint) const {
  if (span.is_punctuation) return "punct";
  if (span.is_number) return "num";
  if (span.script == ScriptType::Devanagari) return "hi";
  if (span.script == ScriptType::Mixed) return "hinglish";
  if (span.script == ScriptType::Latin) {
    const std::string lower = UnicodeProcessor::ToLowerAscii(span.text);
    const std::string norm_hg = UnicodeProcessor::NormalizeHinglishVariant(lower);
    if (IsHinglishCue(lower) || IsHinglishCue(norm_hg)) {
      return "hinglish";
    }
    return "en";
  }
  return hint.empty() ? "unknown" : std::string(hint);
}

std::vector<TokenPiece> Tokenizer::DecomposeWord(const WordSpan& span,
                                                 std::string_view span_lang) const {
  std::vector<TokenPiece> out;

  // 1. Exact piece lookup (original span or lower ASCII)
  auto exact_id = LookupPieceId(span.text);
  if (exact_id == kUnkId && span.script == ScriptType::Latin) {
    exact_id = LookupPieceId(UnicodeProcessor::ToLowerAscii(span.text));
  }
  if (exact_id == kUnkId && span_lang == "hinglish") {
    exact_id = LookupPieceId(UnicodeProcessor::NormalizeHinglishVariant(span.text));
  }
  if (exact_id != kUnkId) {
    out.push_back(TokenPiece{
        .token_id = exact_id,
        .text = span.text,
        .span_language = std::string(span_lang),
        .script = span.script,
        .is_subword = false,
        .is_unknown_fallback = false,
        .start_byte = span.start_byte,
        .end_byte = span.end_byte,
    });
    return out;
  }

  // 2. Greedy longest-subword match by codepoint/UTF-8 boundary
  const std::string target =
      (span.script == ScriptType::Latin) ? UnicodeProcessor::ToLowerAscii(span.text) : span.text;
  std::size_t pos = 0;
  const auto cps = UnicodeProcessor::DecodeUtf8(target);
  while (pos < cps.size()) {
    std::size_t matched_end_cp = pos;
    std::uint32_t matched_id = kUnkId;
    std::string matched_text;

    for (std::size_t end_cp = cps.size(); end_cp > pos; --end_cp) {
      std::string slice;
      for (std::size_t k = pos; k < end_cp; ++k) {
        slice += cps[k].utf8;
      }
      const auto id = LookupPieceId(slice);
      if (id != kUnkId) {
        matched_id = id;
        matched_end_cp = end_cp;
        matched_text = std::move(slice);
        break;
      }
    }

    if (matched_id != kUnkId) {
      out.push_back(TokenPiece{
          .token_id = matched_id,
          .text = matched_text,
          .span_language = std::string(span_lang),
          .script = span.script,
          .is_subword = (out.size() > 0 || matched_end_cp < cps.size()),
          .is_unknown_fallback = false,
          .start_byte = span.start_byte + cps[pos].byte_offset,
          .end_byte = span.start_byte + cps[matched_end_cp - 1].byte_offset +
                      cps[matched_end_cp - 1].byte_length,
      });
      pos = matched_end_cp;
    } else {
      // 3. UTF-8 byte-level fallback for genuinely unseen subwords/graphemes
      const auto& ucp = cps[pos];
      for (unsigned char b : ucp.utf8) {
        const std::uint32_t bid = kByteOffset + static_cast<std::uint32_t>(b);
        out.push_back(TokenPiece{
            .token_id = bid,
            .text = id_to_piece_[bid],
            .span_language = std::string(span_lang),
            .script = span.script,
            .is_subword = true,
            .is_unknown_fallback = true,
            .start_byte = span.start_byte + ucp.byte_offset,
            .end_byte = span.start_byte + ucp.byte_offset + ucp.byte_length,
        });
      }
      ++pos;
    }
  }
  return out;
}

TokenizationResult Tokenizer::Tokenize(std::string_view utf8_text,
                                       std::string_view language_hint) const {
  auto norm = UnicodeProcessor::Normalize(utf8_text);
  const auto words = UnicodeProcessor::SegmentWords(norm.normalized_text);

  TokenizationResult res{};
  res.original_text = std::move(norm.original_text);
  res.normalized_text = std::move(norm.normalized_text);
  res.vocab_version = vocab_version_;
  res.normalization_version = norm_version_;

  res.token_ids.push_back(kBosId);
  for (const auto& w : words) {
    const std::string span_lang = DetectSpanLanguage(w, language_hint);
    auto pieces = DecomposeWord(w, span_lang);
    for (auto& p : pieces) {
      if (p.is_unknown_fallback) {
        res.used_unknown_fallback = true;
      }
      res.token_ids.push_back(p.token_id);
      res.tokens.push_back(std::move(p));
    }
  }
  res.token_ids.push_back(kEosId);
  return res;
}

std::string Tokenizer::DecodeIds(const std::vector<std::uint32_t>& ids) const {
  std::string out;
  std::vector<unsigned char> byte_run;

  auto flush_bytes = [&]() {
    if (!byte_run.empty()) {
      out.append(reinterpret_cast<const char*>(byte_run.data()), byte_run.size());
      byte_run.clear();
    }
  };

  for (std::uint32_t id : ids) {
    if (id == kBosId || id == kEosId || id == kPadId || id == kSepId) {
      flush_bytes();
      continue;
    }
    if (id >= kByteOffset && id < kByteOffset + 256U) {
      byte_run.push_back(static_cast<unsigned char>(id - kByteOffset));
      continue;
    }
    flush_bytes();
    if (id < id_to_piece_.size()) {
      if (!out.empty() && out.back() != ' ' && id_to_piece_[id] != "?" &&
          id_to_piece_[id] != "." && id_to_piece_[id] != "," && id_to_piece_[id] != "।") {
        out.push_back(' ');
      }
      out += id_to_piece_[id];
    }
  }
  flush_bytes();
  return out;
}

std::string Tokenizer::ExportTrainingCorpusLine(std::string_view utf8_text) const {
  const auto res = Tokenize(utf8_text);
  std::ostringstream oss;
  oss << res.vocab_version << "|" << res.normalization_version << "|";
  for (std::size_t i = 0; i < res.tokens.size(); ++i) {
    if (i > 0) oss << ' ';
    oss << res.tokens[i].text << ":" << res.tokens[i].token_id << ":" << res.tokens[i].span_language;
  }
  return oss.str();
}

}  // namespace friday::tokenizer
