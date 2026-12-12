#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Generate FRIDAY Morphology Database Expansion v1 source JSONL files, schema, and manifest."""

import json
import pathlib
import sys
import unicodedata

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

import morph_data_en as en
import morph_data_hi as hi
import morph_data_hg as hg

MORPH_DIR = ROOT / "DATABASE" / "SOURCE_DATA" / "morphology"
VOCAB_DIR = ROOT / "DATABASE" / "SOURCE_DATA" / "vocabulary"


def nfc(s: str) -> str:
    return unicodedata.normalize("NFC", s or "")


def load_vocab_maps():
    """Load all existing Vocabulary records without modifying any vocabulary file."""
    by_lang_norm = {}   # (lang, lower_nfc) -> word_id
    by_lang_roman = {}  # (lang, lower_nfc) -> word_id
    by_id = {}          # word_id -> rec

    def register(rec):
        wid = rec.get("word_id", "")
        lang = (rec.get("language") or "").lower()
        if not wid or not lang:
            return
        by_id[wid] = rec
        for field in ("canonical", "original_word", "normalized"):
            val = nfc(rec.get(field, "")).strip().lower()
            if val:
                by_lang_norm.setdefault((lang, val), wid)
        for field in ("romanized", "transliteration"):
            val = nfc(rec.get(field, "")).strip().lower()
            if val:
                by_lang_roman.setdefault((lang, val), wid)
        for alt in rec.get("alternate_forms") or []:
            val = nfc(alt).strip().lower()
            if val:
                by_lang_roman.setdefault((lang, val), wid)

    core_tsv = VOCAB_DIR / "core_vocabulary.tsv"
    if core_tsv.exists():
        for line in core_tsv.read_text(encoding="utf-8").splitlines():
            if not line or line.startswith("#"):
                continue
            cols = line.split("\t")
            if len(cols) >= 5:
                register({
                    "word_id": cols[0],
                    "canonical": cols[1],
                    "normalized": cols[1],
                    "language": cols[2],
                    "romanized": "" if cols[4] == "-" else cols[4],
                })

    for fname in ("english_vocabulary.jsonl", "hindi_vocabulary.jsonl", "hinglish_vocabulary.jsonl"):
        p = VOCAB_DIR / fname
        if not p.exists():
            continue
        for line in p.read_text(encoding="utf-8").splitlines():
            line = line.strip()
            if not line:
                continue
            register(json.loads(line))

    return by_lang_norm, by_lang_roman, by_id


def load_baseline_keys():
    """Read baseline morphology_rules.jsonl so we never collide on morph_id or semantic keys."""
    baseline_ids = set()
    baseline_keys = set()
    p = VOCAB_DIR / "morphology_rules.jsonl"
    if p.exists():
        for line in p.read_text(encoding="utf-8").splitlines():
            line = line.strip()
            if not line:
                continue
            j = json.loads(line)
            baseline_ids.add(j["morph_id"])
            key = (
                j["language"].lower(),
                j["morph_type"].lower(),
                nfc(j["base_form"]).lower(),
                nfc(j["transformed_form"]).lower(),
                j["grammatical_features"].lower(),
            )
            baseline_keys.add(key)
    return baseline_ids, baseline_keys


def resolve_word_id(by_lang_norm, by_lang_roman, lang, form, roman=""):
    k1 = (lang, nfc(form).strip().lower())
    if k1 in by_lang_norm:
        return by_lang_norm[k1]
    if k1 in by_lang_roman:
        return by_lang_roman[k1]
    if roman:
        k2 = (lang, nfc(roman).strip().lower())
        if k2 in by_lang_norm:
            return by_lang_norm[k2]
        if k2 in by_lang_roman:
            return by_lang_roman[k2]
    return ""


def make_record(**kwargs):
    lemma = nfc(kwargs["lemma"])
    base_form = nfc(kwargs.get("base_form", lemma))
    inflected = nfc(kwargs["inflected_form"])
    transformed = nfc(kwargs.get("transformed_form", inflected))
    example = nfc(kwargs["example"])
    examples = [nfc(e) for e in kwargs.get("examples", [example] if example else [])]
    alts = []
    seen_alt = set()
    for a in kwargs.get("alternate_spellings", []):
        na = nfc(a)
        if na and na.lower() not in seen_alt and na.lower() != inflected.lower():
            seen_alt.add(na.lower())
            alts.append(na)
    related = []
    seen_rel = set()
    base_wid = kwargs.get("base_word_id", "")
    for wid in kwargs.get("related_word_ids", []):
        if wid and wid != base_wid and wid not in seen_rel:
            seen_rel.add(wid)
            related.append(wid)

    return {
        "morph_id": kwargs["morph_id"],
        "base_word_id": base_wid,
        "language": kwargs["language"],
        "script": kwargs["script"],
        "morph_type": kwargs["morph_type"],
        "morpheme": nfc(kwargs["morpheme"]),
        "root_word": nfc(kwargs.get("root_word", base_form)),
        "lemma": lemma,
        "stem": nfc(kwargs.get("stem", kwargs.get("root_word", lemma))),
        "base_form": base_form,
        "transformed_form": transformed,
        "inflected_form": inflected,
        "normalized_form": inflected,
        "romanized_form": nfc(kwargs.get("romanized_form", "")),
        "pos": kwargs["pos"],
        "morph_category": kwargs["morph_category"],
        "inflection_type": kwargs["inflection_type"],
        "prefix": nfc(kwargs.get("prefix", "")),
        "suffix": nfc(kwargs.get("suffix", "")),
        "derivation_info": nfc(kwargs.get("derivation_info", "")),
        "grammatical_features": kwargs["grammatical_features"],
        "transformation_rule": nfc(kwargs.get("transformation_rule", "")),
        "is_irregular": bool(kwargs.get("is_irregular", False)),
        "alternate_spellings": alts,
        "example": example,
        "examples": examples,
        "related_word_ids": related,
        "source_id": kwargs["source_id"],
        "verification_status": "verified",
        "confidence": 1.0,
        "verified": True,
        "is_synthetic": False,
        "schema_version": 2,
    }


