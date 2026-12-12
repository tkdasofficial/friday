#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Generate FRIDAY Grammar Database Expansion v1 source JSONL files, schema, and manifest."""

import json
import pathlib
import re
import sys
import unicodedata

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

import grammar_data_en as gd_en
import grammar_data_hi as gd_hi
import grammar_data_hg as gd_hg
import grammar_data_patterns as gd_pat

GRAM_DIR = ROOT / "DATABASE" / "SOURCE_DATA" / "grammar"
VOCAB_DIR = ROOT / "DATABASE" / "SOURCE_DATA" / "vocabulary"
MORPH_DIR = ROOT / "DATABASE" / "SOURCE_DATA" / "morphology"
DLG_DIR = ROOT / "DATABASE" / "SOURCE_DATA" / "dialogue"
PROV_PATH = ROOT / "DATABASE" / "SOURCE_DATA" / "source_manifest" / "provenance.jsonl"

CANONICAL_CATEGORIES = {
    "parts_of_speech",
    "nouns",
    "pronouns",
    "verbs",
    "adjectives",
    "adverbs",
    "prepositions",
    "postpositions",
    "conjunctions",
    "determiners",
    "auxiliaries",
    "tenses",
    "aspects",
    "moods",
    "grammatical_agreement",
    "sentence_structure",
    "punctuation",
    "grammar_exceptions",
}


def nfc(s: str) -> str:
    return re.sub(r"\s+", " ", unicodedata.normalize("NFC", s or "")).strip()


def load_provenance() -> set[str]:
    valid = set()
    for line in PROV_PATH.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line:
            continue
        rec = json.loads(line)
        if rec.get("source_id") and rec.get("license"):
            valid.add(rec["source_id"])
    return valid


def load_vocab_maps():
    by_lang_form: dict[tuple[str, str], str] = {}
    any_form: dict[str, str] = {}
    valid_ids: set[str] = set()

    def register(wid: str, lang: str, forms: list[str]):
        if not wid or not lang:
            return
        valid_ids.add(wid)
        l_low = lang.lower()
        for f in forms:
            nf = nfc(f).lower()
            if nf:
                by_lang_form.setdefault((l_low, nf), wid)
                any_form.setdefault(nf, wid)

    core_tsv = VOCAB_DIR / "core_vocabulary.tsv"
    if core_tsv.exists():
        for line in core_tsv.read_text(encoding="utf-8").splitlines():
            if not line or line.startswith("#"):
                continue
            cols = line.split("\t")
            if len(cols) >= 5:
                forms = [cols[1]] + ([] if cols[4] == "-" else [cols[4]])
                register(cols[0], cols[2], forms)

    for fname in ("english_vocabulary.jsonl", "hindi_vocabulary.jsonl", "hinglish_vocabulary.jsonl"):
        p = VOCAB_DIR / fname
        if not p.exists():
            continue
        for line in p.read_text(encoding="utf-8").splitlines():
            line = line.strip()
            if not line:
                continue
            rec = json.loads(line)
            forms = [
                rec.get("canonical", ""),
                rec.get("original_word", ""),
                rec.get("normalized", ""),
                rec.get("romanized", ""),
                rec.get("transliteration", ""),
            ] + (rec.get("alternate_forms") or [])
            register(rec.get("word_id", ""), rec.get("language", ""), forms)

    return by_lang_form, any_form, valid_ids


def load_morph_maps():
    by_lang_form: dict[tuple[str, str], str] = {}
    any_form: dict[str, str] = {}
    valid_ids: set[str] = set()

    def register(rec: dict):
        mid = rec.get("morph_id", "")
        lang = (rec.get("language") or "").lower()
        if not mid or not lang:
            return
        valid_ids.add(mid)
        forms = [
            rec.get("inflected_form", ""),
            rec.get("transformed_form", ""),
            rec.get("normalized_form", ""),
            rec.get("romanized_form", ""),
            rec.get("base_form", ""),
        ] + (rec.get("alternate_spellings") or [])
        for f in forms:
            nf = nfc(f).lower()
            if nf:
                by_lang_form.setdefault((lang, nf), mid)
                any_form.setdefault(nf, mid)

    for p in (
        VOCAB_DIR / "morphology_rules.jsonl",
        MORPH_DIR / "english_morphology.jsonl",
        MORPH_DIR / "hindi_morphology.jsonl",
        MORPH_DIR / "hinglish_morphology.jsonl",
    ):
        if not p.exists():
            continue
        for line in p.read_text(encoding="utf-8").splitlines():
            line = line.strip()
            if not line:
                continue
            register(json.loads(line))

    return by_lang_form, any_form, valid_ids


