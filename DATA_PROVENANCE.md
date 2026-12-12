# FRIDAY Data & Acoustic Model Provenance

## 1. Conversational Knowledge & Rules Assets
- **`RULES/` (`.hbin`):** Original governance, privacy, voice, safety, language, and integrity rules authored for FRIDAY Foundation Build v1.0 (`FRD-*` rule IDs), verified by SHA-256 + CRC32 inside `RULES/REGISTRY/`.
- **`DATABASE/CONVERSATIONAL/` (`.hbin`):** Indexed multilingual vocabulary, morphology, grammar, semantic relations, intents, dialogue templates, and cross-lingual English/Hindi/Hinglish records derived from authored/curated source files under `DATABASE/SOURCE_DATA/` (`CC0-1.0` public-domain baseline provenance) and Unicode 15.1.0 character script definitions (`Unicode-3.0`).
- **Morphology Database Expansion v1 (`SRC-MORPH-EN-01`, `SRC-MORPH-HI-01`, `SRC-MORPH-HG-01`):** Curated, linguistically verified English, Devanagari Hindi, and Hinglish morphological paradigms linked via stable `base_word_id` / `related_word_ids` to `VOCABULARY` (`CC0-1.0`, zero fabricated IPA or synthetic rule guessing).
- **Grammar Database Expansion v1 (`SRC-GRAM-EN-01`, `SRC-GRAM-HI-01`, `SRC-GRAM-HG-01`):** Curated English (`95` P3 / `112` total), Devanagari Hindi (`85` P3 / `98` total), and Hinglish code-switching (`65` P3 / `66` total) grammar rules plus `62` P3 (`70` total) sentence/phrase/clause patterns linked to `VOCABULARY` (`LEX-*`) and `MORPHOLOGY` (`MRP-*`) with zero duplicate rules, cyclic dependencies, or contradictory examples (`CC0-1.0`).
- Train, validation, and test splits are strictly separated and verified for zero duplicate leakage by `conversational_db_tests` (`Test #21-#23`).

## 2. STT Acoustic Model Provenance & Baseline Limitations
- **Current Baseline:** `friday::stt::AcousticModel` initializes deterministically from acoustic-articulatory formant targets (female and general acoustic priors synthesized through `FormantSynthesizer` -> `MfccExtractor`, zero random weights).
- **Supervised Training Support:** `AcousticModel::TrainViterbiEm()` implements on-host/offline supervised Viterbi forced-alignment Expectation-Maximization with `.hbin` persistence (`SaveToHbin` / `LoadFromHbin`).
- **Scope Honesty:** Because no external third-party speech weights are bundled and no large multi-speaker human speech corpus (e.g., recorded Hindi/English/Hinglish voices across noisy environments) has been trained into the bundled `.hbin` yet, general real-world conversational STT word error rate across arbitrary human speakers and accents requires training on a licensed multi-speaker speech corpus in the next workstation training phase (PRD Section 7.3 & Section 8.1).

## 3. TTS Voice Provenance
- **Voice Identity:** Original synthetic female-like parametric voice (`base_f0_hz = 212.0 Hz`, `formant_scale = 1.16`, `open_quotient = 0.56`) generated purely through mathematical glottal excitation + 5-formant resonator equations in C++23.
- **No Cloned Voice Data:** Zero recorded voice samples or third-party speaker embeddings are embedded.