def build_english_records(by_lang_norm, by_lang_roman):
    recs = []
    seq = 101

    def next_id():
        nonlocal seq
        mid = f"MRP-EN-{seq:04d}"
        seq += 1
        return mid

    # 1. Verbs (4 forms per lemma: 3sg_present, past, past_participle, present_participle)
    for (lemma, root, is_irreg, f3sg, past, pp, ing, infl_type,
         r3sg, rpast, rpp, ring, ex) in en.EN_VERB_PARADIGMS:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "en", lemma)
        rel = [w for w in (resolve_word_id(by_lang_norm, by_lang_roman, "en", root),) if w and w != wid]
        # 3sg present
        sfx_3sg = "-es" if f3sg.endswith("es") and not lemma.endswith("e") else "-s"
        recs.append(make_record(
            morph_id=next_id(), base_word_id=wid, language="en", script="Latin",
            morph_type="conjugation", morpheme=sfx_3sg, root_word=root, lemma=lemma,
            stem=lemma, base_form=lemma, inflected_form=f3sg, pos="verb",
            morph_category="3sg_present",
            inflection_type="irregular" if f3sg in ("is", "has", "does") else "regular",
            suffix=sfx_3sg, grammatical_features="pos=verb;tense=present;person=3;number=sg",
            transformation_rule=r3sg, is_irregular=f3sg in ("is", "has", "does"),
            example=ex, related_word_ids=rel, source_id="SRC-MORPH-EN-01"
        ))
        # past
        recs.append(make_record(
            morph_id=next_id(), base_word_id=wid, language="en", script="Latin",
            morph_type="conjugation",
            morpheme=infl_type if is_irreg else "-ed",
            root_word=root, lemma=lemma, stem=lemma, base_form=lemma, inflected_form=past,
            pos="verb", morph_category="past_tense", inflection_type=infl_type,
            suffix="" if is_irreg else "-ed",
            grammatical_features="pos=verb;tense=past",
            transformation_rule=rpast, is_irregular=is_irreg,
            example=ex, related_word_ids=rel, source_id="SRC-MORPH-EN-01"
        ))
        # past participle
        recs.append(make_record(
            morph_id=next_id(), base_word_id=wid, language="en", script="Latin",
            morph_type="conjugation",
            morpheme="past_participle" if is_irreg else "-ed",
            root_word=root, lemma=lemma, stem=lemma, base_form=lemma, inflected_form=pp,
            pos="verb", morph_category="past_participle", inflection_type=infl_type,
            suffix="-en" if pp.endswith("en") and is_irreg else ("" if is_irreg else "-ed"),
            grammatical_features="pos=verb;participle=past",
            transformation_rule=rpp, is_irregular=is_irreg,
            example=ex, related_word_ids=rel, source_id="SRC-MORPH-EN-01"
        ))
        # present participle / gerund
        recs.append(make_record(
            morph_id=next_id(), base_word_id=wid, language="en", script="Latin",
            morph_type="inflection", morpheme="-ing",
            root_word=root, lemma=lemma, stem=lemma, base_form=lemma, inflected_form=ing,
            pos="verb", morph_category="present_participle", inflection_type="regular",
            suffix="-ing", grammatical_features="pos=verb;aspect=progressive;gerund=true",
            transformation_rule=ring, is_irregular=False,
            example=ex, related_word_ids=rel, source_id="SRC-MORPH-EN-01"
        ))

    # 2. Noun plurals
    for (lemma, root, plural, is_irreg, infl_type, suffix, rule, ex) in en.EN_NOUN_PLURALS:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "en", lemma)
        recs.append(make_record(
            morph_id=next_id(), base_word_id=wid, language="en", script="Latin",
            morph_type="inflection", morpheme=suffix if suffix else infl_type,
            root_word=root, lemma=lemma, stem=root, base_form=lemma, inflected_form=plural,
            pos="noun", morph_category="plural", inflection_type=infl_type,
            suffix=suffix, grammatical_features="pos=noun;number=plural",
            transformation_rule=rule, is_irregular=is_irreg,
            example=ex, source_id="SRC-MORPH-EN-01"
        ))

    # 3. Comparatives & Superlatives
    for (lemma, root, comp, sup, is_irreg, infl_type, rcomp, rsup, ex) in en.EN_COMPARATIVES:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "en", lemma)
        recs.append(make_record(
            morph_id=next_id(), base_word_id=wid, language="en", script="Latin",
            morph_type="inflection", morpheme=infl_type if is_irreg else "-er",
            root_word=root, lemma=lemma, stem=root, base_form=lemma, inflected_form=comp,
            pos="adjective", morph_category="comparative", inflection_type=infl_type,
            suffix="" if is_irreg else "-er",
            grammatical_features="pos=adjective;degree=comparative",
            transformation_rule=rcomp, is_irregular=is_irreg,
            example=ex, source_id="SRC-MORPH-EN-01"
        ))
        recs.append(make_record(
            morph_id=next_id(), base_word_id=wid, language="en", script="Latin",
            morph_type="inflection", morpheme=infl_type if is_irreg else "-est",
            root_word=root, lemma=lemma, stem=root, base_form=lemma, inflected_form=sup,
            pos="adjective", morph_category="superlative", inflection_type=infl_type,
            suffix="" if is_irreg else "-est",
            grammatical_features="pos=adjective;degree=superlative",
            transformation_rule=rsup, is_irregular=is_irreg,
            example=ex, source_id="SRC-MORPH-EN-01"
        ))

    # 4. Prefixes
    for (prefix, lemma, root, trans, pos_in, pos_out, feat, rule, ex) in en.EN_PREFIXES:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "en", lemma)
        twid = resolve_word_id(by_lang_norm, by_lang_roman, "en", trans)
        rel = [w for w in (twid,) if w and w != wid]
        recs.append(make_record(
            morph_id=next_id(), base_word_id=wid, language="en", script="Latin",
            morph_type="prefix", morpheme=prefix, root_word=root, lemma=lemma,
            stem=lemma, base_form=lemma, inflected_form=trans,
            pos=pos_out, morph_category="prefix_derivation",
            inflection_type="affixal", prefix=prefix,
            derivation_info=f"{pos_in}->{pos_out}",
            grammatical_features=f"pos={pos_out};{feat}",
            transformation_rule=rule, is_irregular=False,
            example=ex, related_word_ids=rel, source_id="SRC-MORPH-EN-01"
        ))

    # 5. Derivations / Suffixes
    for (mtype, morpheme, lemma, root, stem, derived, pos_in, pos_out,
         deriv_info, feat, rule, ex) in en.EN_DERIVATIONS:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "en", lemma)
        twid = resolve_word_id(by_lang_norm, by_lang_roman, "en", derived)
        rel = [w for w in (twid,) if w and w != wid]
        recs.append(make_record(
            morph_id=next_id(), base_word_id=wid, language="en", script="Latin",
            morph_type=mtype, morpheme=morpheme, root_word=root, lemma=lemma,
            stem=stem, base_form=lemma, inflected_form=derived,
            pos=pos_out, morph_category="suffix_derivation",
            inflection_type="affixal", suffix=morpheme,
            derivation_info=deriv_info,
            grammatical_features=f"pos={pos_out};{feat}",
            transformation_rule=rule, is_irregular=False,
            example=ex, related_word_ids=rel, source_id="SRC-MORPH-EN-01"
        ))

    # 6. Compounds
    for (morpheme, base_form, compound, pos, feat, rule, ex) in en.EN_COMPOUNDS:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "en", compound)
        parts = [p.strip() for p in base_form.split("+")]
        rel = [w for p in parts for w in (resolve_word_id(by_lang_norm, by_lang_roman, "en", p),) if w]
        recs.append(make_record(
            morph_id=next_id(), base_word_id=wid, language="en", script="Latin",
            morph_type="compound", morpheme=morpheme, root_word=parts[0] if parts else compound,
            lemma=compound, stem=compound, base_form=base_form, inflected_form=compound,
            pos=pos, morph_category="compound_word",
            inflection_type="affixal", derivation_info=rule,
            grammatical_features=f"pos={pos};{feat}",
            transformation_rule=rule, is_irregular=False,
            example=ex, related_word_ids=rel, source_id="SRC-MORPH-EN-01"
        ))

    return recs


