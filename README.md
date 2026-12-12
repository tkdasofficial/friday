# FRIDAY — Offline Voice-First Conversational AI Assistant

FRIDAY is a privacy-focused, offline-first conversational voice assistant built for Android using a **C++23 native core** and a lightweight **Kotlin + Jetpack Compose Android shell** connected through JNI.

All core intelligence, rule governance, custom binary storage (`.hbin`), conversational knowledge lookup, audio signal processing, speech recognition (STT), and speech synthesis (TTS) execute locally inside `native/` with zero cloud AI SDKs and zero internet or camera permissions.

---

## Core Objectives

1. **Voice-First Offline Interaction**: Full-duplex 16 kHz mono audio capture and streaming TTS playback with echo cancellation and barge-in interruption, without requiring a chat-style text composer.
2. **Strict Privacy & Governance**: Enforce immutable core, safety, and privacy rules (`FRD-*`) loaded from verified `.hbin` modules before any session or utterance runs.
3. **Low-End Android Compatibility**: Bounded ring buffers, byte-offset selective `.hbin` loading, LRU block caching, CPU-first DSP/HMM execution (no Vulkan requirement), and `arm64-v8a` / `x86_64` ABI support.
4. **Multilingual Support**: English, Hindi (Devanagari), and Hindi-English code-switched (Hinglish) text normalization, tokenization, lexical/grammar lookup, and rule-validated responses.
5. **Custom Deterministic Storage**: Custom Heaven Binary Language (`.hbin`) storage for rules, conversational knowledge, runtime configuration, and trained acoustic HMM parameters.

---

## System Architecture

