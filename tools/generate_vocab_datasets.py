#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Generate verified English, Hindi (Devanagari), and Hinglish JSONL datasets from curated source modules."""

import json
import os
import sys
import unicodedata

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
TOOLS = os.path.dirname(__file__)
sys.path.insert(0, TOOLS)

from vocab_data_en import EN_POLYSEMY, EN_CORE_WORDS
from vocab_data_en_ext import EN_EXT_WORDS
from vocab_data_en_ext2 import EN_EXT2_WORDS
from vocab_data_en_ext3 import EN_EXT3_WORDS
from vocab_data_en_ext4 import EN_EXT4_WORDS

from vocab_data_hi import HI_POLYSEMY, HI_CORE_WORDS
from vocab_data_hi_ext import HI_EXT_WORDS
from vocab_data_hi_ext2 import HI_EXT2_WORDS
from vocab_data_hi_ext3 import HI_EXT3_WORDS
from vocab_data_hi_ext4 import HI_EXT4_WORDS
from vocab_data_hi_ext5 import HI_EXT5_WORDS
from vocab_data_hi_ext6 import HI_EXT6_WORDS

from vocab_data_hg import HG_CORE_WORDS
from vocab_data_hg_ext import HG_EXT_WORDS
from vocab_data_hg_ext2 import HG_EXT2_WORDS


def nfc(s):
    return unicodedata.normalize("NFC", s.strip()) if isinstance(s, str) else ""


def clean_list(items):
    out = []
    seen = set()
    for item in items or []:
        t = nfc(item)
        if t and t != "-" and t.lower() not in seen:
            seen.add(t.lower())
            out.append(t)
    return out


def infer_freq_class(rank):
    if rank <= 0:
        return ""
    if rank <= 150:
        return "very_common"
    if rank <= 600:
        return "common"
    if rank <= 2000:
        return "uncommon"
    return "rare"