def load_baselines():
    grm_ids = set()
    grm_sem = set()
    for line in (GRAM_DIR / "grammar_rules.jsonl").read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line:
            continue
        r = json.loads(line)
        gid = r["grammar_id"]
        grm_ids.add(gid)
        sub = r.get("subcategory") or r["category"]
        sem = (
            r["language"].lower(),
            r["category"].lower(),
            sub.lower(),
            nfc(r["title"]).lower(),
            nfc(r["structure_pattern"]).lower(),
        )
        grm_sem.add(sem)

    snt_ids = set()
    snt_sem = set()
    for line in (DLG_DIR / "conversational_knowledge.jsonl").read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line:
            continue
        r = json.loads(line)
        if r.get("kind") == "sentence_pattern":
            snt_ids.add(r["pattern_id"])
            snt_sem.add((
                r["language"].lower(),
                r["sentence_type"].lower(),
                r["word_order"].lower(),
                nfc(r["pattern_template"]).lower(),
            ))
    return grm_ids, grm_sem, snt_ids, snt_sem


def resolve_lex_ids(terms: list[str], lang: str, by_lang, any_map, valid_ids: set[str]) -> list[str]:
    out = []
    seen = set()
    for t in terms:
        if t in valid_ids:
            if t not in seen:
                seen.add(t)
                out.append(t)
            continue
        k = nfc(t).lower()
        wid = by_lang.get((lang, k)) or (any_map.get(k) if lang == "hinglish" else None) or by_lang.get(("en", k) if lang == "hinglish" else (lang, k))
        if wid and wid not in seen:
            seen.add(wid)
            out.append(wid)
    return out


def resolve_mrp_ids(terms: list[str], lang: str, by_lang, any_map, valid_ids: set[str]) -> list[str]:
    out = []
    seen = set()
    for t in terms:
        if t in valid_ids:
            if t not in seen:
                seen.add(t)
                out.append(t)
            continue
        k = nfc(t).lower()
        mid = by_lang.get((lang, k)) or (any_map.get(k) if lang == "hinglish" else None)
        if mid and mid not in seen:
            seen.add(mid)
            out.append(mid)
    return out


def build_grammar_record(raw: dict, lang: str, script: str, source_id: str, lex_maps, mrp_maps) -> dict:
    lex_by_lang, lex_any, valid_lex = lex_maps
    mrp_by_lang, mrp_any, valid_mrp = mrp_maps

    cat = raw["cat"]
    if cat not in CANONICAL_CATEGORIES:
        raise ValueError(f"{raw['id']}: non-canonical category '{cat}'")

    ex_pos = [nfc(x) for x in raw.get("ex_pos", []) if nfc(x)]
    ex_neg = [nfc(x) for x in raw.get("ex_neg", []) if nfc(x)]
    exc = [nfc(x) for x in raw.get("exc", []) if nfc(x)]
    corr = nfc(raw.get("corr", ex_pos[0] if ex_pos else ""))

    lex_deps = resolve_lex_ids(raw.get("lex", []), lang, lex_by_lang, lex_any, valid_lex)
    mrp_deps = resolve_mrp_ids(raw.get("mrp", []), lang, mrp_by_lang, mrp_any, valid_mrp)

    return {
        "grammar_id": raw["id"],
        "language": lang,
        "script": script,
        "category": cat,
        "subcategory": raw["sub"],
        "title": nfc(raw["title"]),
        "rule_statement": nfc(raw["stmt"]),
        "structure_pattern": nfc(raw["pat"]),
        "applicable_pos": list(raw.get("pos", [])),
        "required_features": list(raw.get("feat", [])),
        "word_order_constraints": nfc(raw.get("wo", "")),
        "agreement_conditions": nfc(raw.get("agr", "")),
        "vocabulary_dependencies": lex_deps,
        "morphology_dependencies": mrp_deps,
        "positive_example": ex_pos[0] if ex_pos else "",
        "positive_examples": ex_pos,
        "negative_example": ex_neg[0] if ex_neg else "",
        "negative_examples": ex_neg,
        "correction_example": corr,
        "exception_note": exc[0] if exc else "",
        "exception_cases": exc,
        "related_rule_ids": list(raw.get("rel", [])),
        "source_id": source_id,
        "verified": True,
        "is_synthetic": False,
        "verification_status": "verified",
        "confidence": 1.0,
        "schema_version": 2,
    }