VERB_CAT_META = {
    "hab_m_sg": ("habitual_masc_sg", "regular", "-ता", "pos=verb;aspect=habitual;gender=masc;number=sg", "dhatu+ता"),
    "hab_f": ("habitual_fem", "regular", "-ती", "pos=verb;aspect=habitual;gender=fem", "dhatu+ती"),
    "hab_m_pl": ("habitual_masc_pl", "regular", "-ते", "pos=verb;aspect=habitual;gender=masc;number=pl", "dhatu+ते"),
    "perf_m_sg": ("perfective_masc_sg", "irregular", "-आ/-या", "pos=verb;aspect=perfective;tense=past;gender=masc;number=sg", "perfective_masc_sg"),
    "perf_f_sg": ("perfective_fem_sg", "irregular", "-ई", "pos=verb;aspect=perfective;tense=past;gender=fem;number=sg", "perfective_fem_sg"),
    "perf_m_pl": ("perfective_masc_pl", "irregular", "-ए/-ये", "pos=verb;aspect=perfective;tense=past;gender=masc;number=pl", "perfective_masc_pl"),
    "fut_1sg": ("future_1sg_masc", "regular", "-ऊँगा", "pos=verb;tense=future;person=1;number=sg;gender=masc", "dhatu+ऊँगा"),
    "fut_3sg": ("future_3sg_masc", "regular", "-एगा", "pos=verb;tense=future;person=3;number=sg;gender=masc", "dhatu+एगा"),
    "fut_pl": ("future_pl", "regular", "-एंगे", "pos=verb;tense=future;number=pl", "dhatu+एंगे"),
    "imp_fam": ("imperative_familiar", "regular", "-ओ", "pos=verb;mood=imperative;honorific=familiar", "dhatu+ओ"),
    "imp_pol": ("imperative_polite", "irregular", "-इए/-जिए", "pos=verb;mood=imperative;honorific=polite", "dhatu+इए/जिए"),
    "conj_part": ("conjunctive_participle", "regular", "-कर/-के", "pos=verb;form=conjunctive_participle", "dhatu+कर"),
    "caus1": ("causative_first", "affixal", "-आना/-लाना", "pos=verb;voice=causative", "causative_derivation"),
}

