#include "friday/database/hbin_database_io.hpp"

#include <fstream>

namespace friday::database {

namespace {

bool WriteVecStr(hbin::ByteWriter& w, const std::vector<std::string>& vec) {
  w.WriteU16(static_cast<std::uint16_t>(vec.size()));
  for (const auto& s : vec) {
    if (!w.WriteStr16(s)) return false;
  }
  return true;
}

bool ReadVecStr(hbin::ByteReader& r, std::vector<std::string>& vec) {
  std::uint16_t n = 0;
  if (!r.ReadU16(n)) return false;
  vec.clear();
  vec.reserve(n);
  for (std::uint16_t i = 0; i < n; ++i) {
    std::string s;
    if (!r.ReadStr16(s)) return false;
    vec.push_back(std::move(s));
  }
  return true;
}

template <typename Fn>
core::Result<std::vector<std::uint8_t>> WrapBlockVersioned(
    DbBlockType bt, std::uint16_t block_version, Fn&& writer_fn) {
  hbin::ByteWriter w;
  if (!writer_fn(w)) {
    return core::Result<std::vector<std::uint8_t>>::Error(
        core::ErrorCode::InvalidArgument, "String length exceeded uint16 in HBIN block");
  }
  return hbin::EncodeBlockVersioned(
      static_cast<hbin::BlockType>(bt), block_version, w.buffer(), 1U);
}

template <typename Fn>
core::Result<std::vector<std::uint8_t>> WrapBlock(DbBlockType bt, Fn&& writer_fn) {
  return WrapBlockVersioned(bt, hbin::kBlockVersionV1, std::forward<Fn>(writer_fn));
}

template <typename T, typename Fn>
core::Result<T> UnwrapBlock(std::span<const std::uint8_t> blk, DbBlockType expected, Fn&& reader_fn) {
  auto hdr = hbin::ParseBlockHeader(blk);
  if (!hdr.ok()) {
    return core::Result<T>::Error(hdr.status.code, hdr.status.message);
  }
  if (hdr.value.block_type != static_cast<std::uint16_t>(expected)) {
    return core::Result<T>::Error(core::ErrorCode::SchemaIncompatible, "Block type mismatch");
  }
  if (blk.size() != hbin::kBlockHeaderSize + hdr.value.payload_length) {
    return core::Result<T>::Error(core::ErrorCode::StorageCorruption, "Block size mismatch");
  }
  const auto payload = blk.subspan(hbin::kBlockHeaderSize);
  if (hbin::ComputeCrc32(payload) != hdr.value.payload_crc32) {
    return core::Result<T>::Error(core::ErrorCode::IntegrityFailed, "Block CRC32 mismatch");
  }
  hbin::ByteReader r(payload);
  T out{};
  if (!reader_fn(r, out) || !r.eof()) {
    return core::Result<T>::Error(core::ErrorCode::DecodeFailure, "Malformed block payload");
  }
  return core::Result<T>::Ok(std::move(out));
}

template <typename T, typename Fn>
core::Result<T> UnwrapBlockVersioned(
    std::span<const std::uint8_t> blk, DbBlockType expected, Fn&& reader_fn) {
  auto hdr = hbin::ParseBlockHeader(blk);
  if (!hdr.ok()) {
    return core::Result<T>::Error(hdr.status.code, hdr.status.message);
  }
  if (hdr.value.block_type != static_cast<std::uint16_t>(expected)) {
    return core::Result<T>::Error(core::ErrorCode::SchemaIncompatible, "Block type mismatch");
  }
  if (blk.size() != hbin::kBlockHeaderSize + hdr.value.payload_length) {
    return core::Result<T>::Error(core::ErrorCode::StorageCorruption, "Block size mismatch");
  }
  const auto payload = blk.subspan(hbin::kBlockHeaderSize);
  if (hbin::ComputeCrc32(payload) != hdr.value.payload_crc32) {
    return core::Result<T>::Error(core::ErrorCode::IntegrityFailed, "Block CRC32 mismatch");
  }
  hbin::ByteReader r(payload);
  T out{};
  if (!reader_fn(r, hdr.value.block_version, out) || !r.eof()) {
    return core::Result<T>::Error(core::ErrorCode::DecodeFailure, "Malformed block payload");
  }
  return core::Result<T>::Ok(std::move(out));
}

std::string DeriveFrequencyClass(std::uint32_t rank) {
  if (rank == 0) return "uncommon";
  if (rank <= 150) return "very_common";
  if (rank <= 600) return "common";
  if (rank <= 1500) return "uncommon";
  return "rare";
}

std::uint32_t FloatToU32(float f) noexcept {
  std::uint32_t bits = 0;
  static_assert(sizeof(float) == sizeof(std::uint32_t));
  std::memcpy(&bits, &f, sizeof(bits));
  return bits;
}

float U32ToFloat(std::uint32_t bits) noexcept {
  float f = 0.0F;
  std::memcpy(&f, &bits, sizeof(f));
  return f;
}

}  // namespace

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeCharacter(const CharacterRecord& r) {
  return WrapBlock(DbBlockType::CharacterEntry, [&](hbin::ByteWriter& w) {
    if (!w.WriteStr16(r.char_id)) return false;
    w.WriteU32(r.codepoint);
    if (!w.WriteStr16(r.utf8_char) || !w.WriteStr16(r.script) || !w.WriteStr16(r.category) ||
        !w.WriteStr16(r.case_fold) || !w.WriteStr16(r.phonetic_ipa) || !w.WriteStr16(r.romanized)) {
      return false;
    }
    w.WriteU8(r.is_combining ? 1U : 0U);
    w.WriteU8(r.is_word_boundary ? 1U : 0U);
    return w.WriteStr16(r.source_id);
  });
}

core::Result<CharacterRecord> HbinDatabaseCodec::DecodeCharacter(std::span<const std::uint8_t> blk) {
  return UnwrapBlock<CharacterRecord>(blk, DbBlockType::CharacterEntry,
                                      [](hbin::ByteReader& r, CharacterRecord& out) {
                                        std::uint8_t comb = 0, wb = 0;
                                        bool ok = r.ReadStr16(out.char_id) &&
                                                  r.ReadU32(out.codepoint) &&
                                                  r.ReadStr16(out.utf8_char) &&
                                                  r.ReadStr16(out.script) &&
                                                  r.ReadStr16(out.category) &&
                                                  r.ReadStr16(out.case_fold) &&
                                                  r.ReadStr16(out.phonetic_ipa) &&
                                                  r.ReadStr16(out.romanized) &&
                                                  r.ReadU8(comb) && r.ReadU8(wb) &&
                                                  r.ReadStr16(out.source_id);
                                        out.is_combining = (comb != 0U);
                                        out.is_word_boundary = (wb != 0U);
                                        return ok;
                                      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeLexicalV1(const LexicalRecord& r) {
  return WrapBlockVersioned(DbBlockType::LexicalEntry, hbin::kBlockVersionV1, [&](hbin::ByteWriter& w) {
    const std::string& canonical = r.canonical.empty() ? r.original_word : r.canonical;
    const std::string& translit = r.transliteration.empty() ? r.romanized : r.transliteration;
    if (!w.WriteStr16(r.word_id) || !w.WriteStr16(canonical) || !w.WriteStr16(r.normalized) ||
        !w.WriteStr16(r.language) || !w.WriteStr16(r.script) ||
        !w.WriteStr16(translit) || !w.WriteStr16(r.ipa) || !w.WriteStr16(r.pos)) {
      return false;
    }
    w.WriteU16(static_cast<std::uint16_t>(r.senses.size()));
    for (const auto& s : r.senses) {
      if (!w.WriteStr16(s.sense_id) || !w.WriteStr16(s.definition) ||
          !w.WriteStr16(s.context_domain) || !w.WriteStr16(s.example) ||
          !WriteVecStr(w, s.synonyms) || !WriteVecStr(w, s.antonyms)) {
        return false;
      }
    }
    if (!w.WriteStr16(r.root_word) || !w.WriteStr16(r.prefixes) || !w.WriteStr16(r.suffixes) ||
        !WriteVecStr(w, r.inflected_forms) || !WriteVecStr(w, r.derived_forms)) {
      return false;
    }
    w.WriteU32(r.frequency_rank);
    if (!w.WriteStr16(r.register_type) || !w.WriteStr16(r.domain) ||
        !WriteVecStr(w, r.related_word_ids) || !w.WriteStr16(r.source_id)) {
      return false;
    }
    w.WriteU32(FloatToU32(r.confidence));
    w.WriteU8(r.verified ? 1U : 0U);
    w.WriteU8(r.is_synthetic ? 1U : 0U);
    return true;
  });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeLexical(const LexicalRecord& r) {
  if (r.schema_version == 1U) {
    return EncodeLexicalV1(r);
  }
  return WrapBlockVersioned(DbBlockType::LexicalEntry, hbin::kBlockVersionV2, [&](hbin::ByteWriter& w) {
    const std::string& orig = r.original_word.empty() ? r.canonical : r.original_word;
    const std::string& canon = r.canonical.empty() ? r.original_word : r.canonical;
    const std::string& roman = r.romanized.empty() ? r.transliteration : r.romanized;
    const std::string& translit = r.transliteration.empty() ? r.romanized : r.transliteration;
    if (!w.WriteStr16(r.word_id) || !w.WriteStr16(orig) || !w.WriteStr16(canon) ||
        !w.WriteStr16(r.normalized) || !w.WriteStr16(r.language) || !w.WriteStr16(r.script) ||
        !w.WriteStr16(r.native_script) || !w.WriteStr16(roman) || !w.WriteStr16(translit) ||
        !w.WriteStr16(r.pronunciation) || !w.WriteStr16(r.ipa) || !w.WriteStr16(r.syllables) ||
        !w.WriteStr16(r.pos) || !w.WriteStr16(r.primary_meaning) ||
        !WriteVecStr(w, r.additional_meanings) || !w.WriteStr16(r.short_definition) ||
        !w.WriteStr16(r.detailed_definition)) {
      return false;
    }
    w.WriteU16(static_cast<std::uint16_t>(r.senses.size()));
    for (const auto& s : r.senses) {
      if (!w.WriteStr16(s.sense_id) || !w.WriteStr16(s.pos) || !w.WriteStr16(s.definition) ||
          !w.WriteStr16(s.short_definition) || !w.WriteStr16(s.detailed_definition) ||
          !w.WriteStr16(s.context_domain) || !w.WriteStr16(s.context_meaning) ||
          !w.WriteStr16(s.example) || !w.WriteStr16(s.example_translation) ||
          !WriteVecStr(w, s.synonyms) || !WriteVecStr(w, s.antonyms) ||
          !WriteVecStr(w, s.collocations)) {
        return false;
      }
    }
    if (!w.WriteStr16(r.root_word) || !w.WriteStr16(r.prefixes) || !w.WriteStr16(r.suffixes) ||
        !WriteVecStr(w, r.inflected_forms) || !WriteVecStr(w, r.derived_forms) ||
        !WriteVecStr(w, r.alternate_forms) || !WriteVecStr(w, r.collocations)) {
      return false;
    }
    w.WriteU32(r.frequency_rank);
    if (!w.WriteStr16(r.frequency_class) || !w.WriteStr16(r.register_type) ||
        !w.WriteStr16(r.domain) || !w.WriteStr16(r.dialect_region)) {
      return false;
    }
    w.WriteU8(r.is_slang ? 1U : 0U);
    if (!w.WriteStr16(r.slang_category) || !WriteVecStr(w, r.related_word_ids) ||
        !w.WriteStr16(r.source_id) || !w.WriteStr16(r.verification_status)) {
      return false;
    }
    w.WriteU16(r.schema_version == 0U ? hbin::kBlockVersionV2 : r.schema_version);
    w.WriteU32(FloatToU32(r.confidence));
    w.WriteU8(r.verified ? 1U : 0U);
    w.WriteU8(r.is_synthetic ? 1U : 0U);
    return true;
  });
}

core::Result<LexicalRecord> HbinDatabaseCodec::DecodeLexical(std::span<const std::uint8_t> blk) {
  return UnwrapBlockVersioned<LexicalRecord>(
      blk, DbBlockType::LexicalEntry,
      [](hbin::ByteReader& r, std::uint16_t ver_num, LexicalRecord& out) {
        if (ver_num == hbin::kBlockVersionV1) {
          if (!r.ReadStr16(out.word_id) || !r.ReadStr16(out.canonical) ||
              !r.ReadStr16(out.normalized) || !r.ReadStr16(out.language) ||
              !r.ReadStr16(out.script) || !r.ReadStr16(out.transliteration) ||
              !r.ReadStr16(out.ipa) || !r.ReadStr16(out.pos)) {
            return false;
          }
          std::uint16_t n_senses = 0;
          if (!r.ReadU16(n_senses)) return false;
          out.senses.reserve(n_senses);
          for (std::uint16_t i = 0; i < n_senses; ++i) {
            LexicalSense s{};
            if (!r.ReadStr16(s.sense_id) || !r.ReadStr16(s.definition) ||
                !r.ReadStr16(s.context_domain) || !r.ReadStr16(s.example) ||
                !ReadVecStr(r, s.synonyms) || !ReadVecStr(r, s.antonyms)) {
              return false;
            }
            s.short_definition = s.definition;
            s.context_meaning = s.definition;
            out.senses.push_back(std::move(s));
          }
          if (!r.ReadStr16(out.root_word) || !r.ReadStr16(out.prefixes) ||
              !r.ReadStr16(out.suffixes) || !ReadVecStr(r, out.inflected_forms) ||
              !ReadVecStr(r, out.derived_forms)) {
            return false;
          }
          std::uint32_t conf_bits = 0;
          std::uint8_t ver = 0, syn = 0;
          if (!r.ReadU32(out.frequency_rank) || !r.ReadStr16(out.register_type) ||
              !r.ReadStr16(out.domain) || !ReadVecStr(r, out.related_word_ids) ||
              !r.ReadStr16(out.source_id) || !r.ReadU32(conf_bits) || !r.ReadU8(ver) ||
              !r.ReadU8(syn)) {
            return false;
          }
          out.confidence = U32ToFloat(conf_bits);
          out.verified = (ver != 0U);
          out.is_synthetic = (syn != 0U);
          out.schema_version = 1U;
          out.original_word = out.canonical;
          out.romanized = out.transliteration;
          if (out.script == "Devanagari") {
            out.native_script = out.canonical;
          } else if (out.language == "en") {
            out.native_script = out.canonical;
          }
          if (!out.senses.empty()) {
            out.primary_meaning = out.senses.front().definition;
            out.short_definition = out.senses.front().definition;
            for (std::size_t i = 1; i < out.senses.size(); ++i) {
              out.additional_meanings.push_back(out.senses[i].definition);
            }
          }
          out.frequency_class = DeriveFrequencyClass(out.frequency_rank);
          out.is_slang = (out.domain == "slang" || out.register_type == "slang");
          out.verification_status = out.is_synthetic ? "synthetic_verified"
                                  : (out.verified ? "verified" : "unverified");
          return true;
        }

        if (ver_num == hbin::kBlockVersionV2) {
          if (!r.ReadStr16(out.word_id) || !r.ReadStr16(out.original_word) ||
              !r.ReadStr16(out.canonical) || !r.ReadStr16(out.normalized) ||
              !r.ReadStr16(out.language) || !r.ReadStr16(out.script) ||
              !r.ReadStr16(out.native_script) || !r.ReadStr16(out.romanized) ||
              !r.ReadStr16(out.transliteration) || !r.ReadStr16(out.pronunciation) ||
              !r.ReadStr16(out.ipa) || !r.ReadStr16(out.syllables) ||
              !r.ReadStr16(out.pos) || !r.ReadStr16(out.primary_meaning) ||
              !ReadVecStr(r, out.additional_meanings) || !r.ReadStr16(out.short_definition) ||
              !r.ReadStr16(out.detailed_definition)) {
            return false;
          }
          std::uint16_t n_senses = 0;
          if (!r.ReadU16(n_senses)) return false;
          out.senses.reserve(n_senses);
          for (std::uint16_t i = 0; i < n_senses; ++i) {
            LexicalSense s{};
            if (!r.ReadStr16(s.sense_id) || !r.ReadStr16(s.pos) ||
                !r.ReadStr16(s.definition) || !r.ReadStr16(s.short_definition) ||
                !r.ReadStr16(s.detailed_definition) || !r.ReadStr16(s.context_domain) ||
                !r.ReadStr16(s.context_meaning) || !r.ReadStr16(s.example) ||
                !r.ReadStr16(s.example_translation) || !ReadVecStr(r, s.synonyms) ||
                !ReadVecStr(r, s.antonyms) || !ReadVecStr(r, s.collocations)) {
              return false;
            }
            out.senses.push_back(std::move(s));
          }
          if (!r.ReadStr16(out.root_word) || !r.ReadStr16(out.prefixes) ||
              !r.ReadStr16(out.suffixes) || !ReadVecStr(r, out.inflected_forms) ||
              !ReadVecStr(r, out.derived_forms) || !ReadVecStr(r, out.alternate_forms) ||
              !ReadVecStr(r, out.collocations)) {
            return false;
          }
          std::uint8_t slang_flag = 0, ver = 0, syn = 0;
          std::uint32_t conf_bits = 0;
          if (!r.ReadU32(out.frequency_rank) || !r.ReadStr16(out.frequency_class) ||
              !r.ReadStr16(out.register_type) || !r.ReadStr16(out.domain) ||
              !r.ReadStr16(out.dialect_region) || !r.ReadU8(slang_flag) ||
              !r.ReadStr16(out.slang_category) || !ReadVecStr(r, out.related_word_ids) ||
              !r.ReadStr16(out.source_id) || !r.ReadStr16(out.verification_status) ||
              !r.ReadU16(out.schema_version) || !r.ReadU32(conf_bits) ||
              !r.ReadU8(ver) || !r.ReadU8(syn)) {
            return false;
          }
          out.is_slang = (slang_flag != 0U);
          out.confidence = U32ToFloat(conf_bits);
          out.verified = (ver != 0U);
          out.is_synthetic = (syn != 0U);
          return true;
        }
        return false;
      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeVocabLookupEntry(
    const VocabLookupEntry& e) {
  return WrapBlock(DbBlockType::VocabLookupEntry, [&](hbin::ByteWriter& w) {
    if (!w.WriteStr16(e.lookup_key) || !w.WriteStr16(e.match_kind) ||
        !w.WriteStr16(e.language) || !WriteVecStr(w, e.word_ids)) {
      return false;
    }
    return true;
  });
}

core::Result<VocabLookupEntry> HbinDatabaseCodec::DecodeVocabLookupEntry(
    std::span<const std::uint8_t> blk) {
  return UnwrapBlock<VocabLookupEntry>(
      blk, DbBlockType::VocabLookupEntry, [](hbin::ByteReader& r, VocabLookupEntry& out) {
        return r.ReadStr16(out.lookup_key) && r.ReadStr16(out.match_kind) &&
               r.ReadStr16(out.language) && ReadVecStr(r, out.word_ids);
      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeMorphologyV1(const MorphologyRecord& r) {
  return WrapBlockVersioned(DbBlockType::MorphemeEntry, hbin::kBlockVersionV1,
                              [&](hbin::ByteWriter& w) {
                                const std::string& base =
                                    r.base_form.empty() ? r.lemma : r.base_form;
                                const std::string& trans =
                                    r.transformed_form.empty() ? r.inflected_form : r.transformed_form;
                                const std::string& ex =
                                    !r.example.empty() ? r.example
                                                       : (!r.examples.empty() ? r.examples.front() : std::string{});
                                if (!w.WriteStr16(r.morph_id) || !w.WriteStr16(r.language) ||
                                    !w.WriteStr16(r.morph_type) || !w.WriteStr16(r.morpheme) ||
                                    !w.WriteStr16(base) || !w.WriteStr16(trans) ||
                                    !w.WriteStr16(r.grammatical_features) || !w.WriteStr16(ex) ||
                                    !w.WriteStr16(r.source_id)) {
                                  return false;
                                }
                                w.WriteU8(r.verified ? 1U : 0U);
                                return true;
                              });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeMorphology(const MorphologyRecord& r) {
  if (r.schema_version == 1U) {
    return EncodeMorphologyV1(r);
  }
  return WrapBlockVersioned(DbBlockType::MorphemeEntry, hbin::kBlockVersionV2,
                              [&](hbin::ByteWriter& w) {
                                const std::string& base =
                                    r.base_form.empty() ? r.lemma : r.base_form;
                                const std::string& lemma =
                                    r.lemma.empty() ? base : r.lemma;
                                const std::string& trans =
                                    r.transformed_form.empty() ? r.inflected_form : r.transformed_form;
                                const std::string& infl =
                                    r.inflected_form.empty() ? trans : r.inflected_form;
                                const std::string& norm =
                                    r.normalized_form.empty() ? infl : r.normalized_form;
                                const std::string& ex =
                                    !r.example.empty() ? r.example
                                                       : (!r.examples.empty() ? r.examples.front() : std::string{});
                                if (!w.WriteStr16(r.morph_id) || !w.WriteStr16(r.language) ||
                                    !w.WriteStr16(r.morph_type) || !w.WriteStr16(r.morpheme) ||
                                    !w.WriteStr16(base) || !w.WriteStr16(trans) ||
                                    !w.WriteStr16(r.grammatical_features) || !w.WriteStr16(ex) ||
                                    !w.WriteStr16(r.source_id)) {
                                  return false;
                                }
                                w.WriteU8(r.verified ? 1U : 0U);
                                if (!w.WriteStr16(r.base_word_id) || !w.WriteStr16(r.script) ||
                                    !w.WriteStr16(r.root_word) || !w.WriteStr16(lemma) ||
                                    !w.WriteStr16(r.stem) || !w.WriteStr16(infl) ||
                                    !w.WriteStr16(norm) || !w.WriteStr16(r.romanized_form) ||
                                    !w.WriteStr16(r.pos) || !w.WriteStr16(r.morph_category) ||
                                    !w.WriteStr16(r.inflection_type) || !w.WriteStr16(r.prefix) ||
                                    !w.WriteStr16(r.suffix) || !w.WriteStr16(r.derivation_info) ||
                                    !w.WriteStr16(r.transformation_rule)) {
                                  return false;
                                }
                                w.WriteU8(r.is_irregular ? 1U : 0U);
                                if (!WriteVecStr(w, r.alternate_spellings) ||
                                    !WriteVecStr(w, r.examples) ||
                                    !WriteVecStr(w, r.related_word_ids) ||
                                    !w.WriteStr16(r.verification_status)) {
                                  return false;
                                }
                                w.WriteU32(FloatToU32(r.confidence));
                                w.WriteU8(r.is_synthetic ? 1U : 0U);
                                w.WriteU16(r.schema_version == 0U ? hbin::kBlockVersionV2 : r.schema_version);
                                return true;
                              });
}

core::Result<MorphologyRecord> HbinDatabaseCodec::DecodeMorphology(std::span<const std::uint8_t> blk) {
  return UnwrapBlockVersioned<MorphologyRecord>(
      blk, DbBlockType::MorphemeEntry,
      [](hbin::ByteReader& r, std::uint16_t ver_num, MorphologyRecord& out) {
        std::uint8_t ver = 0;
        if (!r.ReadStr16(out.morph_id) || !r.ReadStr16(out.language) ||
            !r.ReadStr16(out.morph_type) || !r.ReadStr16(out.morpheme) ||
            !r.ReadStr16(out.base_form) || !r.ReadStr16(out.transformed_form) ||
            !r.ReadStr16(out.grammatical_features) || !r.ReadStr16(out.example) ||
            !r.ReadStr16(out.source_id) || !r.ReadU8(ver)) {
          return false;
        }
        out.verified = (ver != 0U);

        if (ver_num == hbin::kBlockVersionV1) {
          out.schema_version = 1U;
          out.lemma = out.base_form;
          out.root_word = out.base_form;
          out.stem = out.base_form;
          out.inflected_form = out.transformed_form;
          out.normalized_form = out.transformed_form;
          out.morph_category = out.morph_type;
          out.inflection_type = (out.morph_type == "prefix" || out.morph_type == "suffix")
                                    ? "affixal"
                                    : "regular";
          if (out.morph_type == "prefix") out.prefix = out.morpheme;
          if (out.morph_type == "suffix") out.suffix = out.morpheme;
          if (!out.example.empty()) out.examples.push_back(out.example);
          out.verification_status = out.verified ? "verified" : "unverified";
          out.confidence = 1.0F;
          out.is_synthetic = false;
          if (out.language == "hi") out.script = "Devanagari";
          else if (out.language == "en") out.script = "Latin";
          else out.script = "Latin";
          return true;
        }

        if (ver_num == hbin::kBlockVersionV2) {
          std::uint8_t irreg = 0, syn = 0;
          std::uint32_t conf_bits = 0;
          if (!r.ReadStr16(out.base_word_id) || !r.ReadStr16(out.script) ||
              !r.ReadStr16(out.root_word) || !r.ReadStr16(out.lemma) ||
              !r.ReadStr16(out.stem) || !r.ReadStr16(out.inflected_form) ||
              !r.ReadStr16(out.normalized_form) || !r.ReadStr16(out.romanized_form) ||
              !r.ReadStr16(out.pos) || !r.ReadStr16(out.morph_category) ||
              !r.ReadStr16(out.inflection_type) || !r.ReadStr16(out.prefix) ||
              !r.ReadStr16(out.suffix) || !r.ReadStr16(out.derivation_info) ||
              !r.ReadStr16(out.transformation_rule) || !r.ReadU8(irreg) ||
              !ReadVecStr(r, out.alternate_spellings) || !ReadVecStr(r, out.examples) ||
              !ReadVecStr(r, out.related_word_ids) || !r.ReadStr16(out.verification_status) ||
              !r.ReadU32(conf_bits) || !r.ReadU8(syn) || !r.ReadU16(out.schema_version)) {
            return false;
          }
          out.is_irregular = (irreg != 0U);
          out.confidence = U32ToFloat(conf_bits);
          out.is_synthetic = (syn != 0U);
          if (out.inflected_form.empty()) out.inflected_form = out.transformed_form;
          if (out.transformed_form.empty()) out.transformed_form = out.inflected_form;
          if (out.example.empty() && !out.examples.empty()) out.example = out.examples.front();
          return true;
        }
        return false;
      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeMorphLookupEntry(
    const MorphLookupEntry& e) {
  return WrapBlock(DbBlockType::MorphLookupEntry, [&](hbin::ByteWriter& w) {
    return w.WriteStr16(e.lookup_key) && w.WriteStr16(e.match_kind) &&
           w.WriteStr16(e.language) && WriteVecStr(w, e.morph_ids);
  });
}

core::Result<MorphLookupEntry> HbinDatabaseCodec::DecodeMorphLookupEntry(
    std::span<const std::uint8_t> blk) {
  return UnwrapBlock<MorphLookupEntry>(
      blk, DbBlockType::MorphLookupEntry, [](hbin::ByteReader& r, MorphLookupEntry& out) {
        return r.ReadStr16(out.lookup_key) && r.ReadStr16(out.match_kind) &&
               r.ReadStr16(out.language) && ReadVecStr(r, out.morph_ids);
      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeGrammarV1(const GrammarRecord& r) {
  return WrapBlockVersioned(
      DbBlockType::GrammarRuleEntry, hbin::kBlockVersionV1, [&](hbin::ByteWriter& w) {
        const std::string& pos_ex =
            !r.positive_example.empty() ? r.positive_example
                                        : (!r.positive_examples.empty() ? r.positive_examples.front()
                                                                        : std::string{});
        const std::string& neg_ex =
            !r.negative_example.empty() ? r.negative_example
                                        : (!r.negative_examples.empty() ? r.negative_examples.front()
                                                                        : std::string{});
        const std::string& exc =
            !r.exception_note.empty() ? r.exception_note
                                      : (!r.exception_cases.empty() ? r.exception_cases.front()
                                                                    : std::string{});
        if (!w.WriteStr16(r.grammar_id) || !w.WriteStr16(r.language) ||
            !w.WriteStr16(r.category) || !w.WriteStr16(r.title) ||
            !w.WriteStr16(r.rule_statement) || !w.WriteStr16(r.structure_pattern) ||
            !w.WriteStr16(pos_ex) || !w.WriteStr16(neg_ex) ||
            !w.WriteStr16(r.correction_example) || !w.WriteStr16(exc) ||
            !w.WriteStr16(r.source_id)) {
          return false;
        }
        w.WriteU8(r.verified ? 1U : 0U);
        return true;
      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeGrammar(const GrammarRecord& r) {
  return WrapBlockVersioned(
      DbBlockType::GrammarRuleEntry, hbin::kBlockVersionV2, [&](hbin::ByteWriter& w) {
        const std::string& pos_ex =
            !r.positive_example.empty() ? r.positive_example
                                        : (!r.positive_examples.empty() ? r.positive_examples.front()
                                                                        : std::string{});
        const std::string& neg_ex =
            !r.negative_example.empty() ? r.negative_example
                                        : (!r.negative_examples.empty() ? r.negative_examples.front()
                                                                        : std::string{});
        const std::string& exc =
            !r.exception_note.empty() ? r.exception_note
                                      : (!r.exception_cases.empty() ? r.exception_cases.front()
                                                                    : std::string{});
        if (!w.WriteStr16(r.grammar_id) || !w.WriteStr16(r.language) ||
            !w.WriteStr16(r.category) || !w.WriteStr16(r.title) ||
            !w.WriteStr16(r.rule_statement) || !w.WriteStr16(r.structure_pattern) ||
            !w.WriteStr16(pos_ex) || !w.WriteStr16(neg_ex) ||
            !w.WriteStr16(r.correction_example) || !w.WriteStr16(exc) ||
            !w.WriteStr16(r.source_id)) {
          return false;
        }
        w.WriteU8(r.verified ? 1U : 0U);
        if (!w.WriteStr16(r.subcategory) || !w.WriteStr16(r.script) ||
            !WriteVecStr(w, r.applicable_pos) || !WriteVecStr(w, r.required_features) ||
            !w.WriteStr16(r.word_order_constraints) || !w.WriteStr16(r.agreement_conditions) ||
            !WriteVecStr(w, r.vocabulary_dependencies) ||
            !WriteVecStr(w, r.morphology_dependencies) || !WriteVecStr(w, r.positive_examples) ||
            !WriteVecStr(w, r.negative_examples) || !WriteVecStr(w, r.exception_cases) ||
            !WriteVecStr(w, r.related_rule_ids) || !w.WriteStr16(r.verification_status)) {
          return false;
        }
        w.WriteU32(FloatToU32(r.confidence));
        w.WriteU16(r.schema_version == 0U ? hbin::kBlockVersionV2 : r.schema_version);
        w.WriteU8(r.is_synthetic ? 1U : 0U);
        return true;
      });
}

core::Result<GrammarRecord> HbinDatabaseCodec::DecodeGrammar(std::span<const std::uint8_t> blk) {
  return UnwrapBlockVersioned<GrammarRecord>(
      blk, DbBlockType::GrammarRuleEntry,
      [](hbin::ByteReader& r, std::uint16_t ver_num, GrammarRecord& out) {
        std::uint8_t ver = 0;
        if (!r.ReadStr16(out.grammar_id) || !r.ReadStr16(out.language) ||
            !r.ReadStr16(out.category) || !r.ReadStr16(out.title) ||
            !r.ReadStr16(out.rule_statement) || !r.ReadStr16(out.structure_pattern) ||
            !r.ReadStr16(out.positive_example) || !r.ReadStr16(out.negative_example) ||
            !r.ReadStr16(out.correction_example) || !r.ReadStr16(out.exception_note) ||
            !r.ReadStr16(out.source_id) || !r.ReadU8(ver)) {
          return false;
        }
        out.verified = (ver != 0U);

        if (ver_num == hbin::kBlockVersionV1) {
          out.schema_version = 1U;
          out.subcategory = out.category;
          out.script = (out.language == "hi") ? "Devanagari" : "Latin";
          if (!out.positive_example.empty()) out.positive_examples.push_back(out.positive_example);
          if (!out.negative_example.empty()) out.negative_examples.push_back(out.negative_example);
          if (!out.exception_note.empty()) out.exception_cases.push_back(out.exception_note);
          out.verification_status = out.verified ? "verified" : "unverified";
          out.confidence = 1.0F;
          out.is_synthetic = false;
          return true;
        }

        if (ver_num == hbin::kBlockVersionV2) {
          std::uint32_t conf_bits = 0;
          std::uint8_t syn = 0;
          if (!r.ReadStr16(out.subcategory) || !r.ReadStr16(out.script) ||
              !ReadVecStr(r, out.applicable_pos) || !ReadVecStr(r, out.required_features) ||
              !r.ReadStr16(out.word_order_constraints) || !r.ReadStr16(out.agreement_conditions) ||
              !ReadVecStr(r, out.vocabulary_dependencies) ||
              !ReadVecStr(r, out.morphology_dependencies) || !ReadVecStr(r, out.positive_examples) ||
              !ReadVecStr(r, out.negative_examples) || !ReadVecStr(r, out.exception_cases) ||
              !ReadVecStr(r, out.related_rule_ids) || !r.ReadStr16(out.verification_status) ||
              !r.ReadU32(conf_bits) || !r.ReadU16(out.schema_version) || !r.ReadU8(syn)) {
            return false;
          }
          out.confidence = U32ToFloat(conf_bits);
          out.is_synthetic = (syn != 0U);
          if (out.positive_example.empty() && !out.positive_examples.empty()) {
            out.positive_example = out.positive_examples.front();
          }
          if (out.negative_example.empty() && !out.negative_examples.empty()) {
            out.negative_example = out.negative_examples.front();
          }
          if (out.exception_note.empty() && !out.exception_cases.empty()) {
            out.exception_note = out.exception_cases.front();
          }
          return true;
        }
        return false;
      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeSentencePatternV1(
    const SentencePatternRecord& r) {
  return WrapBlockVersioned(
      DbBlockType::SentencePatternEntry, hbin::kBlockVersionV1, [&](hbin::ByteWriter& w) {
        const std::string& ex =
            !r.example.empty() ? r.example : (!r.examples.empty() ? r.examples.front() : std::string{});
        if (!w.WriteStr16(r.pattern_id) || !w.WriteStr16(r.language) ||
            !w.WriteStr16(r.sentence_type) || !w.WriteStr16(r.pattern_template) ||
            !w.WriteStr16(r.word_order) || !w.WriteStr16(r.dependency_notes) ||
            !w.WriteStr16(ex) || !w.WriteStr16(r.equivalent_concept_id) ||
            !w.WriteStr16(r.source_id)) {
          return false;
        }
        w.WriteU8(r.is_synthetic ? 1U : 0U);
        return true;
      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeSentencePattern(
    const SentencePatternRecord& r) {
  return WrapBlockVersioned(
      DbBlockType::SentencePatternEntry, hbin::kBlockVersionV2, [&](hbin::ByteWriter& w) {
        const std::string& ex =
            !r.example.empty() ? r.example : (!r.examples.empty() ? r.examples.front() : std::string{});
        if (!w.WriteStr16(r.pattern_id) || !w.WriteStr16(r.language) ||
            !w.WriteStr16(r.sentence_type) || !w.WriteStr16(r.pattern_template) ||
            !w.WriteStr16(r.word_order) || !w.WriteStr16(r.dependency_notes) ||
            !w.WriteStr16(ex) || !w.WriteStr16(r.equivalent_concept_id) ||
            !w.WriteStr16(r.source_id)) {
          return false;
        }
        w.WriteU8(r.is_synthetic ? 1U : 0U);
        if (!w.WriteStr16(r.script) || !WriteVecStr(w, r.phrase_structures) ||
            !w.WriteStr16(r.clause_structure) || !w.WriteStr16(r.subject_predicate_pattern) ||
            !WriteVecStr(w, r.agreement_rules) || !w.WriteStr16(r.word_order_rules) ||
            !WriteVecStr(w, r.related_grammar_ids) || !WriteVecStr(w, r.examples) ||
            !w.WriteStr16(r.verification_status)) {
          return false;
        }
        w.WriteU32(FloatToU32(r.confidence));
        w.WriteU16(r.schema_version == 0U ? hbin::kBlockVersionV2 : r.schema_version);
        return true;
      });
}

core::Result<SentencePatternRecord> HbinDatabaseCodec::DecodeSentencePattern(
    std::span<const std::uint8_t> blk) {
  return UnwrapBlockVersioned<SentencePatternRecord>(
      blk, DbBlockType::SentencePatternEntry,
      [](hbin::ByteReader& r, std::uint16_t ver_num, SentencePatternRecord& out) {
        std::uint8_t syn = 0;
        if (!r.ReadStr16(out.pattern_id) || !r.ReadStr16(out.language) ||
            !r.ReadStr16(out.sentence_type) || !r.ReadStr16(out.pattern_template) ||
            !r.ReadStr16(out.word_order) || !r.ReadStr16(out.dependency_notes) ||
            !r.ReadStr16(out.example) || !r.ReadStr16(out.equivalent_concept_id) ||
            !r.ReadStr16(out.source_id) || !r.ReadU8(syn)) {
          return false;
        }
        out.is_synthetic = (syn != 0U);

        if (ver_num == hbin::kBlockVersionV1) {
          out.schema_version = 1U;
          out.script = (out.language == "hi") ? "Devanagari" : "Latin";
          if (!out.example.empty()) out.examples.push_back(out.example);
          out.verification_status = out.is_synthetic ? "synthetic_verified" : "verified";
          out.confidence = 1.0F;
          return true;
        }

        if (ver_num == hbin::kBlockVersionV2) {
          std::uint32_t conf_bits = 0;
          if (!r.ReadStr16(out.script) || !ReadVecStr(r, out.phrase_structures) ||
              !r.ReadStr16(out.clause_structure) || !r.ReadStr16(out.subject_predicate_pattern) ||
              !ReadVecStr(r, out.agreement_rules) || !r.ReadStr16(out.word_order_rules) ||
              !ReadVecStr(r, out.related_grammar_ids) || !ReadVecStr(r, out.examples) ||
              !r.ReadStr16(out.verification_status) || !r.ReadU32(conf_bits) ||
              !r.ReadU16(out.schema_version)) {
            return false;
          }
          out.confidence = U32ToFloat(conf_bits);
          if (out.example.empty() && !out.examples.empty()) {
            out.example = out.examples.front();
          }
          return true;
        }
        return false;
      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeGrammarLookupEntry(
    const GrammarLookupEntry& e) {
  return WrapBlock(DbBlockType::GrammarLookupEntry, [&](hbin::ByteWriter& w) {
    return w.WriteStr16(e.lookup_key) && w.WriteStr16(e.match_kind) &&
           w.WriteStr16(e.language) && WriteVecStr(w, e.record_ids);
  });
}

core::Result<GrammarLookupEntry> HbinDatabaseCodec::DecodeGrammarLookupEntry(
    std::span<const std::uint8_t> blk) {
  return UnwrapBlock<GrammarLookupEntry>(
      blk, DbBlockType::GrammarLookupEntry, [](hbin::ByteReader& r, GrammarLookupEntry& out) {
        return r.ReadStr16(out.lookup_key) && r.ReadStr16(out.match_kind) &&
               r.ReadStr16(out.language) && ReadVecStr(r, out.record_ids);
      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeSemantic(const SemanticRecord& r) {
  return WrapBlock(DbBlockType::SemanticRelationEntry, [&](hbin::ByteWriter& w) {
    if (!w.WriteStr16(r.semantic_id) || !w.WriteStr16(r.relation_type) ||
        !w.WriteStr16(r.source_term) || !w.WriteStr16(r.target_term) ||
        !w.WriteStr16(r.concept_id) || !w.WriteStr16(r.explanation) ||
        !w.WriteStr16(r.context_cue)) {
      return false;
    }
    w.WriteU8(r.interchangeable ? 1U : 0U);
    if (!w.WriteStr16(r.language) || !w.WriteStr16(r.source_id)) return false;
    w.WriteU8(r.verified ? 1U : 0U);
    return true;
  });
}

core::Result<SemanticRecord> HbinDatabaseCodec::DecodeSemantic(std::span<const std::uint8_t> blk) {
  return UnwrapBlock<SemanticRecord>(blk, DbBlockType::SemanticRelationEntry,
                                     [](hbin::ByteReader& r, SemanticRecord& out) {
                                       std::uint8_t inter = 0, ver = 0;
                                       bool ok = r.ReadStr16(out.semantic_id) &&
                                                 r.ReadStr16(out.relation_type) &&
                                                 r.ReadStr16(out.source_term) &&
                                                 r.ReadStr16(out.target_term) &&
                                                 r.ReadStr16(out.concept_id) &&
                                                 r.ReadStr16(out.explanation) &&
                                                 r.ReadStr16(out.context_cue) && r.ReadU8(inter) &&
                                                 r.ReadStr16(out.language) &&
                                                 r.ReadStr16(out.source_id) && r.ReadU8(ver);
                                       out.interchangeable = (inter != 0U);
                                       out.verified = (ver != 0U);
                                       return ok;
                                     });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeIntent(const IntentRecord& r) {
  return WrapBlock(DbBlockType::IntentEntry, [&](hbin::ByteWriter& w) {
    if (!w.WriteStr16(r.intent_id) || !w.WriteStr16(r.intent_name) || !w.WriteStr16(r.category) ||
        !w.WriteStr16(r.description) || !w.WriteStr16(r.language) || !WriteVecStr(w, r.examples) ||
        !WriteVecStr(w, r.required_slots) || !w.WriteStr16(r.context_requirement) ||
        !WriteVecStr(w, r.related_intents) || !w.WriteStr16(r.ambiguity_condition) ||
        !w.WriteStr16(r.expected_response_category) || !w.WriteStr16(r.source_id)) {
      return false;
    }
    w.WriteU8(r.is_synthetic ? 1U : 0U);
    return true;
  });
}

core::Result<IntentRecord> HbinDatabaseCodec::DecodeIntent(std::span<const std::uint8_t> blk) {
  return UnwrapBlock<IntentRecord>(blk, DbBlockType::IntentEntry,
                                   [](hbin::ByteReader& r, IntentRecord& out) {
                                     std::uint8_t syn = 0;
                                     bool ok = r.ReadStr16(out.intent_id) &&
                                               r.ReadStr16(out.intent_name) &&
                                               r.ReadStr16(out.category) &&
                                               r.ReadStr16(out.description) &&
                                               r.ReadStr16(out.language) &&
                                               ReadVecStr(r, out.examples) &&
                                               ReadVecStr(r, out.required_slots) &&
                                               r.ReadStr16(out.context_requirement) &&
                                               ReadVecStr(r, out.related_intents) &&
                                               r.ReadStr16(out.ambiguity_condition) &&
                                               r.ReadStr16(out.expected_response_category) &&
                                               r.ReadStr16(out.source_id) && r.ReadU8(syn);
                                     out.is_synthetic = (syn != 0U);
                                     return ok;
                                   });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeDialogueTurn(
    const DialogueTurnRecord& r) {
  return WrapBlock(DbBlockType::DialogueTurnEntry, [&](hbin::ByteWriter& w) {
    if (!w.WriteStr16(r.conversation_id)) return false;
    w.WriteU32(r.turn_id);
    if (!w.WriteStr16(r.speaker_role) || !w.WriteStr16(r.original_text) ||
        !w.WriteStr16(r.language) || !w.WriteStr16(r.normalized_text) || !w.WriteStr16(r.intent) ||
        !WriteVecStr(w, r.entities) || !WriteVecStr(w, r.context_references) ||
        !w.WriteStr16(r.expected_response_category) || !w.WriteStr16(r.grammar_annotation) ||
        !w.WriteStr16(r.semantic_annotation) || !w.WriteStr16(r.source_id)) {
      return false;
    }
    w.WriteU8(r.is_synthetic ? 1U : 0U);
    return true;
  });
}

core::Result<DialogueTurnRecord> HbinDatabaseCodec::DecodeDialogueTurn(
    std::span<const std::uint8_t> blk) {
  return UnwrapBlock<DialogueTurnRecord>(
      blk, DbBlockType::DialogueTurnEntry, [](hbin::ByteReader& r, DialogueTurnRecord& out) {
        std::uint8_t syn = 0;
        bool ok = r.ReadStr16(out.conversation_id) && r.ReadU32(out.turn_id) &&
                  r.ReadStr16(out.speaker_role) && r.ReadStr16(out.original_text) &&
                  r.ReadStr16(out.language) && r.ReadStr16(out.normalized_text) &&
                  r.ReadStr16(out.intent) && ReadVecStr(r, out.entities) &&
                  ReadVecStr(r, out.context_references) &&
                  r.ReadStr16(out.expected_response_category) &&
                  r.ReadStr16(out.grammar_annotation) && r.ReadStr16(out.semantic_annotation) &&
                  r.ReadStr16(out.source_id) && r.ReadU8(syn);
        out.is_synthetic = (syn != 0U);
        return ok;
      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeContextKnowledge(
    const ContextKnowledgeRecord& r) {
  return WrapBlock(DbBlockType::ContextRuleEntry, [&](hbin::ByteWriter& w) {
    if (!w.WriteStr16(r.context_id) || !w.WriteStr16(r.context_type) ||
        !w.WriteStr16(r.language) || !w.WriteStr16(r.prior_turn) || !w.WriteStr16(r.current_turn) ||
        !w.WriteStr16(r.resolved_target) || !w.WriteStr16(r.disambiguation_question) ||
        !w.WriteStr16(r.explanation) || !w.WriteStr16(r.source_id)) {
      return false;
    }
    w.WriteU8(r.is_synthetic ? 1U : 0U);
    return true;
  });
}

core::Result<ContextKnowledgeRecord> HbinDatabaseCodec::DecodeContextKnowledge(
    std::span<const std::uint8_t> blk) {
  return UnwrapBlock<ContextKnowledgeRecord>(
      blk, DbBlockType::ContextRuleEntry, [](hbin::ByteReader& r, ContextKnowledgeRecord& out) {
        std::uint8_t syn = 0;
        bool ok = r.ReadStr16(out.context_id) && r.ReadStr16(out.context_type) &&
                  r.ReadStr16(out.language) && r.ReadStr16(out.prior_turn) &&
                  r.ReadStr16(out.current_turn) && r.ReadStr16(out.resolved_target) &&
                  r.ReadStr16(out.disambiguation_question) && r.ReadStr16(out.explanation) &&
                  r.ReadStr16(out.source_id) && r.ReadU8(syn);
        out.is_synthetic = (syn != 0U);
        return ok;
      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeMultilingual(
    const MultilingualRecord& r) {
  return WrapBlock(DbBlockType::MultilingualEntry, [&](hbin::ByteWriter& w) {
    if (!w.WriteStr16(r.multi_id) || !w.WriteStr16(r.record_kind) || !w.WriteStr16(r.concept_id) ||
        !w.WriteStr16(r.english_text) || !w.WriteStr16(r.hindi_devanagari) ||
        !w.WriteStr16(r.hinglish_roman) || !w.WriteStr16(r.grammar_note) ||
        !w.WriteStr16(r.script_hint) || !w.WriteStr16(r.source_id)) {
      return false;
    }
    w.WriteU8(r.verified ? 1U : 0U);
    return true;
  });
}

core::Result<MultilingualRecord> HbinDatabaseCodec::DecodeMultilingual(
    std::span<const std::uint8_t> blk) {
  return UnwrapBlock<MultilingualRecord>(
      blk, DbBlockType::MultilingualEntry, [](hbin::ByteReader& r, MultilingualRecord& out) {
        std::uint8_t ver = 0;
        bool ok = r.ReadStr16(out.multi_id) && r.ReadStr16(out.record_kind) &&
                  r.ReadStr16(out.concept_id) && r.ReadStr16(out.english_text) &&
                  r.ReadStr16(out.hindi_devanagari) && r.ReadStr16(out.hinglish_roman) &&
                  r.ReadStr16(out.grammar_note) && r.ReadStr16(out.script_hint) &&
                  r.ReadStr16(out.source_id) && r.ReadU8(ver);
        out.verified = (ver != 0U);
        return ok;
      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodePragmatics(
    const PragmaticsRecord& r) {
  return WrapBlock(DbBlockType::PragmaticEntry, [&](hbin::ByteWriter& w) {
    if (!w.WriteStr16(r.prag_id) || !w.WriteStr16(r.category) || !w.WriteStr16(r.language) ||
        !w.WriteStr16(r.surface_expression) || !w.WriteStr16(r.intended_meaning) ||
        !w.WriteStr16(r.register_level) || !w.WriteStr16(r.response_guidance) ||
        !w.WriteStr16(r.source_id)) {
      return false;
    }
    w.WriteU8(r.is_synthetic ? 1U : 0U);
    return true;
  });
}

core::Result<PragmaticsRecord> HbinDatabaseCodec::DecodePragmatics(std::span<const std::uint8_t> blk) {
  return UnwrapBlock<PragmaticsRecord>(blk, DbBlockType::PragmaticEntry,
                                       [](hbin::ByteReader& r, PragmaticsRecord& out) {
                                         std::uint8_t syn = 0;
                                         bool ok = r.ReadStr16(out.prag_id) &&
                                                   r.ReadStr16(out.category) &&
                                                   r.ReadStr16(out.language) &&
                                                   r.ReadStr16(out.surface_expression) &&
                                                   r.ReadStr16(out.intended_meaning) &&
                                                   r.ReadStr16(out.register_level) &&
                                                   r.ReadStr16(out.response_guidance) &&
                                                   r.ReadStr16(out.source_id) && r.ReadU8(syn);
                                         out.is_synthetic = (syn != 0U);
                                         return ok;
                                       });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeResponseKnowledge(
    const ResponseKnowledgeRecord& r) {
  return WrapBlock(DbBlockType::ResponseKnowledgeEntry, [&](hbin::ByteWriter& w) {
    if (!w.WriteStr16(r.resp_id) || !w.WriteStr16(r.category) || !w.WriteStr16(r.language) ||
        !w.WriteStr16(r.intent) || !w.WriteStr16(r.pattern) || !WriteVecStr(w, r.variations) ||
        !w.WriteStr16(r.coherence_rule) || !w.WriteStr16(r.source_id)) {
      return false;
    }
    w.WriteU8(r.is_synthetic ? 1U : 0U);
    return true;
  });
}

core::Result<ResponseKnowledgeRecord> HbinDatabaseCodec::DecodeResponseKnowledge(
    std::span<const std::uint8_t> blk) {
  return UnwrapBlock<ResponseKnowledgeRecord>(
      blk, DbBlockType::ResponseKnowledgeEntry, [](hbin::ByteReader& r, ResponseKnowledgeRecord& out) {
        std::uint8_t syn = 0;
        bool ok = r.ReadStr16(out.resp_id) && r.ReadStr16(out.category) &&
                  r.ReadStr16(out.language) && r.ReadStr16(out.intent) &&
                  r.ReadStr16(out.pattern) && ReadVecStr(r, out.variations) &&
                  r.ReadStr16(out.coherence_rule) && r.ReadStr16(out.source_id) && r.ReadU8(syn);
        out.is_synthetic = (syn != 0U);
        return ok;
      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeDatasetSample(
    const DatasetSampleRecord& r) {
  return WrapBlock(DbBlockType::DatasetSampleEntry, [&](hbin::ByteWriter& w) {
    if (!w.WriteStr16(r.sample_id) || !w.WriteStr16(r.split) || !w.WriteStr16(r.language) ||
        !w.WriteStr16(r.input_text) || !WriteVecStr(w, r.context_turns) ||
        !w.WriteStr16(r.intent) || !w.WriteStr16(r.target_response)) {
      return false;
    }
    w.WriteU32(FloatToU32(r.quality_score));
    if (!w.WriteStr16(r.source_id) || !w.WriteStr16(r.license)) return false;
    w.WriteU8(r.is_synthetic ? 1U : 0U);
    return true;
  });
}

core::Result<DatasetSampleRecord> HbinDatabaseCodec::DecodeDatasetSample(
    std::span<const std::uint8_t> blk) {
  return UnwrapBlock<DatasetSampleRecord>(
      blk, DbBlockType::DatasetSampleEntry, [](hbin::ByteReader& r, DatasetSampleRecord& out) {
        std::uint32_t qbits = 0;
        std::uint8_t syn = 0;
        bool ok = r.ReadStr16(out.sample_id) && r.ReadStr16(out.split) &&
                  r.ReadStr16(out.language) && r.ReadStr16(out.input_text) &&
                  ReadVecStr(r, out.context_turns) && r.ReadStr16(out.intent) &&
                  r.ReadStr16(out.target_response) && r.ReadU32(qbits) &&
                  r.ReadStr16(out.source_id) && r.ReadStr16(out.license) && r.ReadU8(syn);
        out.quality_score = U32ToFloat(qbits);
        out.is_synthetic = (syn != 0U);
        return ok;
      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeProvenance(const ProvenanceRecord& r) {
  return WrapBlock(DbBlockType::ProvenanceEntry, [&](hbin::ByteWriter& w) {
    if (!w.WriteStr16(r.source_id) || !w.WriteStr16(r.source_name) || !w.WriteStr16(r.source_url) ||
        !w.WriteStr16(r.license) || !w.WriteStr16(r.retrieval_date) || !w.WriteStr16(r.version) ||
        !w.WriteStr16(r.attribution) || !w.WriteStr16(r.processing_history)) {
      return false;
    }
    w.WriteU8(r.verified_linguistic ? 1U : 0U);
    return true;
  });
}

core::Result<ProvenanceRecord> HbinDatabaseCodec::DecodeProvenance(std::span<const std::uint8_t> blk) {
  return UnwrapBlock<ProvenanceRecord>(blk, DbBlockType::ProvenanceEntry,
                                       [](hbin::ByteReader& r, ProvenanceRecord& out) {
                                         std::uint8_t vl = 0;
                                         bool ok = r.ReadStr16(out.source_id) &&
                                                   r.ReadStr16(out.source_name) &&
                                                   r.ReadStr16(out.source_url) &&
                                                   r.ReadStr16(out.license) &&
                                                   r.ReadStr16(out.retrieval_date) &&
                                                   r.ReadStr16(out.version) &&
                                                   r.ReadStr16(out.attribution) &&
                                                   r.ReadStr16(out.processing_history) &&
                                                   r.ReadU8(vl);
                                         out.verified_linguistic = (vl != 0U);
                                         return ok;
                                       });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeIndexEntry(const DbIndexEntry& e) {
  return WrapBlock(DbBlockType::GlobalIndexEntry, [&](hbin::ByteWriter& w) {
    if (!w.WriteStr16(e.record_id) || !w.WriteStr16(e.domain) || !w.WriteStr16(e.sub_key) ||
        !w.WriteStr16(e.language) || !w.WriteStr16(e.relative_path)) {
      return false;
    }
    w.WriteU64(e.block_offset);
    w.WriteU32(e.block_total_size);
    w.WriteU16(e.block_type);
    return true;
  });
}

core::Result<DbIndexEntry> HbinDatabaseCodec::DecodeIndexEntry(std::span<const std::uint8_t> blk) {
  return UnwrapBlock<DbIndexEntry>(blk, DbBlockType::GlobalIndexEntry,
                                   [](hbin::ByteReader& r, DbIndexEntry& out) {
                                     return r.ReadStr16(out.record_id) && r.ReadStr16(out.domain) &&
                                            r.ReadStr16(out.sub_key) &&
                                            r.ReadStr16(out.language) &&
                                            r.ReadStr16(out.relative_path) &&
                                            r.ReadU64(out.block_offset) &&
                                            r.ReadU32(out.block_total_size) &&
                                            r.ReadU16(out.block_type);
                                   });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeIntegrityEntry(
    const DbIntegrityEntry& e) {
  return WrapBlock(DbBlockType::IntegrityEntry, [&](hbin::ByteWriter& w) {
    if (!w.WriteStr16(e.relative_path)) return false;
    w.WriteU64(e.file_size);
    w.WriteU32(e.record_count);
    w.WriteU32(e.header_crc32);
    w.WriteU32(e.payload_crc32);
    w.WriteBytes(e.sha256_digest);
    return true;
  });
}

core::Result<DbIntegrityEntry> HbinDatabaseCodec::DecodeIntegrityEntry(
    std::span<const std::uint8_t> blk) {
  return UnwrapBlock<DbIntegrityEntry>(blk, DbBlockType::IntegrityEntry,
                                       [](hbin::ByteReader& r, DbIntegrityEntry& out) {
                                         return r.ReadStr16(out.relative_path) &&
                                                r.ReadU64(out.file_size) &&
                                                r.ReadU32(out.record_count) &&
                                                r.ReadU32(out.header_crc32) &&
                                                r.ReadU32(out.payload_crc32) &&
                                                r.ReadBytes(out.sha256_digest);
                                       });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeManifestEntry(
    const DbManifestEntry& e) {
  return WrapBlock(DbBlockType::ManifestEntry, [&](hbin::ByteWriter& w) {
    if (!w.WriteStr16(e.relative_path) || !w.WriteStr16(e.domain)) return false;
    w.WriteU32(e.record_count);
    w.WriteU16(e.file_type);
    return w.WriteStr16(e.schema_version);
  });
}

core::Result<DbManifestEntry> HbinDatabaseCodec::DecodeManifestEntry(
    std::span<const std::uint8_t> blk) {
  return UnwrapBlock<DbManifestEntry>(blk, DbBlockType::ManifestEntry,
                                      [](hbin::ByteReader& r, DbManifestEntry& out) {
                                        return r.ReadStr16(out.relative_path) &&
                                               r.ReadStr16(out.domain) &&
                                               r.ReadU32(out.record_count) &&
                                               r.ReadU16(out.file_type) &&
                                               r.ReadStr16(out.schema_version);
                                      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeVersionInfo(
    const DbVersionInfo& v) {
  return WrapBlock(DbBlockType::VersionEntry, [&](hbin::ByteWriter& w) {
    if (!w.WriteStr16(v.db_id) || !w.WriteStr16(v.db_version)) return false;
    w.WriteU32(v.db_version_packed);
    w.WriteU16(v.hbin_schema_major);
    w.WriteU16(v.hbin_schema_minor);
    w.WriteU32(v.total_files);
    w.WriteU32(v.total_records);
    return w.WriteStr16(v.created_date);
  });
}

core::Result<DbVersionInfo> HbinDatabaseCodec::DecodeVersionInfo(std::span<const std::uint8_t> blk) {
  return UnwrapBlock<DbVersionInfo>(blk, DbBlockType::VersionEntry,
                                    [](hbin::ByteReader& r, DbVersionInfo& out) {
                                      return r.ReadStr16(out.db_id) &&
                                             r.ReadStr16(out.db_version) &&
                                             r.ReadU32(out.db_version_packed) &&
                                             r.ReadU16(out.hbin_schema_major) &&
                                             r.ReadU16(out.hbin_schema_minor) &&
                                             r.ReadU32(out.total_files) &&
                                             r.ReadU32(out.total_records) &&
                                             r.ReadStr16(out.created_date);
                                    });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeRuntimeConfigV1(
    const RuntimeConfig& c) {
  return WrapBlockVersioned(DbBlockType::RuntimeConfigEntry, hbin::kBlockVersionV1,
                              [&](hbin::ByteWriter& w) {
                                if (!w.WriteStr16(c.config_id)) return false;
                                w.WriteU16(c.schema_version);
                                if (!w.WriteStr16(c.version) ||
                                    !w.WriteStr16(c.assistant_identity)) {
                                  return false;
                                }
                                w.WriteU8(c.offline_only ? 1U : 0U);
                                w.WriteU32(c.audio_sample_rate_hz);
                                w.WriteU16(c.audio_channels);
                                w.WriteU32(c.rules_cache_capacity);
                                w.WriteU32(c.db_cache_entries);
                                return true;
                              });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseCodec::EncodeRuntimeConfig(
    const RuntimeConfig& c) {
  return WrapBlockVersioned(DbBlockType::RuntimeConfigEntry, hbin::kBlockVersionV2,
                              [&](hbin::ByteWriter& w) {
                                if (!w.WriteStr16(c.config_id)) return false;
                                w.WriteU16(c.schema_version);
                                if (!w.WriteStr16(c.version) || !w.WriteStr16(c.environment) ||
                                    !w.WriteStr16(c.assistant_identity) ||
                                    !w.WriteStr16(c.voice_profile)) {
                                  return false;
                                }
                                w.WriteU8(c.offline_only ? 1U : 0U);
                                w.WriteU8(c.assistant_enabled_by_default ? 1U : 0U);
                                w.WriteU8(c.strict_integrity_check ? 1U : 0U);
                                w.WriteU32(c.rules_cache_capacity);
                                w.WriteU32(c.db_cache_entries);
                                w.WriteU32(c.db_cache_max_bytes);
                                w.WriteU32(c.audio_sample_rate_hz);
                                w.WriteU16(c.audio_channels);
                                w.WriteU16(c.audio_frame_ms);
                                w.WriteU32(c.vad_silence_threshold_ms);
                                w.WriteU8(c.echo_cancellation_enabled ? 1U : 0U);
                                w.WriteU8(c.barge_in_enabled ? 1U : 0U);
                                if (!w.WriteStr16(c.default_language) ||
                                    !WriteVecStr(w, c.supported_languages)) {
                                  return false;
                                }
                                w.WriteU16(c.max_context_turns);
                                w.WriteU32(c.max_memory_budget_mb);
                                return true;
                              });
}

core::Result<RuntimeConfig> HbinDatabaseCodec::DecodeRuntimeConfig(
    std::span<const std::uint8_t> blk) {
  return UnwrapBlockVersioned<RuntimeConfig>(
      blk, DbBlockType::RuntimeConfigEntry,
      [](hbin::ByteReader& r, std::uint16_t ver_num, RuntimeConfig& out) {
        if (ver_num == hbin::kBlockVersionV1) {
          std::uint8_t offline = 0;
          if (!r.ReadStr16(out.config_id) || !r.ReadU16(out.schema_version) ||
              !r.ReadStr16(out.version) || !r.ReadStr16(out.assistant_identity) ||
              !r.ReadU8(offline) || !r.ReadU32(out.audio_sample_rate_hz) ||
              !r.ReadU16(out.audio_channels) || !r.ReadU32(out.rules_cache_capacity) ||
              !r.ReadU32(out.db_cache_entries)) {
            return false;
          }
          out.offline_only = (offline != 0U);
          out.migrated_from_v1 = true;
          return true;
        }
        if (ver_num == hbin::kBlockVersionV2) {
          std::uint8_t offline = 0, en_def = 0, strict_int = 0, echo = 0, barge = 0;
          if (!r.ReadStr16(out.config_id) || !r.ReadU16(out.schema_version) ||
              !r.ReadStr16(out.version) || !r.ReadStr16(out.environment) ||
              !r.ReadStr16(out.assistant_identity) || !r.ReadStr16(out.voice_profile) ||
              !r.ReadU8(offline) || !r.ReadU8(en_def) || !r.ReadU8(strict_int) ||
              !r.ReadU32(out.rules_cache_capacity) || !r.ReadU32(out.db_cache_entries) ||
              !r.ReadU32(out.db_cache_max_bytes) || !r.ReadU32(out.audio_sample_rate_hz) ||
              !r.ReadU16(out.audio_channels) || !r.ReadU16(out.audio_frame_ms) ||
              !r.ReadU32(out.vad_silence_threshold_ms) || !r.ReadU8(echo) ||
              !r.ReadU8(barge) || !r.ReadStr16(out.default_language) ||
              !ReadVecStr(r, out.supported_languages) || !r.ReadU16(out.max_context_turns) ||
              !r.ReadU32(out.max_memory_budget_mb)) {
            return false;
          }
          out.offline_only = (offline != 0U);
          out.assistant_enabled_by_default = (en_def != 0U);
          out.strict_integrity_check = (strict_int != 0U);
          out.echo_cancellation_enabled = (echo != 0U);
          out.barge_in_enabled = (barge != 0U);
          out.migrated_from_v1 = false;
          return true;
        }
        return false;
      });
}

core::Result<std::vector<std::uint8_t>> HbinDatabaseReader::ReadBlockAt(
    const std::filesystem::path& file_path, std::uint64_t offset, std::uint32_t total_size) {
  if (total_size < hbin::kBlockHeaderSize ||
      total_size > hbin::kBlockHeaderSize + hbin::kMaxBlockPayloadBytes) {
    return core::Result<std::vector<std::uint8_t>>::Error(core::ErrorCode::StorageCorruption,
                                                          "Invalid HBIN block size");
  }
  std::ifstream in(file_path, std::ios::binary);
  if (!in.is_open()) {
    return core::Result<std::vector<std::uint8_t>>::Error(core::ErrorCode::NotFound,
                                                          "Cannot open DB file: " + file_path.string());
  }
  in.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
  if (!in.good()) {
    return core::Result<std::vector<std::uint8_t>>::Error(core::ErrorCode::StorageCorruption,
                                                          "Seek beyond EOF");
  }
  std::vector<std::uint8_t> buf(total_size);
  if (!in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()))) {
    return core::Result<std::vector<std::uint8_t>>::Error(core::ErrorCode::IoError,
                                                          "Failed reading HBIN block");
  }
  return core::Result<std::vector<std::uint8_t>>::Ok(std::move(buf));
}

core::Result<std::vector<std::vector<std::uint8_t>>> HbinDatabaseReader::ReadAllBlocks(
    const std::filesystem::path& file_path, std::size_t max_bytes) {
  std::error_code ec;
  const auto fsize = std::filesystem::file_size(file_path, ec);
  if (ec || fsize < hbin::kFileHeaderSize || fsize > max_bytes) {
    return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
        core::ErrorCode::StorageCorruption, "Invalid DB file size: " + file_path.string());
  }
  std::ifstream in(file_path, std::ios::binary);
  if (!in.is_open()) {
    return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
        core::ErrorCode::IoError, "Cannot open DB file: " + file_path.string());
  }
  std::vector<std::uint8_t> raw(static_cast<std::size_t>(fsize));
  if (!in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()))) {
    return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
        core::ErrorCode::IoError, "Failed reading DB file");
  }
  auto hdr = hbin::ParseFileHeader(raw);
  if (!hdr.ok()) {
    return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(hdr.status.code,
                                                                       hdr.status.message);
  }
  if (hbin::kFileHeaderSize + hdr.value.payload_length != raw.size()) {
    return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
        core::ErrorCode::StorageCorruption, "Payload size mismatch");
  }
  const auto payload = std::span<const std::uint8_t>(raw).subspan(hbin::kFileHeaderSize);
  if (hbin::ComputeCrc32(payload) != hdr.value.payload_crc32) {
    return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
        core::ErrorCode::IntegrityFailed, "File payload CRC32 mismatch");
  }

  std::vector<std::vector<std::uint8_t>> out;
  out.reserve(hdr.value.record_count);
  std::size_t cursor = 0;
  for (std::uint32_t i = 0; i < hdr.value.record_count; ++i) {
    if (cursor + hbin::kBlockHeaderSize > payload.size()) {
      return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
          core::ErrorCode::StorageCorruption, "Truncated block header");
    }
    auto bh = hbin::ParseBlockHeader(payload.subspan(cursor, hbin::kBlockHeaderSize));
    if (!bh.ok()) {
      return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(bh.status.code,
                                                                         bh.status.message);
    }
    const std::size_t tot = hbin::kBlockHeaderSize + bh.value.payload_length;
    if (cursor + tot > payload.size()) {
      return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
          core::ErrorCode::StorageCorruption, "Block overflows file");
    }
    const auto full = payload.subspan(cursor, tot);
    out.emplace_back(full.begin(), full.end());
    cursor += tot;
  }
  if (cursor != payload.size()) {
    return core::Result<std::vector<std::vector<std::uint8_t>>>::Error(
        core::ErrorCode::StorageCorruption, "Trailing unparsed bytes");
  }
  return core::Result<std::vector<std::vector<std::uint8_t>>>::Ok(std::move(out));
}

core::Status HbinDatabaseWriter::WriteHbinFileAtomic(
    const std::filesystem::path& file_path,
    DbFileType file_type,
    std::uint16_t flags,
    const std::vector<std::vector<std::uint8_t>>& blocks) {
  std::error_code ec;
  std::filesystem::create_directories(file_path.parent_path(), ec);
  auto encoded = hbin::EncodeHbinFile(static_cast<hbin::FileType>(file_type), flags, blocks);
  if (!encoded.ok()) {
    return encoded.status;
  }
  auto tmp = file_path;
  tmp += ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
      return core::Status::Error(core::ErrorCode::IoError,
                                 "Cannot open temp file: " + tmp.string());
    }
    if (!out.write(reinterpret_cast<const char*>(encoded.value.data()),
                   static_cast<std::streamsize>(encoded.value.size()))) {
      return core::Status::Error(core::ErrorCode::IoError, "Write failed: " + tmp.string());
    }
    out.flush();
    if (!out.good()) {
      return core::Status::Error(core::ErrorCode::IoError, "Flush failed: " + tmp.string());
    }
  }
  std::filesystem::rename(tmp, file_path, ec);
  if (ec) {
    std::filesystem::remove(tmp, ec);
    return core::Status::Error(core::ErrorCode::IoError, "Atomic rename failed");
  }
  return core::Status::Ok();
}

}  // namespace friday::database