def detect_cycles(all_records: list[dict]) -> list[str]:
    adj = {r["grammar_id"]: r["related_rule_ids"] for r in all_records}
    state = {}  # 0=visiting, 1=done
    cycles = []

    def dfs(node: str, path: list[str]):
        st = state.get(node)
        if st == 1:
            return
        if st == 0:
            cycles.append(" -> ".join(path + [node]))
            return
        state[node] = 0
        for nxt in adj.get(node, []):
            dfs(nxt, path + [node])
        state[node] = 1

    for gid in adj:
        if gid not in state:
            dfs(gid, [])
    return cycles


def validate_grammar_batch(records: list[dict], baseline_ids: set[str], baseline_sem: set[tuple], valid_sources: set[str]):
    all_ids = set(baseline_ids) | {r["grammar_id"] for r in records}
    seen_ids = set(baseline_ids)
    seen_sem = set(baseline_sem)
    polarity_by_scope: dict[tuple[str, str, str], tuple[set[str], set[str]]] = {}

    for r in records:
        gid = r["grammar_id"]
        if gid in seen_ids:
            raise ValueError(f"Duplicate grammar_id: {gid}")
        seen_ids.add(gid)
        if r["source_id"] not in valid_sources:
            raise ValueError(f"{gid}: unknown source_id {r['source_id']}")

        sem = (
            r["language"].lower(),
            r["category"].lower(),
            r["subcategory"].lower(),
            r["title"].lower(),
            r["structure_pattern"].lower(),
        )
        if sem in seen_sem:
            raise ValueError(f"{gid}: duplicate semantic key {sem}")
        seen_sem.add(sem)

        for rel_id in r["related_rule_ids"]:
            if rel_id not in all_ids:
                raise ValueError(f"{gid}: broken related_rule_id {rel_id}")

        pos_set = {x.lower() for x in r["positive_examples"] if x}
        neg_set = {x.lower() for x in r["negative_examples"] if x}
        overlap = pos_set & neg_set
        if overlap:
            raise ValueError(f"{gid}: self pos/neg overlap: {overlap}")

        scope = (r["language"].lower(), r["category"].lower(), r["subcategory"].lower())
        pos_bucket, neg_bucket = polarity_by_scope.setdefault(scope, (set(), set()))
        if pos_set & neg_bucket or neg_set & pos_bucket:
            raise ValueError(f"{gid}: cross-rule example polarity conflict in {scope}")
        pos_bucket |= pos_set
        neg_bucket |= neg_set

    cycles = detect_cycles(records)
    if cycles:
        raise ValueError(f"Cycle detected in related_rule_ids: {cycles[0]}")


def build_pattern_record(raw: dict, valid_grm_ids: set[str]) -> dict:
    lang = raw["lang"]
    script = "Devanagari" if lang == "hi" else "Latin"
    src_map = {
        "en": "SRC-GRAM-EN-01",
        "hi": "SRC-GRAM-HI-01",
        "hinglish": "SRC-GRAM-HG-01",
    }
    agr = raw.get("agr", [])
    agr_list = [nfc(x) for x in agr] if isinstance(agr, list) else ([nfc(agr)] if agr else [])
    examples = [nfc(x) for x in raw.get("ex", []) if nfc(x)]
    rel_grm = list(raw.get("grm", []))
    for gid in rel_grm:
        if gid not in valid_grm_ids:
            raise ValueError(f"{raw['id']}: broken grammar FK {gid}")

    return {
        "kind": "sentence_pattern",
        "pattern_id": raw["id"],
        "language": lang,
        "script": script,
        "sentence_type": raw["type"],
        "pattern_template": nfc(raw["tpl"]),
        "word_order": raw["wo"],
        "phrase_structures": [nfc(x) for x in raw.get("phrases", [])],
        "clause_structure": raw["clause"],
        "subject_predicate_pattern": nfc(raw["sp"]),
        "agreement_rules": agr_list,
        "word_order_rules": nfc(raw["wor"]),
        "dependency_notes": nfc(raw["dep"]),
        "related_grammar_ids": rel_grm,
        "example": examples[0] if examples else "",
        "examples": examples,
        "equivalent_concept_id": raw.get("con", ""),
        "source_id": src_map[lang],
        "is_synthetic": False,
        "verification_status": "verified",
        "confidence": 1.0,
        "schema_version": 2,
    }