HG_VERB_CAT_META = {
    "hab_m_sg": ("habitual_masc_sg", "regular", "-ta", "pos=verb;aspect=habitual;gender=masc;number=sg", "dhatu+ta"),
    "hab_f": ("habitual_fem", "regular", "-ti", "pos=verb;aspect=habitual;gender=fem", "dhatu+ti"),
    "hab_m_pl": ("habitual_masc_pl", "regular", "-te", "pos=verb;aspect=habitual;gender=masc;number=pl", "dhatu+te"),
    "perf_m_sg": ("perfective_masc_sg", "irregular", "-a/-ya", "pos=verb;aspect=perfective;tense=past;gender=masc;number=sg", "perfective_masc_sg"),
    "perf_f_sg": ("perfective_fem_sg", "irregular", "-i", "pos=verb;aspect=perfective;tense=past;gender=fem;number=sg", "perfective_fem_sg"),
    "perf_m_pl": ("perfective_masc_pl", "irregular", "-e/-ye", "pos=verb;aspect=perfective;tense=past;gender=masc;number=pl", "perfective_masc_pl"),
    "fut_1sg": ("future_1sg_masc", "regular", "-unga", "pos=verb;tense=future;person=1;number=sg;gender=masc", "dhatu+unga"),
    "fut_3sg": ("future_3sg_masc", "regular", "-ega", "pos=verb;tense=future;person=3;number=sg;gender=masc", "dhatu+ega"),
    "fut_pl": ("future_pl", "regular", "-enge", "pos=verb;tense=future;number=pl", "dhatu+enge"),
    "imp_fam": ("imperative_familiar", "regular", "-o", "pos=verb;mood=imperative;honorific=familiar", "dhatu+o"),
    "imp_pol": ("imperative_polite", "irregular", "-iye/-jiye", "pos=verb;mood=imperative;honorific=polite", "dhatu+iye/jiye"),
    "conj_part": ("conjunctive_participle", "regular", "-kar/-ke", "pos=verb;form=conjunctive_participle", "dhatu+kar"),
    "caus1": ("causative_first", "affixal", "-ana/-lana", "pos=verb;voice=causative", "causative_derivation"),
}