```text
+-----------------------------------------------------------------------+
| Kotlin / Android Platform Shell (app/src/main/java)                   |
| - MainActivity & FridayScreen (Jetpack Compose, Material 3)           |
| - FridayViewModel & FridayPreferences (DataStore shell prefs)         |
| - FridayForegroundService (MICROPHONE FGS) & FridayTileService        |
| - AudioPlatformAdapter (16 kHz mono AudioRecord / AudioTrack)         |
| - PermissionCoordinator (RECORD_AUDIO, POST_NOTIFICATIONS)            |
| - BootStateReceiver (honest Android 14+ reboot recovery reporting)    |
+-----------------------------------+-----------------------------------+
                                    | JNI (libfriday_core.so)
+-----------------------------------v-----------------------------------+
| JNI Bridge (native/src/platform/android/jni_bridge.cpp)               |
+-----------------------------------+-----------------------------------+
                                    |
+-----------------------------------v-----------------------------------+
| C++23 Native Core (native/include & native/src)                       |
|                                                                       |
|  [RuntimeCoordinator]                                                 |
|    |-- RulesManager + RuleEnforcer (RULES/*.hbin, SHA-256 + CRC32)    |
|    |-- ConfigManager (config/runtime/friday.hbin)                     |
|    |-- DatabaseManager (DATABASE/CONVERSATIONAL/*.hbin + WAL + LRU)   |
|    |     `-- Domain Managers: Vocabulary, Morphology, Grammar,        |
|    |         Semantic, Intent, Dialogue, Context, Multilingual,       |
|    |         Pragmatics, ResponseKnowledge                            |
|    |-- LanguageEngine + LanguageUnderstandingPipeline + Tokenizer     |
|    |-- MemoryEngine (bounded session context isolated from rules)     |
|    |-- LlmEngine (rule-gated offline response planner scaffold)       |
|    `-- VoiceCoordinator + AudioPipeline                               |
|          |-- AudioRingBuffer, EchoController (64-tap NLMS)            |
|          |-- SttEngine (Preprocessor, VAD, MFCC 39-dim, AcousticModel,|
|          |              HmmDecoder, SpeechDecoder)                    |
|          |-- TtsEngine (TextNormalizer, G2P, Duration, Pitch,         |
|          |              Excitation, Klatt FormantSynth, PcmGenerator) |
|          `-- AudioOutputScheduler, AudioSessionManager, VoiceFSM      |
+-----------------------------------------------------------------------+
```

---

## Implemented Modules & Responsibilities

### C++23 Backend (`native/`)

| Module | Location | Responsibility |
|---|---|---|
| **HBIN Codec** | `native/src/hbin/` | Explicit little-endian 32-byte `FileHeader`, 20-byte `BlockHeader`, `ByteReader`/`ByteWriter`, CRC32 (`0xEDB88320`), SHA-256. |
| **Rules & Governance** | `native/src/rules/` | Loads `RULES/REGISTRY/*.hbin`, verifies CRC32 + SHA-256 integrity, pins `CRITICAL` rules, caches other rules via `BoundedRuleCache`, enforces 7 pipeline stages (`RuleEnforcer`). |
| **Configuration Runtime** | `native/src/config/` | Parses `friday_config.jsonl`, validates schema/constraints, compiles/reads `config/runtime/friday.hbin`, applies safe defaults, and preserves prior valid configs on failed updates. |
| **Conversational DB** | `native/src/database/`, domain folders | Manages `DATABASE/CONVERSATIONAL/*.hbin` via `IndexManager`, bounded LRU `CacheManager`, `IntegrityManager`, WAL `TransactionManager`, `SchemaMigrationManager`, and domain managers. |
| **Tokenizer & Unicode** | `native/src/tokenizer/` | UTF-8 validation, NFC/NFKC-style canonicalization, Latin/Devanagari/Mixed script detection, grapheme segmentation, and vocabulary-backed tokenization. |
| **Dataset Pipeline** | `native/src/dataset_pipeline/` | Imports `DATABASE/SOURCE_DATA/` (`.jsonl`/`.tsv`), validates provenance, deduplicates, checks train/val/test leakage, and compiles `.hbin` database files (`dataset_pipeline_cli`). |
| **Language Pipeline** | `native/src/language/` | Deterministic EN/HI/Hinglish text normalization, context/reference integration, intent detection, and output structure validation. |
| **Memory Engine** | `native/src/memory/` | Session-isolated conversational turn memory, strictly separated from `RulesManager` (`FRD-CORE-007`, `FRD-MEMR-002`). |
| **LLM Engine Scaffold** | `native/src/ai_engine/` | Four-stage rule-gated offline response planner (`FRD-AIEG-001`..`010`) supporting greetings, refusals, clarification, and bounded context replies. |
| **Audio & Voice Pipeline** | `native/src/audio/`, `native/src/voice/` | Bounded `AudioRingBuffer`, 64-tap NLMS `EchoController` with double-talk detection, `AudioOutputScheduler` (`-1` barge-in flush), `AudioSessionManager`, and 11-state `VoiceStateMachine`. |
| **Custom STT Engine** | `native/src/stt/` | DC removal/noise floor `AudioPreprocessor`, adaptive VAD with pre-roll, 512-pt FFT + 26-band HTK Mel + 13-coeff MFCC + 39-dim deltas, 51-phoneme inventory, 3-state diagonal-Gaussian HMM (`AcousticModel`) with Viterbi-EM `.hbin` persistence, and Viterbi beam `HmmDecoder`. |
| **Custom TTS Engine** | `native/src/tts/` | Offline EN/HI/Hinglish `TextNormalizer`, rule+lexicon `GraphemeToPhoneme`, female prosody contour (`212.0 Hz` F0, `1.16` formant scale), Klatt-style 5-formant synthesis, and 5 ms chunk streaming. |
| **Runtime Coordinator & JNI** | `native/src/core/`, `native/src/platform/android/` | Single thread-safe orchestrator (`RuntimeCoordinator`) exposed to Kotlin via `jni_bridge.cpp`. |

### Kotlin / Android Frontend (`app/src/main/java/`)

| Component | Package | Responsibility |
|---|---|---|
| **UI & ViewModel** | `com.example.MainActivity`, `com.friday.ui` | Material 3 voice-only UI (`VoiceResonanceOrb`, status chip, enable/disable button, permission card, privacy card) and state collection. |
| **Native Bridge** | `com.friday.nativebridge.FridayNativeBridge` | Loads `libfriday_core.so`, extracts bundled `RULES`, `DATABASE/CONVERSATIONAL`, and `config/friday.hbin` to `context.filesDir` on `Dispatchers.IO`, and invokes JNI APIs. |
| **Foreground Service & Tile** | `com.friday.service`, `com.friday.tile` | Manages `FOREGROUND_SERVICE_TYPE_MICROPHONE` lifecycle, ongoing privacy notification, and Android Quick Settings Tile synchronization. |
| **Audio & Permissions** | `com.friday.platform` | `AudioPlatformAdapter` (`AudioRecord` / `AudioTrack` at 16 kHz mono), `PermissionCoordinator`, and `FridayPreferences` (DataStore). |
| **Boot Receiver** | `com.friday.receiver.BootStateReceiver` | Restores or honestly reports OS-restricted post-boot microphone service status on Android 14+. |

---

## Offline-First Architecture

- **`app/src/main/AndroidManifest.xml`** declares only `RECORD_AUDIO`, `FOREGROUND_SERVICE`, `FOREGROUND_SERVICE_MICROPHONE`, `POST_NOTIFICATIONS`, and `RECEIVE_BOOT_COMPLETED`.
- **`INTERNET`** and **`CAMERA`** permissions are intentionally absent and verified absent by Robolectric unit tests (`FRD-VOIC-008`, `FRD-PRIV-001`, `FRD-SYST-009`).
- All runtime assets (`RULES/`, `DATABASE/CONVERSATIONAL/`, `config/runtime/friday.hbin`) are packaged into APK assets at build time and copied to app-private storage (`context.filesDir`) off the UI thread.

---

## Directory Structure

```text
.
├── AGENTS.md                   # Mandatory rules for developers and AI agents
├── BUILD.md                    # Toolchain, CMake, NDK, Gradle, and test commands
├── DATA_PROVENANCE.md          # Data, acoustic prior, and voice identity provenance
├── HBIN.md                     # Authoritative HBIN binary format specification
├── README.md                   # This project overview
├── THIRD_PARTY_NOTICES.md      # Originality statement and AndroidX library notices
├── app/                        # Android Kotlin/Compose application module
│   ├── build.gradle.kts        # Android/NDK/CMake/asset-sync Gradle configuration
│   └── src/
│       ├── main/java/com/      # MainActivity, UI, Service, Tile, Audio, JNI bridge
│       └── test/java/          # JVM & Robolectric unit tests
├── config/                     # HBIN runtime configuration source, schema & binary
│   ├── source/friday_config.jsonl
│   ├── schema/friday_config_schema.json
│   └── runtime/friday.hbin
├── DATABASE/
│   ├── SOURCE_DATA/            # Human-editable JSONL/TSV source datasets (11 files)
│   └── CONVERSATIONAL/         # Compiled .hbin database shards & indexes (149 .hbin + WAL)
├── docs/architecture/          # Rule IDs and registry reference
├── native/                     # C++23 native engine library, CLIs, and native tests
│   ├── CMakeLists.txt
│   ├── include/friday/         # Public C++23 headers
│   ├── src/                    # C++23 module implementations
│   └── tests/                  # C++23 native unit tests
├── RULES/                      # Authoritative .hbin governance rules (40 files, 92 rules)
└── tools/                      # Python asset & vocabulary generation scripts
```

---

## Current Implementation Status

Honest snapshot of what is verified and working versus what remains foundational or planned:

- **Completed & Verified**:
  - HBIN v1.0 binary codec (`32`-byte file headers, `20`-byte block envelopes, CRC32 + SHA-256 verification, atomic writes).
  - Rules Registry (`40` `.hbin` files, `92` rules) and 7-stage `RuleEnforcer` with `CRITICAL` preloading and conflict resolution.
  - Conversational Knowledge Database (`149` `.hbin` files across `18` subdirectories under `DATABASE/CONVERSATIONAL/`), supporting EN, HI, and Hinglish lexical/grammar/intent/dialogue lookup, WAL transactions, and bounded LRU caching.
  - HBIN runtime configuration pipeline (`friday_config.jsonl` + JSON schema + `config/runtime/friday.hbin` + `ConfigManager` + Android storage sync).
  - Full-duplex 16 kHz mono DSP audio pipeline, 51-phoneme HMM acoustic model with Viterbi-EM `.hbin` serialization, and Klatt-style female-persona formant TTS (`212.0 Hz` baseline F0).
  - Android Compose voice-only UI shell, Foreground Service, Quick Settings Tile, and JNI bridge.
- **Baseline / Scaffold Limitations**:
  - **Response Generation (`LlmEngine`)**: Currently operates as a deterministic rule-gated conversational planner scaffold; custom trained neural transformer weights are not attached in this foundation build.
  - **STT Acoustic Model (`AcousticModel`)**: Initializes deterministically from formant-synthesized MFCC priors and supports offline Viterbi-EM training, but does not bundle large multi-speaker recorded human speech corpus weights yet (`DATA_PROVENANCE.md`).
- **Planned Future Work**:
  - Exporting quantized custom transformer weights into HBIN/native runtime tensors within the `64`–`256 MiB` mobile memory budget.
  - Training `AcousticModel` on a licensed multi-speaker EN/HI/Hinglish speech corpus.

---

## Major Dependencies

- **Android & Jetpack**: Android Gradle Plugin `9.1.1`, Kotlin `2.4.21`, Jetpack Compose BOM `2024.09.00`, Material 3, AndroidX Core KTX, Lifecycle, DataStore Preferences, Kotlin Coroutines `1.10.2`.
- **Native Toolchain**: Android NDK `28.2.13676358`, CMake `3.31.6`, C++23 (`-std=c++23 -fexceptions -frtti`), `ANDROID_STL=c++_shared`, ABIs `arm64-v8a` and `x86_64`.
- **Testing**: Custom zero-external-framework C++23 test executables (`friday_rules_tests`, `conversational_db_tests`, `vocab_db_tests`, `voice_engine_tests`, `config_tests`), JUnit `4.13.2`, Robolectric `4.16.1`.

---

## Getting Started

1. Read [`HBIN.md`](HBIN.md) before touching any `.hbin` schema, database, rule, or configuration file.
2. Read [`AGENTS.md`](AGENTS.md) for mandatory architectural, database, privacy, and build rules.
3. Follow [`BUILD.md`](BUILD.md) to compile native C++23 tests, regenerate `config/runtime/friday.hbin`, run Robolectric unit tests, and build Android APKs.
