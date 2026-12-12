# AGENTS.md — Mandatory Development Rules for FRIDAY

This document defines mandatory engineering rules for all developers and AI agents modifying the FRIDAY codebase. Compliance with these rules is non-negotiable.

---

## 1. Mandatory HBIN Specification Rule

> HBIN is FRIDAY's custom binary data format and must be handled strictly according to the technical specification documented in the root-level HBIN.md file. Every AI agent and developer must read HBIN.md before creating, modifying, importing, compiling, serializing, deserializing or consuming any HBIN file. Do not invent HBIN headers, block structures, data types, serialization rules, offsets, checksums or binary layouts independently.

---

## 2. Project Architecture Rules

1. **C++23 Native Core Ownership (`FRD-CORE-008`)**:
   - All backend intelligence, rule enforcement, conversational database access, language understanding, memory isolation, configuration loading/validation, STT, TTS, and audio DSP must reside in C++23 under `native/`.
2. **Thin Kotlin Android Shell (`FRD-SYST-004`)**:
   - Kotlin under `app/src/main/java/` is strictly responsible for Jetpack Compose UI, Android runtime permissions, Foreground Service / Quick Settings Tile lifecycle, `AudioRecord` / `AudioTrack` platform bindings, `context.filesDir` asset extraction, and JNI calls.
   - **Never** move conversational reasoning, rule validation, database parsing, or HBIN binary decoding/encoding into Kotlin.
3. **Offline-First Operation (`FRD-SYST-009`, `FRD-AIEG-003`, `FRD-PRIV-001`)**:
   - Never add `android.permission.INTERNET` or `android.permission.CAMERA` to `AndroidManifest.xml`.
   - Never add cloud AI APIs, hosted speech services, third-party LLM/STT/TTS SDKs (`SpeechRecognizer`, `TextToSpeech`, Whisper, Vosk, llama.cpp, etc.), or external pretrained model downloads without explicit authorization.
4. **Voice-Only Scope & Separation of Concerns (`FRD-CORE-004`, `FRD-CORE-007`, `FRD-MEMR-002`)**:
   - Keep `RulesManager` strictly separated from `MemoryEngine` and conversational data. Never write user utterances into `RULES/`.
   - Never treat `.hbin` files as executable code (`FRD-CORE-006`).

---

## 3. Code Quality, Safety & Performance Rules

1. **Follow Existing Structure & Reuse Modules**:
   - Extend `RuntimeCoordinator`, `HbinDatabaseCodec`, `DatabaseManager`, `RulesManager`, and `ConfigManager` rather than creating duplicate codecs, custom binary parsers, or parallel coordinators.
2. **Thread Safety & Audio Real-Time Discipline**:
   - Protect shared coordinator, rule, config, and database state using the established `std::mutex` / `std::shared_mutex` patterns.
   - Never perform heap allocations, blocking disk I/O, or heavy inference on Android audio capture/playback callback threads or the Android main/UI thread. Extract assets and initialize native runtimes on `Dispatchers.IO`.
3. **Memory Safety & Low-End Device Protection (`FRD-SYST-001`, `FRD-SYST-002`, `FRD-SYST-008`)**:
   - Never load all rule modules or entire `DATABASE/CONVERSATIONAL/` shards into RAM at once. Always use byte-offset indexed reads (`IndexManager` / `RulesManager::ReadRuleAtIndexEntry`) and bounded LRU caches (`CacheManager`, `BoundedRuleCache`).
   - Do not add Vulkan or GPU-only dependencies; keep all runtime paths CPU-first for `arm64-v8a` and `x86_64` compatibility on 4 GB RAM devices.
4. **Preserve Working Functionality**:
   - Do not break existing JNI method signatures (`FridayNativeBridge`), existing public C++ signatures (use default arguments or overloads when extending), or existing Android signing configurations (`release` / `debugConfig` in `app/build.gradle.kts`).
   - Do not modify `debug.keystore` or remove `MAJOR_CAPABILITY_SERVER_SIDE_GEMINI_API` from `metadata.json`.

---

## 4. Database & Dataset Rules

1. **Preserve Schemas & Backward Compatibility (`FRD-MEMR-005`, `FRD-LANG-014`)**:
   - Preserve existing HBIN v1/v2 decoders (`HbinDatabaseCodec`) so previously compiled `.hbin` files remain readable. When adding fields, version blocks cleanly (`block_version`) and provide migration/default handling.
2. **Source vs Runtime Separation**:
   - Keep human-editable source datasets under `DATABASE/SOURCE_DATA/` (or config sources under `config/source/`) strictly separate from compiled runtime `.hbin` binaries under `DATABASE/CONVERSATIONAL/` and `config/runtime/`.
3. **Validation, Provenance & Authenticity**:
   - Always run `DatasetValidator` / schema validators before compiling `.hbin` outputs.
   - Maintain licensing and provenance in `DATA_PROVENANCE.md` and `PROVENANCE/source_attribution.hbin`.
   - Never insert duplicate records, fabricated linguistic data, or train/validation/test leakage.

---

## 5. Runtime Configuration Rules

1. **Authorized Structure (`config/`)**:
   - `config/source/friday_config.jsonl`: Editable source configuration.
   - `config/schema/friday_config_schema.json`: Authoritative field/type/range schema.
   - `config/runtime/friday.hbin`: Compiled HBIN runtime binary generated by `ConfigManager` / `friday_config_cli`.
2. **Prohibited Config Contents (`FRD-PRIV-005`)**:
   - Never store API keys, tokens, credentials, Android permissions, or large datasets inside `config/` files or `friday.hbin`.
3. **Atomic Safe Updates & Fallbacks**:
   - Always validate configuration values against the schema before compiling or loading.
   - Runtime updates must stage atomically via temporary file + HBIN validation + rename so a failed update preserves the previously valid `friday.hbin` intact.
   - Missing optional settings fall back to deterministic safe defaults; invalid mandatory settings or corrupted headers/CRCs must fail cleanly with typed `friday::core::ErrorCode` statuses.

---

## 6. Build & Verification Rules

1. **Toolchain Fidelity**:
   - Compile C++23 (`-std=c++23 -fexceptions -frtti`) with `-Wall -Wextra -Wpedantic` via `native/CMakeLists.txt`.
   - Maintain Android `minSdk = 24`, `targetSdk = 36`, `ndkVersion = "28.2.13676358"`, CMake `3.31.6`, and ABI filters `arm64-v8a` and `x86_64`. Never create `local.properties`.
2. **Mandatory Verification Before Reporting Success**:
   - Every change to C++, `.hbin` schemas/files, Gradle, or Kotlin must be verified by actually running:
     - C++23 native test suites (`friday_rules_tests`, `conversational_db_tests`, `vocab_db_tests`, `config_tests`, and `voice_engine_tests`),
     - Gradle unit & Robolectric tests (`./gradlew :app:testDebugUnitTest`),
     - Full Android APK compilation (`./gradlew :app:assembleDebug` / `compile_applet`) covering `arm64-v8a` and `x86_64`.
   - Never claim a successful build, test pass, or unverified capability without executing and observing the actual command output.