def build_hindi_records(by_lang_norm, by_lang_roman):
    recs = []
    seq = 101

    def next_id():
        nonlocal seq
        mid = f"MRP-HI-{seq:04d}"
        seq += 1
        return mid

    # 1. Noun declensions & gender
    for (lemma, roman_lemma, gender, forms) in hi.HI_NOUN_DECLENSIONS:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "hi", lemma, roman_lemma)
        hg_wid = resolve_word_id(by_lang_norm, by_lang_roman, "hinglish", roman_lemma)
        rel = [w for w in (hg_wid,) if w]
        for (mtype, mcat, morpheme, suffix, inflected, roman_inf, feat, is_irreg, infl_type, rule, ex) in forms:
            recs.append(make_record(
                morph_id=next_id(), base_word_id=wid, language="hi", script="Devanagari",
                morph_type=mtype, morpheme=morpheme, root_word=lemma, lemma=lemma,
                stem=lemma, base_form=lemma, inflected_form=inflected,
                romanized_form=roman_inf, pos="noun", morph_category=mcat,
                inflection_type=infl_type, suffix=suffix,
                grammatical_features=feat, transformation_rule=rule,
                is_irregular=is_irreg, example=ex, related_word_ids=rel,
                source_id="SRC-MORPH-HI-01"
            ))

    # 2. Verb paradigms
    for (lemma, root, roman_lemma, is_irreg_perf, base_infl, forms_dict) in hi.HI_VERB_PARADIGMS:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "hi", lemma, roman_lemma)
        hg_wid = resolve_word_id(by_lang_norm, by_lang_roman, "hinglish", roman_lemma)
        rel = [w for w in (hg_wid,) if w]
        for key, (inflected, roman_inf, ex) in forms_dict.items():
            mcat, _, sfx, feat, rule_hint = VERB_CAT_META[key]
            is_perf = key.startswith("perf_")
            is_imp_pol_irreg = (key == "imp_pol" and lemma in ("करना", "देना", "लेना", "पीना"))
            is_irreg = (is_irreg_perf and is_perf) or is_imp_pol_irreg
            infl_type = base_infl if is_irreg else ("affixal" if key in ("caus1", "conj_part") else "regular")
            mtype = "word_formation" if key == "caus1" else "conjugation"
            recs.append(make_record(
                morph_id=next_id(), base_word_id=wid, language="hi", script="Devanagari",
                morph_type=mtype, morpheme=sfx, root_word=root, lemma=lemma,
                stem=root, base_form=lemma, inflected_form=inflected,
                romanized_form=roman_inf, pos="verb", morph_category=mcat,
                inflection_type=infl_type, suffix=sfx,
                derivation_info="verb->causative" if key == "caus1" else "",
                grammatical_features=feat,
                transformation_rule=f"{rule_hint}({lemma}->{inflected})",
                is_irregular=is_irreg, example=ex, related_word_ids=rel,
                source_id="SRC-MORPH-HI-01"
            ))

    # 3. Adjectives
    for (lemma, roman, fem, masc_pl_obl, ab_noun, ab_roman, rule_ab, ex) in hi.HI_ADJECTIVES:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "hi", lemma, roman)
        hg_wid = resolve_word_id(by_lang_norm, by_lang_roman, "hinglish", roman)
        rel = [w for w in (hg_wid,) if w]
        if fem:
            recs.append(make_record(
                morph_id=next_id(), base_word_id=wid, language="hi", script="Devanagari",
                morph_type="inflection", morpheme="-ई", root_word=lemma, lemma=lemma,
                stem=lemma, base_form=lemma, inflected_form=fem,
                romanized_form=roman[:-1] + "i" if roman.endswith("a") else roman,
                pos="adjective", morph_category="gender_feminine",
                inflection_type="stem_change", suffix="-ई",
                grammatical_features="pos=adjective;gender=fem",
                transformation_rule="आ-ending_adj_fem: आ->ई", is_irregular=False,
                example=ex, related_word_ids=rel, source_id="SRC-MORPH-HI-01"
            ))
        if masc_pl_obl:
            recs.append(make_record(
                morph_id=next_id(), base_word_id=wid, language="hi", script="Devanagari",
                morph_type="inflection", morpheme="-ए", root_word=lemma, lemma=lemma,
                stem=lemma, base_form=lemma, inflected_form=masc_pl_obl,
                romanized_form=roman[:-1] + "e" if roman.endswith("a") else roman,
                pos="adjective", morph_category="masc_pl_or_oblique",
                inflection_type="stem_change", suffix="-ए",
                grammatical_features="pos=adjective;gender=masc;number=plural_or_oblique",
                transformation_rule="आ-ending_adj_masc_pl_obl: आ->ए", is_irregular=False,
                example=ex, related_word_ids=rel, source_id="SRC-MORPH-HI-01"
            ))
        if ab_noun:
            recs.append(make_record(
                morph_id=next_id(), base_word_id=wid, language="hi", script="Devanagari",
                morph_type="derivation", morpheme="abstract_noun_suffix",
                root_word=lemma, lemma=lemma, stem=lemma, base_form=lemma,
                inflected_form=ab_noun, romanized_form=ab_roman,
                pos="noun", morph_category="abstract_noun_derivation",
                inflection_type="affixal", derivation_info="adj->abstract_noun",
                grammatical_features="pos=noun;category=abstract",
                transformation_rule=rule_ab, is_irregular=False,
                example=ex, related_word_ids=rel, source_id="SRC-MORPH-HI-01"
            ))

    # 4. Affixes (Prefixes & Suffixes)
    for (mtype, morpheme, p_or_s, lemma, root, inflected, roman,
         pos_in, pos_out, feat, deriv_info, rule, ex) in hi.HI_AFFIXES:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "hi", lemma)
        recs.append(make_record(
            morph_id=next_id(), base_word_id=wid, language="hi", script="Devanagari",
            morph_type=mtype, morpheme=morpheme, root_word=root, lemma=lemma,
            stem=root, base_form=lemma, inflected_form=inflected, romanized_form=roman,
            pos=pos_out, morph_category=f"{mtype}_formation", inflection_type="affixal",
            prefix=p_or_s if mtype == "prefix" else "",
            suffix=p_or_s if mtype == "suffix" else "",
            derivation_info=deriv_info,
            grammatical_features=f"pos={pos_out};{feat}",
            transformation_rule=rule, is_irregular=False,
            example=ex, source_id="SRC-MORPH-HI-01"
        ))

    # 5. Pronouns
    for (lemma, roman, inflected, roman_inf, mcat, feat, rule, ex) in hi.HI_PRONOUNS:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "hi", lemma, roman)
        hg_wid = resolve_word_id(by_lang_norm, by_lang_roman, "hinglish", roman)
        rel = [w for w in (hg_wid,) if w]
        recs.append(make_record(
            morph_id=next_id(), base_word_id=wid, language="hi", script="Devanagari",
            morph_type="declension", morpheme="pronoun_case", root_word=lemma,
            lemma=lemma, stem=lemma, base_form=lemma, inflected_form=inflected,
            romanized_form=roman_inf, pos="pronoun", morph_category=mcat,
            inflection_type="irregular", grammatical_features=feat,
            transformation_rule=rule, is_irregular=True,
            example=ex, related_word_ids=rel, source_id="SRC-MORPH-HI-01"
        ))

    return recs