def load_baseline_keys():
    tsv_path = os.path.join(ROOT, "DATABASE", "SOURCE_DATA", "vocabulary", "core_vocabulary.tsv")
    seen_ids = set()
    seen_word_lang = set()
    with open(tsv_path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\r\n")
            if not line or line.startswith("#"):
                continue
            cols = line.split("\t")
            if len(cols) >= 3:
                wid = cols[0].strip()
                word = nfc(cols[1]).lower()
                lang = cols[2].strip().lower()
                seen_ids.add(wid)
                seen_word_lang.add((word, lang))
    return seen_ids, seen_word_lang


def make_en_record(wid, row):
    if len(row) == 7:
        word, pos, domain, reg, rank, senses_raw, infl = row
        w = nfc(word)
        senses = []
        add_meanings = []
        for idx, s in enumerate(senses_raw):
            sid, spos, sdef, sdom, sex, ssyns, sants = s
            sdef_c = nfc(sdef)
            senses.append({
                "sense_id": sid,
                "pos": spos,
                "definition": sdef_c,
                "short_definition": sdef_c,
                "context_domain": sdom,
                "example": nfc(sex),
                "synonyms": clean_list(ssyns),
                "antonyms": clean_list(sants),
            })
            if idx > 0:
                add_meanings.append(sdef_c)
        primary = senses[0]["definition"] if senses else ""
    else:
        word, pos, domain, reg, rank, meaning, infl, syns, ants, example = row
        w = nfc(word)
        m = nfc(meaning)
        if not m or m.lower().startswith("dupe"):
            return None
        primary = m
        add_meanings = []
        senses = [{
            "sense_id": "S1",
            "pos": pos.split("|")[0],
            "definition": m,
            "short_definition": m,
            "context_domain": domain,
            "example": nfc(example),
            "synonyms": clean_list(syns),
            "antonyms": clean_list(ants),
        }]

    if not primary:
        return None
    is_slang = (reg == "slang" or domain == "slang")
    return {
        "word_id": wid,
        "original_word": w,
        "canonical": w,
        "normalized": w,
        "language": "en",
        "script": "Latin",
        "native_script": w,
        "romanized": w,
        "transliteration": w,
        "pronunciation": "",
        "pos": pos,
        "primary_meaning": primary,
        "additional_meanings": add_meanings,
        "short_definition": primary,
        "senses": senses,
        "inflected_forms": clean_list(infl),
        "alternate_forms": [],
        "frequency_rank": int(rank),
        "frequency_class": infer_freq_class(int(rank)),
        "register_type": reg,
        "domain": domain,
        "is_slang": is_slang,
        "source_id": "SRC-LING-EN-02",
        "verification_status": "verified",
        "schema_version": 2,
        "confidence": 1.0,
        "verified": True,
        "is_synthetic": False,
    }


def make_hi_record(wid, row):
    if len(row) == 7:
        word, roman, pos, reg, rank, senses_raw, infl = row
        w = nfc(word)
        rom = nfc(roman)
        senses = []
        add_meanings = []
        for idx, s in enumerate(senses_raw):
            sid, spos, sdef, sdom, sex, sex_tr, ssyns, sants = s
            sdef_c = nfc(sdef)
            senses.append({
                "sense_id": sid,
                "pos": spos,
                "definition": sdef_c,
                "short_definition": sdef_c,
                "context_domain": sdom,
                "example": nfc(sex),
                "example_translation": nfc(sex_tr),
                "synonyms": clean_list(ssyns),
                "antonyms": clean_list(sants),
            })
            if idx > 0:
                add_meanings.append(sdef_c)
        primary = senses[0]["definition"] if senses else ""
        domain = senses[0]["context_domain"] if senses else "general"
    else:
        word, roman, pos, domain, reg, rank, meaning, infl, syns, ants, example, example_tr = row
        w = nfc(word)
        rom = nfc(roman)
        m = nfc(meaning)
        if not m or m.lower().startswith("dupe"):
            return None
        primary = m
        add_meanings = []
        senses = [{
            "sense_id": "S1",
            "pos": pos.split("|")[0],
            "definition": m,
            "short_definition": m,
            "context_domain": domain,
            "example": nfc(example),
            "example_translation": nfc(example_tr),
            "synonyms": clean_list(syns),
            "antonyms": clean_list(ants),
        }]

    if not primary:
        return None
    is_slang = (reg == "slang" or domain == "slang")
    return {
        "word_id": wid,
        "original_word": w,
        "canonical": w,
        "normalized": w,
        "language": "hi",
        "script": "Devanagari",
        "native_script": w,
        "romanized": rom,
        "transliteration": rom,
        "pronunciation": rom,
        "pos": pos,
        "primary_meaning": primary,
        "additional_meanings": add_meanings,
        "short_definition": primary,
        "senses": senses,
        "inflected_forms": clean_list(infl),
        "alternate_forms": [],
        "frequency_rank": int(rank),
        "frequency_class": infer_freq_class(int(rank)),
        "register_type": reg,
        "domain": domain,
        "is_slang": is_slang,
        "source_id": "SRC-LING-HI-02",
        "verification_status": "verified",
        "schema_version": 2,
        "confidence": 1.0,
        "verified": True,
        "is_synthetic": False,
    }


def make_hg_record(wid, row):
    word, native_dev, pos, domain, reg, rank, meaning, alt_forms, infl, syns, ants, example, example_tr = row
    w = nfc(word)
    nat = nfc(native_dev)
    m = nfc(meaning)
    if not m or m.lower().startswith("dupe"):
        return None
    senses = [{
        "sense_id": "S1",
        "pos": pos.split("|")[0],
        "definition": m,
        "short_definition": m,
        "context_domain": domain,
        "example": nfc(example),
        "example_translation": nfc(example_tr),
        "synonyms": clean_list(syns),
        "antonyms": clean_list(ants),
    }]
    is_slang = (reg == "slang" or domain == "slang")
    return {
        "word_id": wid,
        "original_word": w,
        "canonical": w,
        "normalized": w,
        "language": "hinglish",
        "script": "Latin",
        "native_script": nat,
        "romanized": w,
        "transliteration": w,
        "pronunciation": w,
        "pos": pos,
        "primary_meaning": m,
        "additional_meanings": [],
        "short_definition": m,
        "senses": senses,
        "inflected_forms": clean_list(infl),
        "alternate_forms": clean_list(alt_forms),
        "frequency_rank": int(rank),
        "frequency_class": infer_freq_class(int(rank)),
        "register_type": reg,
        "domain": domain,
        "is_slang": is_slang,
        "source_id": "SRC-LING-HG-02",
        "verification_status": "verified",
        "schema_version": 2,
        "confidence": 1.0,
        "verified": True,
        "is_synthetic": False,
    }


def build_language_jsonl(lang, id_prefix, start_num, raw_rows, builder, out_path, seen_ids, seen_word_lang):
    records = []
    skipped_dupes = 0
    skipped_stubs = 0
    seq = start_num
    for row in raw_rows:
        wid = f"{id_prefix}-{seq:04d}"
        while wid in seen_ids:
            seq += 1
            wid = f"{id_prefix}-{seq:04d}"
        rec = builder(wid, row)
        if rec is None:
            skipped_stubs += 1
            continue
        key = (rec["normalized"].lower(), lang)
        if key in seen_word_lang:
            skipped_dupes += 1
            continue
        seen_ids.add(wid)
        seen_word_lang.add(key)
        records.append(rec)
        seq += 1

    with open(out_path, "w", encoding="utf-8") as f:
        for rec in records:
            f.write(json.dumps(rec, ensure_ascii=False) + "\n")
    return len(records), skipped_dupes, skipped_stubs


def main():
    seen_ids, seen_word_lang = load_baseline_keys()
    vocab_dir = os.path.join(ROOT, "DATABASE", "SOURCE_DATA", "vocabulary")

    en_raw = list(EN_POLYSEMY) + list(EN_CORE_WORDS) + list(EN_EXT_WORDS) + list(EN_EXT2_WORDS) + list(EN_EXT3_WORDS) + list(EN_EXT4_WORDS)
    hi_raw = list(HI_POLYSEMY) + list(HI_CORE_WORDS) + list(HI_EXT_WORDS) + list(HI_EXT2_WORDS) + list(HI_EXT3_WORDS) + list(HI_EXT4_WORDS) + list(HI_EXT5_WORDS) + list(HI_EXT6_WORDS)
    hg_raw = list(HG_CORE_WORDS) + list(HG_EXT_WORDS) + list(HG_EXT2_WORDS)

    en_cnt, en_dup, en_stub = build_language_jsonl(
        "en", "LEX-EN", 18, en_raw, make_en_record,
        os.path.join(vocab_dir, "english_vocabulary.jsonl"), seen_ids, seen_word_lang
    )
    hi_cnt, hi_dup, hi_stub = build_language_jsonl(
        "hi", "LEX-HI", 12, hi_raw, make_hi_record,
        os.path.join(vocab_dir, "hindi_vocabulary.jsonl"), seen_ids, seen_word_lang
    )
    hg_cnt, hg_dup, hg_stub = build_language_jsonl(
        "hinglish", "LEX-HG", 9, hg_raw, make_hg_record,
        os.path.join(vocab_dir, "hinglish_vocabulary.jsonl"), seen_ids, seen_word_lang
    )

    print(f"EN: emitted={en_cnt}, baseline=17, total={en_cnt + 17}, skipped_dupes={en_dup}, skipped_stubs={en_stub}")
    print(f"HI: emitted={hi_cnt}, baseline=11, total={hi_cnt + 11}, skipped_dupes={hi_dup}, skipped_stubs={hi_stub}")
    print(f"HG: emitted={hg_cnt}, baseline=8, total={hg_cnt + 8}, skipped_dupes={hg_dup}, skipped_stubs={hg_stub}")
    print(f"GRAND TOTAL: {en_cnt + hi_cnt + hg_cnt + 36}")


if __name__ == "__main__":
    main()