def main():
    valid_sources = load_provenance()
    lex_maps = load_vocab_maps()
    mrp_maps = load_morph_maps()
    baseline_grm_ids, baseline_grm_sem, baseline_snt_ids, baseline_snt_sem = load_baselines()

    assert "LEX-EN-0032" in lex_maps[2], "Expected baseline LEX-EN-0032 missing!"
    assert "MRP-EN-0101" in mrp_maps[2], "Expected expanded MRP-EN-0101 missing!"

    en_records = [build_grammar_record(r, "en", "Latin", "SRC-GRAM-EN-01", lex_maps, mrp_maps) for r in gd_en.EN_RULES]
    hi_records = [build_grammar_record(r, "hi", "Devanagari", "SRC-GRAM-HI-01", lex_maps, mrp_maps) for r in gd_hi.HI_RULES]
    hg_records = [build_grammar_record(r, "hinglish", "Latin", "SRC-GRAM-HG-01", lex_maps, mrp_maps) for r in gd_hg.HG_RULES]

    all_expanded = en_records + hi_records + hg_records
    validate_grammar_batch(all_expanded, baseline_grm_ids, baseline_grm_sem, valid_sources)

    all_grm_ids = baseline_grm_ids | {r["grammar_id"] for r in all_expanded}
    pat_records = []
    seen_pat_ids = set(baseline_snt_ids)
    seen_pat_sem = set(baseline_snt_sem)
    for raw_p in gd_pat.SENTENCE_PATTERNS:
        rec = build_pattern_record(raw_p, all_grm_ids)
        pid = rec["pattern_id"]
        if pid in seen_pat_ids:
            raise ValueError(f"Duplicate pattern_id: {pid}")
        seen_pat_ids.add(pid)
        sem = (
            rec["language"].lower(),
            rec["sentence_type"].lower(),
            rec["word_order"].lower(),
            rec["pattern_template"].lower(),
        )
        if sem in seen_pat_sem:
            raise ValueError(f"{pid}: duplicate pattern semantic key {sem}")
        seen_pat_sem.add(sem)
        pat_records.append(rec)

    def write_jsonl(path: pathlib.Path, rows: list[dict]):
        text = "\n".join(json.dumps(r, ensure_ascii=False) for r in rows) + "\n"
        path.write_text(text, encoding="utf-8")

    write_jsonl(GRAM_DIR / "english_grammar.jsonl", en_records)
    write_jsonl(GRAM_DIR / "hindi_grammar.jsonl", hi_records)
    write_jsonl(GRAM_DIR / "hinglish_grammar.jsonl", hg_records)
    write_jsonl(GRAM_DIR / "sentence_patterns.jsonl", pat_records)

    schema = {
        "schema_name": "FRIDAY_Grammar_Database_Schema",
        "schema_version": 2,
        "hbin_grammar_block_type": "0x1401 (GrammarRuleEntry)",
        "hbin_sentence_pattern_block_type": "0x1402 (SentencePatternEntry)",
        "hbin_grammar_lookup_block_type": "0x1403 (GrammarLookupEntry)",
        "backward_compatible_with_v1": True,
        "supported_languages": ["en", "hi", "hinglish"],
        "supported_scripts": ["Latin", "Devanagari", "Mixed"],
        "canonical_categories": sorted(CANONICAL_CATEGORIES),
        "grammar_record_fields": {
            "grammar_id": "string (stable ID, e.g. GRM-EN-026)",
            "language": "string (en | hi | hinglish)",
            "script": "string (Latin | Devanagari | Mixed)",
            "category": "string (canonical grammar shard category)",
            "subcategory": "string (fine-grained grammatical focus)",
            "title": "string",
            "rule_statement": "string",
            "structure_pattern": "string",
            "applicable_pos": "string[]",
            "required_features": "string[]",
            "word_order_constraints": "string",
            "agreement_conditions": "string",
            "vocabulary_dependencies": "string[] (FKs to LEX-*)",
            "morphology_dependencies": "string[] (FKs to MRP-*)",
            "positive_example": "string",
            "positive_examples": "string[]",
            "negative_example": "string",
            "negative_examples": "string[]",
            "correction_example": "string",
            "exception_note": "string",
            "exception_cases": "string[]",
            "related_rule_ids": "string[] (acyclic FKs to GRM-*)",
            "source_id": "string (FK to provenance.jsonl)",
            "verified": "boolean",
            "is_synthetic": "boolean",
            "verification_status": "string",
            "confidence": "float [0.0, 1.0]",
            "schema_version": "uint16 (1 or 2)",
        },
        "sentence_pattern_fields": {
            "pattern_id": "string (stable ID, e.g. SNT-011)",
            "language": "string (en | hi | hinglish)",
            "script": "string (Latin | Devanagari | Mixed)",
            "sentence_type": "string (statement | question | command | negative | conditional | complex)",
            "pattern_template": "string",
            "word_order": "string (SVO | SVO_Passive | SVO_Inverted | VO_Imperative | SOV | SOV_Ergative | SOV_Mixed | Subordinate_Main | SVO_Relative | SOV_Relative | SVO_Negated | SOV_Negated | SVO_SOV_Hybrid | SOV_Passive)",
            "phrase_structures": "string[]",
            "clause_structure": "string",
            "subject_predicate_pattern": "string",
            "agreement_rules": "string[]",
            "word_order_rules": "string",
            "dependency_notes": "string",
            "related_grammar_ids": "string[] (FKs to GRM-*)",
            "example": "string",
            "examples": "string[]",
            "equivalent_concept_id": "string",
            "source_id": "string",
            "is_synthetic": "boolean",
            "verification_status": "string",
            "confidence": "float [0.0, 1.0]",
            "schema_version": "uint16 (1 or 2)",
        },
    }
    (GRAM_DIR / "grammar_schema.json").write_text(
        json.dumps(schema, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )

    lex_linked = sum(1 for r in all_expanded if r["vocabulary_dependencies"])
    mrp_linked = sum(1 for r in all_expanded if r["morphology_dependencies"])
    manifest = {
        "expansion_phase": "P3_Grammar_Database_Expansion_v1",
        "schema_version": 2,
        "baseline_grammar_rules_preserved": len(baseline_grm_ids),
        "expanded_grammar_rules": {
            "en": len(en_records),
            "hi": len(hi_records),
            "hinglish": len(hg_records),
            "total_expanded": len(all_expanded),
            "total_with_baseline": len(baseline_grm_ids) + len(all_expanded),
        },
        "baseline_sentence_patterns_preserved": len(baseline_snt_ids),
        "expanded_sentence_patterns": len(pat_records),
        "total_sentence_patterns": len(baseline_snt_ids) + len(pat_records),
        "rules_linked_to_vocabulary": lex_linked,
        "rules_linked_to_morphology": mrp_linked,
        "source_files": [
            "DATABASE/SOURCE_DATA/grammar/grammar_rules.jsonl",
            "DATABASE/SOURCE_DATA/grammar/english_grammar.jsonl",
            "DATABASE/SOURCE_DATA/grammar/hindi_grammar.jsonl",
            "DATABASE/SOURCE_DATA/grammar/hinglish_grammar.jsonl",
            "DATABASE/SOURCE_DATA/grammar/sentence_patterns.jsonl",
        ],
    }
    (GRAM_DIR / "grammar_manifest.json").write_text(
        json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )

    print(
        f"Generated P3 Grammar datasets: "
        f"en={len(en_records)} hi={len(hi_records)} hg={len(hg_records)} "
        f"(total_rules={len(baseline_grm_ids) + len(all_expanded)}), "
        f"patterns={len(pat_records)} (total_patterns={len(baseline_snt_ids) + len(pat_records)}), "
        f"lex_linked={lex_linked}, mrp_linked={mrp_linked}"
    )


if __name__ == "__main__":
    main()