def build_hinglish_records(by_lang_norm, by_lang_roman):
    recs = []
    seq = 101

    def next_id():
        nonlocal seq
        mid = f"MRP-HG-{seq:04d}"
        seq += 1
        return mid

    # 1. Noun declensions & gender
    for (lemma, native_dev, gender, lemma_alts, forms) in hg.HG_NOUN_DECLENSIONS:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "hinglish", lemma, lemma)
        hi_wid = resolve_word_id(by_lang_norm, by_lang_roman, "hi", native_dev, lemma)
        rel = [w for w in (hi_wid,) if w]
        for (mtype, mcat, morpheme, suffix, inflected, alts, feat, is_irreg, infl_type, rule, ex) in forms:
            recs.append(make_record(
                morph_id=next_id(), base_word_id=wid, language="hinglish", script="Latin",
                morph_type=mtype, morpheme=morpheme, root_word=lemma, lemma=lemma,
                stem=lemma, base_form=lemma, inflected_form=inflected,
                romanized_form=inflected, pos="noun", morph_category=mcat,
                inflection_type=infl_type, suffix=suffix,
                grammatical_features=feat, transformation_rule=rule,
                is_irregular=is_irreg, alternate_spellings=alts,
                example=ex, related_word_ids=rel, source_id="SRC-MORPH-HG-01"
            ))

    # 2. Verb paradigms
    for (lemma, native_lemma, root, native_root, lemma_alts, is_irreg_perf, base_infl, forms_dict) in hg.HG_VERB_PARADIGMS:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "hinglish", lemma, lemma)
        hi_wid = resolve_word_id(by_lang_norm, by_lang_roman, "hi", native_lemma, lemma)
        rel = [w for w in (hi_wid,) if w]
        for key, (inflected, alts, ex) in forms_dict.items():
            mcat, _, sfx, feat, rule_hint = HG_VERB_CAT_META[key]
            is_perf = key.startswith("perf_")
            is_imp_pol_irreg = (key == "imp_pol" and lemma in ("karna", "dena", "lena", "peena"))
            is_irreg = (is_irreg_perf and is_perf) or is_imp_pol_irreg
            infl_type = base_infl if is_irreg else ("affixal" if key in ("caus1", "conj_part") else "regular")
            mtype = "word_formation" if key == "caus1" else "conjugation"
            recs.append(make_record(
                morph_id=next_id(), base_word_id=wid, language="hinglish", script="Latin",
                morph_type=mtype, morpheme=sfx, root_word=root, lemma=lemma,
                stem=root, base_form=lemma, inflected_form=inflected,
                romanized_form=inflected, pos="verb", morph_category=mcat,
                inflection_type=infl_type, suffix=sfx,
                derivation_info="verb->causative" if key == "caus1" else "",
                grammatical_features=feat,
                transformation_rule=f"{rule_hint}({lemma}->{inflected})",
                is_irregular=is_irreg, alternate_spellings=alts,
                example=ex, related_word_ids=rel, source_id="SRC-MORPH-HG-01"
            ))

    # 3. Adjectives (grouped with spelling variants via alternate_spellings)
    for (lemma, native_dev, lemma_alts, fem, fem_alts, pl_obl, pl_alts, ab_noun, ab_alts, ex) in hg.HG_ADJECTIVES:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "hinglish", lemma, lemma)
        hi_wid = resolve_word_id(by_lang_norm, by_lang_roman, "hi", native_dev, lemma)
        rel = [w for w in (hi_wid,) if w]
        # Positive form record carrying spelling variations cleanly
        if lemma_alts:
            recs.append(make_record(
                morph_id=next_id(), base_word_id=wid, language="hinglish", script="Latin",
                morph_type="inflection", morpheme="positive_base", root_word=lemma,
                lemma=lemma, stem=lemma, base_form=lemma, inflected_form=lemma,
                romanized_form=lemma, pos="adjective", morph_category="positive_form",
                inflection_type="regular",
                grammatical_features="pos=adjective;gender=masc;number=sg;degree=positive",
                transformation_rule="base_citation_with_orthographic_variants",
                is_irregular=False, alternate_spellings=lemma_alts,
                example=ex, related_word_ids=rel, source_id="SRC-MORPH-HG-01"
            ))
        if fem:
            recs.append(make_record(
                morph_id=next_id(), base_word_id=wid, language="hinglish", script="Latin",
                morph_type="inflection", morpheme="-i", root_word=lemma,
                lemma=lemma, stem=lemma, base_form=lemma, inflected_form=fem,
                romanized_form=fem, pos="adjective", morph_category="gender_feminine",
                inflection_type="stem_change", suffix="-i",
                grammatical_features="pos=adjective;gender=fem",
                transformation_rule="a_ending_adj_fem: a->i", is_irregular=False,
                alternate_spellings=fem_alts, example=ex, related_word_ids=rel,
                source_id="SRC-MORPH-HG-01"
            ))
        if pl_obl:
            recs.append(make_record(
                morph_id=next_id(), base_word_id=wid, language="hinglish", script="Latin",
                morph_type="inflection", morpheme="-e", root_word=lemma,
                lemma=lemma, stem=lemma, base_form=lemma, inflected_form=pl_obl,
                romanized_form=pl_obl, pos="adjective", morph_category="masc_pl_or_oblique",
                inflection_type="stem_change", suffix="-e",
                grammatical_features="pos=adjective;gender=masc;number=plural_or_oblique",
                transformation_rule="a_ending_adj_masc_pl_obl: a->e", is_irregular=False,
                alternate_spellings=pl_alts, example=ex, related_word_ids=rel,
                source_id="SRC-MORPH-HG-01"
            ))
        if ab_noun:
            recs.append(make_record(
                morph_id=next_id(), base_word_id=wid, language="hinglish", script="Latin",
                morph_type="derivation", morpheme="-i/-ai", root_word=lemma,
                lemma=lemma, stem=lemma, base_form=lemma, inflected_form=ab_noun,
                romanized_form=ab_noun, pos="noun", morph_category="abstract_noun_derivation",
                inflection_type="affixal", derivation_info="adj->abstract_noun",
                grammatical_features="pos=noun;category=abstract",
                transformation_rule="adj_abstract_noun", is_irregular=False,
                alternate_spellings=ab_alts, example=ex, related_word_ids=rel,
                source_id="SRC-MORPH-HG-01"
            ))

    # 4. Pronouns
    for (lemma, native_dev, lemma_alts, inflected, inf_alts, mcat, feat, rule, ex) in hg.HG_PRONOUNS:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "hinglish", lemma, lemma)
        hi_wid = resolve_word_id(by_lang_norm, by_lang_roman, "hi", native_dev, lemma)
        rel = [w for w in (hi_wid,) if w]
        recs.append(make_record(
            morph_id=next_id(), base_word_id=wid, language="hinglish", script="Latin",
            morph_type="declension", morpheme="pronoun_case", root_word=lemma,
            lemma=lemma, stem=lemma, base_form=lemma, inflected_form=inflected,
            romanized_form=inflected, pos="pronoun", morph_category=mcat,
            inflection_type="irregular", grammatical_features=feat,
            transformation_rule=rule, is_irregular=True,
            alternate_spellings=inf_alts, example=ex, related_word_ids=rel,
            source_id="SRC-MORPH-HG-01"
        ))

    # 5. Affixes
    for (mtype, morpheme, p_or_s, lemma, root, inflected, alts,
         pos_in, pos_out, feat, deriv_info, rule, ex) in hg.HG_AFFIXES:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "hinglish", lemma)
        recs.append(make_record(
            morph_id=next_id(), base_word_id=wid, language="hinglish", script="Latin",
            morph_type=mtype, morpheme=morpheme, root_word=root, lemma=lemma,
            stem=root, base_form=lemma, inflected_form=inflected, romanized_form=inflected,
            pos=pos_out, morph_category=f"{mtype}_formation", inflection_type="affixal",
            prefix=p_or_s if mtype == "prefix" else "",
            suffix=p_or_s if mtype == "suffix" else "",
            derivation_info=deriv_info,
            grammatical_features=f"pos={pos_out};{feat}",
            transformation_rule=rule, is_irregular=False,
            alternate_spellings=alts, example=ex, source_id="SRC-MORPH-HG-01"
        ))

    # 6. Code-switched EN+HI conjunct verbs & EN+HI nouns
    karna_wid = resolve_word_id(by_lang_norm, by_lang_roman, "hinglish", "karna", "karna")
    for (en_v, ex_base, ex_kiya, ex_karega, ex_karo) in hg.HG_CODE_SWITCHED_VERBS:
        en_wid = resolve_word_id(by_lang_norm, by_lang_roman, "en", en_v)
        rel = [w for w in (en_wid, karna_wid) if w]
        base_phrase = f"{en_v} + karna"
        # Skip base "save + karna" if baseline MRP-HG-001 already covers ("hinglish", "word_formation", "save + करना", "save karna")
        recs.append(make_record(
            morph_id=next_id(), base_word_id=en_wid, language="hinglish", script="Mixed",
            morph_type="word_formation", morpheme="EN_verb + HI_light_verb",
            root_word=en_v, lemma=f"{en_v} karna", stem=en_v,
            base_form=base_phrase, inflected_form=f"{en_v} karna",
            romanized_form=f"{en_v} karna", pos="verb",
            morph_category="code_switched_conjunct_infinitive",
            inflection_type="code_switched",
            derivation_info="EN_verb+karna->conjunct_verb",
            grammatical_features="pos=verb;code_switched=true;form=infinitive",
            transformation_rule=f"EN({en_v}) + करना -> {en_v} karna",
            is_irregular=False, example=ex_base, related_word_ids=rel,
            source_id="SRC-MORPH-HG-01"
        ))
        recs.append(make_record(
            morph_id=next_id(), base_word_id=en_wid, language="hinglish", script="Mixed",
            morph_type="conjugation", morpheme="kiya",
            root_word=en_v, lemma=f"{en_v} karna", stem=en_v,
            base_form=f"{en_v} karna", inflected_form=f"{en_v} kiya",
            romanized_form=f"{en_v} kiya", pos="verb",
            morph_category="code_switched_perfective_past",
            inflection_type="code_switched",
            grammatical_features="pos=verb;code_switched=true;aspect=perfective;tense=past",
            transformation_rule=f"{en_v} + kiya (irregular perfective light verb)",
            is_irregular=True, example=ex_kiya, related_word_ids=rel,
            source_id="SRC-MORPH-HG-01"
        ))
        recs.append(make_record(
            morph_id=next_id(), base_word_id=en_wid, language="hinglish", script="Mixed",
            morph_type="conjugation", morpheme="karega",
            root_word=en_v, lemma=f"{en_v} karna", stem=en_v,
            base_form=f"{en_v} karna", inflected_form=f"{en_v} karega",
            romanized_form=f"{en_v} karega", pos="verb",
            morph_category="code_switched_future",
            inflection_type="code_switched",
            grammatical_features="pos=verb;code_switched=true;tense=future;person=3",
            transformation_rule=f"{en_v} + karega",
            is_irregular=False, example=ex_karega, related_word_ids=rel,
            source_id="SRC-MORPH-HG-01"
        ))
        recs.append(make_record(
            morph_id=next_id(), base_word_id=en_wid, language="hinglish", script="Mixed",
            morph_type="conjugation", morpheme="karo",
            root_word=en_v, lemma=f"{en_v} karna", stem=en_v,
            base_form=f"{en_v} karna", inflected_form=f"{en_v} karo",
            romanized_form=f"{en_v} karo", pos="verb",
            morph_category="code_switched_imperative",
            inflection_type="code_switched",
            grammatical_features="pos=verb;code_switched=true;mood=imperative",
            transformation_rule=f"{en_v} + karo",
            is_irregular=False, example=ex_karo, related_word_ids=rel,
            source_id="SRC-MORPH-HG-01"
        ))

    for (en_n, pl_n, ex) in hg.HG_CODE_SWITCHED_PLURALS:
        wid = resolve_word_id(by_lang_norm, by_lang_roman, "en", en_n)
        recs.append(make_record(
            morph_id=next_id(), base_word_id=wid, language="hinglish", script="Mixed",
            morph_type="inflection", morpheme="-s",
            root_word=en_n, lemma=en_n, stem=en_n,
            base_form=en_n, inflected_form=pl_n, romanized_form=pl_n,
            pos="noun", morph_category="code_switched_plural",
            inflection_type="code_switched", suffix="-s",
            grammatical_features="pos=noun;number=plural;code_switched=true",
            transformation_rule=f"code_switched_noun_plural: {en_n}+s",
            is_irregular=False, example=ex, source_id="SRC-MORPH-HG-01"
        ))

    return recs


def write_jsonl(path: pathlib.Path, records):
    lines = [json.dumps(r, ensure_ascii=False) for r in records]
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main():
    MORPH_DIR.mkdir(parents=True, exist_ok=True)
    by_lang_norm, by_lang_roman, _ = load_vocab_maps()
    baseline_ids, baseline_keys = load_baseline_keys()

    en_recs = build_english_records(by_lang_norm, by_lang_roman)
    hi_recs = build_hindi_records(by_lang_norm, by_lang_roman)
    hg_recs = build_hinglish_records(by_lang_norm, by_lang_roman)

    all_recs = en_recs + hi_recs + hg_recs
    seen_ids = set(baseline_ids)
    seen_keys = set(baseline_keys)
    dedup_en, dedup_hi, dedup_hg = [], [], []
    linked_count = 0
    alt_spellings_count = 0
    irregular_count = 0

    for bucket, out_list in ((en_recs, dedup_en), (hi_recs, dedup_hi), (hg_recs, dedup_hg)):
        for r in bucket:
            key = (
                r["language"].lower(),
                r["morph_type"].lower(),
                nfc(r["base_form"]).lower(),
                nfc(r["transformed_form"]).lower(),
                r["grammatical_features"].lower(),
            )
            if r["morph_id"] in seen_ids:
                raise ValueError(f"Duplicate morph_id: {r['morph_id']}")
            if key in seen_keys:
                raise ValueError(f"Duplicate semantic key: {key}")
            seen_ids.add(r["morph_id"])
            seen_keys.add(key)
            if r["base_word_id"]:
                linked_count += 1
            alt_spellings_count += len(r["alternate_spellings"])
            if r["is_irregular"]:
                irregular_count += 1
            out_list.append(r)

    write_jsonl(MORPH_DIR / "english_morphology.jsonl", dedup_en)
    write_jsonl(MORPH_DIR / "hindi_morphology.jsonl", dedup_hi)
    write_jsonl(MORPH_DIR / "hinglish_morphology.jsonl", dedup_hg)

    schema = {
        "schema_name": "FRIDAY_Morphology_Record_Schema",
        "schema_version": 2,
        "hbin_block_type": "0x1301 (MorphemeEntry)",
        "hbin_lookup_block_type": "0x1304 (MorphLookupEntry)",
        "backward_compatible_with_v1": True,
        "supported_languages": ["en", "hi", "hinglish"],
        "supported_morph_types": [
            "root", "prefix", "suffix", "inflection", "derivation",
            "compound", "word_formation", "conjugation", "declension"
        ],
        "fields": {
            "morph_id": "string (unique stable ID, e.g. MRP-EN-0101)",
            "base_word_id": "string (optional FK to LexicalRecord::word_id)",
            "language": "string (en | hi | hinglish)",
            "script": "string (Latin | Devanagari | Mixed)",
            "morph_type": "string",
            "morpheme": "string",
            "root_word": "string",
            "lemma": "string",
            "stem": "string",
            "base_form": "string",
            "transformed_form": "string",
            "inflected_form": "string",
            "normalized_form": "string",
            "romanized_form": "string",
            "pos": "string",
            "morph_category": "string",
            "inflection_type": "string (regular | irregular | suppletive | stem_change | affixal | invariant | code_switched)",
            "prefix": "string",
            "suffix": "string",
            "derivation_info": "string",
            "grammatical_features": "string",
            "transformation_rule": "string",
            "is_irregular": "boolean",
            "alternate_spellings": "string[]",
            "example": "string",
            "examples": "string[]",
            "related_word_ids": "string[]",
            "source_id": "string (provenance FK)",
            "verification_status": "string",
            "confidence": "float [0.0, 1.0]",
            "verified": "boolean",
            "is_synthetic": "boolean",
            "schema_version": "uint16 (1 or 2)"
        }
    }
    (MORPH_DIR / "morphology_schema.json").write_text(
        json.dumps(schema, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )

    manifest = {
        "expansion_phase": "P2_Morphology_Database_Expansion_v1",
        "schema_version": 2,
        "baseline_records_preserved": len(baseline_ids),
        "expanded_records": {
            "en": len(dedup_en),
            "hi": len(dedup_hi),
            "hinglish": len(dedup_hg),
            "total_expanded": len(dedup_en) + len(dedup_hi) + len(dedup_hg),
            "total_with_baseline": len(baseline_ids) + len(dedup_en) + len(dedup_hi) + len(dedup_hg),
        },
        "linked_to_vocabulary_count": linked_count,
        "alternate_spellings_total": alt_spellings_count,
        "irregular_records_count": irregular_count,
        "source_files": [
            "DATABASE/SOURCE_DATA/vocabulary/morphology_rules.jsonl",
            "DATABASE/SOURCE_DATA/morphology/english_morphology.jsonl",
            "DATABASE/SOURCE_DATA/morphology/hindi_morphology.jsonl",
            "DATABASE/SOURCE_DATA/morphology/hinglish_morphology.jsonl"
        ]
    }
    (MORPH_DIR / "morphology_manifest.json").write_text(
        json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )

    print(
        f"Generated Morphology Datasets: "
        f"en={len(dedup_en)}, hi={len(dedup_hi)}, hg={len(dedup_hg)}, "
        f"total_expanded={len(dedup_en)+len(dedup_hi)+len(dedup_hg)}, "
        f"total_with_baseline={len(baseline_ids)+len(dedup_en)+len(dedup_hi)+len(dedup_hg)}, "
        f"vocab_linked={linked_count}, alt_spellings={alt_spellings_count}, irregular={irregular_count}"
    )


if __name__ == "__main__":
    main()
