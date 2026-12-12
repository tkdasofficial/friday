# HBIN — FRIDAY Custom Binary Format Technical Specification

**Status:** Authoritative Specification (Verified against `native/include/friday/hbin/hbin_format.hpp`, `native/src/hbin/hbin_format.cpp`, `native/include/friday/database/db_types.hpp`, `native/src/database/hbin_database_io.cpp`, `native/src/rules/rules_manager.cpp`, `native/src/database/database_manager.cpp`, and `native/src/stt/acoustic_model.cpp`)  
**Format Version:** HBIN `v1.0` (`schema_major = 1`, `schema_minor = 0`)  
**Extension:** `.hbin` ("Heaven Binary Language")

---

## 1. HBIN Fundamentals

### 1.1 Purpose
HBIN is FRIDAY's custom self-verifying, explicitly serialized little-endian binary container format. It stores:
- Governance rules and registry metadata (`RULES/`),
- Conversational knowledge shards, indexes, and provenance (`DATABASE/CONVERSATIONAL/`),
- Runtime system configuration (`config/runtime/friday.hbin`),
- Trained acoustic HMM model parameters (`AcousticModel::SaveToHbin` / `LoadFromHbin`).

### 1.2 Why HBIN Instead of Raw Text, JSON, SQLite, or Struct Dumps
- **Zero Parsing Overhead at Startup**: Indexed files store 64-bit byte offsets directly to individual `HBLK` blocks, avoiding full-file JSON parsing on low-end 4 GB RAM Android devices (`FRD-SYST-001`).
- **Cross-ABI Determinism**: `ByteWriter` and `ByteReader` encode and decode every integer, float bit-pattern, and UTF-8 string in explicit little-endian byte order with zero compiler struct padding (`FRD-MEMR-006`). Raw `reinterpret_cast` or `memcpy` of C++ structs over disk buffers is strictly prohibited.
- **Multi-Layer Integrity**: Every file header carries its own CRC32, every file carries a payload CRC32, every individual `HBLK` block carries its own payload CRC32, and critical registries additionally verify full-file SHA-256 digests (`FRD-SYST-006`).
- **Non-Executable Data (`FRD-CORE-006`)**: `.hbin` files are strictly structured data containers; parsers validate magic bytes, versions, lengths, bounds, and checksums before constructing typed records and never execute `.hbin` contents.

### 1.3 Versioning Philosophy
- **Container Schema Version**: Stored in the 32-byte `FileHeader` as `schema_major` (`1`) and `schema_minor` (`0`). `ParseFileHeader` rejects files where `schema_major != kSchemaMajor`.
- **Per-Block Record Version**: Stored in the 20-byte `BlockHeader` as `block_version`. Currently supported versions in `hbin_format.cpp` are `kBlockVersionV1 = 1` and `kBlockVersionV2 = 2`. Parsers (`DecodeLexical`, `DecodeMorphology`, `DecodeGrammar`, `DecodeSentencePattern`, `DecodeRuntimeConfig`) preserve V1 decoding alongside V2 so legacy binaries remain readable during upgrades.

---

## 2. HBIN Binary Architecture

All multi-byte integers are encoded in **Little-Endian** byte order unless explicitly noted (such as big-endian final byte emission of standard SHA-256 digest words). All structures are tightly packed with zero alignment padding.

### 2.1 Container File Layout

```text
+-------------------------------------------------------+
| FileHeader (32 bytes, offset 0..31)                   |
+-------------------------------------------------------+
| Block[0]: BlockHeader (20 bytes) + BlockPayload[0]    |
+-------------------------------------------------------+
| Block[1]: BlockHeader (20 bytes) + BlockPayload[1]    |
+-------------------------------------------------------+
| ...                                                   |
+-------------------------------------------------------+
| Block[record_count - 1]                               |
+-------------------------------------------------------+
Total file size MUST equal 32 + file_header.payload_length.
Trailing unparsed bytes are rejected as StorageCorruption.
```

### 2.2 File Header Specification (`32 bytes` = `hbin::kFileHeaderSize`)

| Offset | Size | Field | Type | Description |
|---|---|---|---|---|
| `0x00` | `4` | `magic` | `char[4]` | ASCII `'H','B','I','N'` (`kHbinMagic`). |
| `0x04` | `2` | `schema_major` | `uint16_t` | Must equal `1` (`kSchemaMajor`). |
| `0x06` | `2` | `schema_minor` | `uint16_t` | Currently `0` (`kSchemaMinor`). |
| `0x08` | `2` | `file_type` | `uint16_t` | Domain file identifier (`FileType` or `DbFileType`). |
| `0x0A` | `2` | `flags` | `uint16_t` | Bitmask of `FileFlags` (`CRITICAL_PRELOAD`, `IMMUTABLE_CORE`, `READ_ONLY`). |
| `0x0C` | `4` | `record_count` | `uint32_t` | Exact count of `HBLK` blocks in payload. |
| `0x10` | `8` | `payload_length` | `uint64_t` | Exact total byte length of all concatenated `HBLK` blocks (`file_size - 32`). |
| `0x18` | `4` | `header_crc32` | `uint32_t` | IEEE CRC32 (`0xEDB88320`) computed over bytes `[0x00 .. 0x17]` (24 bytes). |
| `0x1C` | `4` | `payload_crc32` | `uint32_t` | IEEE CRC32 (`0xEDB88320`) computed over bytes `[0x20 .. 0x20 + payload_length)`. |

### 2.3 Independent Block Envelope (`20 bytes` = `hbin::kBlockHeaderSize`)

| Offset | Size | Field | Type | Description |
|---|---|---|---|---|
| `0x00` | `4` | `magic` | `char[4]` | ASCII `'H','B','L','K'` (`kHblkMagic`). |
| `0x04` | `2` | `block_version` | `uint16_t` | Record payload schema version (`kBlockVersionV1 = 1` or `kBlockVersionV2 = 2`). |
| `0x06` | `2` | `block_type` | `uint16_t` | Typed record identifier (`BlockType` or `DbBlockType`). |
| `0x08` | `4` | `payload_length` | `uint32_t` | Byte count of block payload immediately following header. Max `65536` (`kMaxBlockPayloadBytes`). |
| `0x0C` | `4` | `payload_crc32` | `uint32_t` | IEEE CRC32 computed over the `payload_length` payload bytes only. |
| `0x10` | `4` | `block_flags` | `uint32_t` | Block-level flags (e.g., enabled/critical bit flags on rules or `1` on DB/config entries). |

Total serialized block size = `20 + block_header.payload_length`.

### 2.4 Primitive Data Encoding (`ByteWriter` / `ByteReader`)

| Logical Type | Wire Encoding | Bounds / Validation |
|---|---|---|
| `U8` / `bool` | `1` byte (`0x00` = false, non-zero/`0x01` = true) | Requires `remaining() >= 1`. |
| `U16` | `2` bytes little-endian | Requires `remaining() >= 2`. |
| `U32` | `4` bytes little-endian | Requires `remaining() >= 4`. |
| `U64` | `8` bytes little-endian | Requires `remaining() >= 8`. |
| `Float32` | IEEE-754 `float` bit-cast / `memcpy` to `uint32_t`, stored little-endian (`U32`) | Same width check (`sizeof(float) == 4`). |
| `Str16` | `U16 len` followed immediately by `len` raw UTF-8 bytes (no NUL terminator) | Max `65535` bytes; `ReadStr16` verifies `remaining() >= len`. |
| `VecStr` | `U16 count` followed by `count` consecutive `Str16` elements | Count and all elements validated bounds-safe. |
| `Bytes` | Fixed-length raw byte array (`std::span<const uint8_t>`), e.g., `32`-byte SHA-256 | `ReadBytes` checks `remaining() >= out.size()`. |

### 2.5 Registered File Types, Flags & Block Types

#### `hbin::FileFlags` (`flags` field in `FileHeader`)
| Constant | Value | Meaning |
|---|---|---|
| `kFlagCriticalPreload` | `1 << 0` (`0x0001`) | Critical startup file preloaded/pinned into memory (`CORE`, `SAFETY`, `PRIVACY_SECURITY`). |
| `kFlagImmutableCore` | `1 << 1` (`0x0002`) | Runtime rule updates rejected (`CORE`, `SAFETY`, `PRIVACY_SECURITY`, integrity). |
| `kFlagReadOnly` | `1 << 2` (`0x0004`) | Marked read-only at runtime. |

#### `hbin::FileType` (`native/include/friday/hbin/hbin_format.hpp`)
| Enumerator | Value | Usage |
|---|---|---|
| `RuleModule` | `1` (`0x0001`) | Rule category module files (`RULES/<CATEGORY>/*.hbin`). |
| `RegistryManifest` | `2` (`0x0002`) | `RULES/REGISTRY/rules_manifest.hbin`. |
| `RegistryIndex` | `3` (`0x0003`) | `RULES/REGISTRY/rules_index.hbin`. |
| `RegistryVersion` | `4` (`0x0004`) | `RULES/REGISTRY/rules_version.hbin`. |
| `RegistryIntegrity` | `5` (`0x0005`) | `RULES/REGISTRY/rules_integrity.hbin`. |
| `ConversationRecord` | `6` (`0x0006`) | Legacy conversation container & `AcousticModel::SaveToHbin` container. |

#### `database::DbFileType` (`native/include/friday/database/db_types.hpp`)
| Enumerator | Value | Usage |
|---|---|---|
| `DbCore` | `0x0010` | `DATABASE/CONVERSATIONAL/CORE/*.hbin` |
| `DbAlphabet` | `0x0011` | `DATABASE/CONVERSATIONAL/ALPHABET/*.hbin` |
| `DbVocabulary` | `0x0012` | `DATABASE/CONVERSATIONAL/VOCABULARY/*.hbin` |
| `DbMorphology` | `0x0013` | `DATABASE/CONVERSATIONAL/MORPHOLOGY/*.hbin` |
| `DbGrammar` | `0x0014` | `DATABASE/CONVERSATIONAL/GRAMMAR/*.hbin` |
| `DbSemantics` | `0x0015` | `DATABASE/CONVERSATIONAL/SEMANTICS/*.hbin` |
| `DbSentence` | `0x0016` | `DATABASE/CONVERSATIONAL/SENTENCE/*.hbin` |
| `DbIntent` | `0x0017` | `DATABASE/CONVERSATIONAL/INTENT/*.hbin` |
| `DbDialogue` | `0x0018` | `DATABASE/CONVERSATIONAL/DIALOGUE/*.hbin` |
| `DbContext` | `0x0019` | `DATABASE/CONVERSATIONAL/CONTEXT/*.hbin` |
| `DbMultilingual` | `0x001A` | `DATABASE/CONVERSATIONAL/MULTILINGUAL/*.hbin` |
| `DbPragmatics` | `0x001B` | `DATABASE/CONVERSATIONAL/PRAGMATICS/*.hbin` |
| `DbResponse` | `0x001C` | `DATABASE/CONVERSATIONAL/RESPONSE/*.hbin` |
| `DbTrainingShard` | `0x001D` | `DATABASE/CONVERSATIONAL/TRAINING_DATA/*.hbin` |
| `DbIndex` | `0x001E` | `DATABASE/CONVERSATIONAL/INDEX/*.hbin` |
| `DbSystem` | `0x001F` | `DATABASE/CONVERSATIONAL/SYSTEM/*.hbin` |
| `DbConfig` | `0x0020` | `config/runtime/friday.hbin` (HBIN Runtime Configuration) |

#### Block Types (`hbin::BlockType`, `database::DbBlockType`, Acoustic Model)
- **Rules (`hbin::BlockType`)**:
  - `0x0101` `RuleRecord`
  - `0x0201` `ManifestEntry`
  - `0x0202` `IndexEntry`
  - `0x0203` `VersionEntry`
  - `0x0204` `IntegrityEntry`
- **Database (`database::DbBlockType`)**:
  - CORE: `0x1001` `ManifestEntry`, `0x1002` `SchemaEntry`, `0x1003` `VersionEntry`, `0x1004` `IntegrityEntry`, `0x1005` `EntityEntry`, `0x1006` `RelationEntry`
  - ALPHABET: `0x1101` `CharacterEntry`, `0x1102` `PhoneticUnitEntry`, `0x1103` `GraphemeEntry`
  - VOCABULARY: `0x1201` `LexicalEntry` (`kBlockVersionV1` or `kBlockVersionV2`), `0x1202` `WordFormEntry`, `0x1203` `FrequencyEntry`, `0x1204` `SpellingVariantEntry`, `0x1205` `AbbreviationEntry`, `0x1206` `VocabLookupEntry`
  - MORPHOLOGY: `0x1301` `MorphemeEntry` (`kBlockVersionV1` or `kBlockVersionV2`), `0x1302` `InflectionPatternEntry`, `0x1303` `WordFormationEntry`, `0x1304` `MorphLookupEntry`
  - GRAMMAR/SENTENCE: `0x1401` `GrammarRuleEntry` (`kBlockVersionV1` or `kBlockVersionV2`), `0x1402` `SentencePatternEntry` (`kBlockVersionV1` or `kBlockVersionV2`), `0x1403` `GrammarLookupEntry`
  - SEMANTICS: `0x1501` `SemanticSenseEntry`, `0x1502` `SemanticRelationEntry`, `0x1503` `ConceptEntry`, `0x1504` `FigurativeEntry`
  - INTENT/DIALOGUE/CONTEXT/MULTILINGUAL/PRAGMATICS/RESPONSE: `0x1601` `IntentEntry`, `0x1701` `DialogueTurnEntry`, `0x1801` `ContextRuleEntry`, `0x1901` `MultilingualEntry`, `0x1A01` `PragmaticEntry`, `0x1B01` `ResponseKnowledgeEntry`
  - TRAINING/PROVENANCE: `0x1C01` `DatasetSampleEntry`, `0x1C02` `DatasetManifestEntry`, `0x1C03` `DatasetStatsEntry`, `0x1C04` `ProvenanceEntry`
  - INDEX/SYSTEM: `0x1D01` `GlobalIndexEntry`, `0x1E01` `SchemaVersionEntry`, `0x1E02` `MigrationEntry`, `0x1E03` `HealthEntry`
  - CONFIG: `0x1F01` `RuntimeConfigEntry` (`kBlockVersionV1` or `kBlockVersionV2`)
- **Acoustic HMM (`acoustic_model.cpp`)**: `0x414D` (`'A','M'`) inside `FileType::ConversationRecord`.

---

## 3. Serialization and Deserialization Lifecycle

### 3.1 Encoding & Atomic Persistence Flow
1. Validate domain record schema and field ranges before writing any bytes.
2. Serialize payload fields deterministically using `hbin::ByteWriter`.
3. Wrap payload in a `20`-byte `HBLK` block via `hbin::EncodeBlockVersioned(...)`, verifying `payload.size() <= 65536` and computing block `payload_crc32`.
4. Concatenate all serialized blocks via `hbin::EncodeHbinFile(file_type, flags, blocks)`, which writes the `32`-byte `FileHeader`, computes `header_crc32` (bytes `[0..23]`) and whole-file `payload_crc32` (bytes `[32..]`).
5. Persist atomically:
   - Create parent directories if absent.
   - Write complete bytes to `<target>.tmp` (or `<target>.wal.tmp` in `RulesManager`), `flush()`, and verify stream `.good()`.
   - Atomically swap via `std::filesystem::rename(tmp, target)`. If rename fails, delete temp file and preserve the previous valid target file.
6. For indexed stores (`RULES/`, `DATABASE/CONVERSATIONAL/`), record the updated byte offset (`offset += block.size()` starting at `32`), block size, file size, CRCs, and SHA-256 digest in index/integrity registries.

### 3.2 Reading, Seeking & Validation Flow
1. Stat file size: reject `< 32` bytes or exceeding safety size cap (`4 MiB` rules, `16 MiB` default DB read-all, `1 MiB` config).
2. Read and validate `FileHeader` via `hbin::ParseFileHeader`:
   - Check `magic == "HBIN"`,
   - Check `schema_major == 1`,
   - Verify `header_crc32 == ComputeCrc32(bytes[0..24))`.
3. Verify `file_type` matches expected `FileType`/`DbFileType`.
4. Verify `32 + payload_length == file_size` and verify `payload_crc32 == ComputeCrc32(bytes[32..])`.
5. When reading an indexed record randomly (`HbinDatabaseReader::ReadBlockAt` / `RulesManager::ReadRuleAtIndexEntry`):
   - Validate relative path has no `..`, leading `/`, or `\`,
   - Validate `kBlockHeaderSize <= block_total_size <= kBlockHeaderSize + kMaxBlockPayloadBytes`,
   - `seekg(block_offset)` and read exact `block_total_size` bytes.
6. Parse `BlockHeader` via `hbin::ParseBlockHeader`, verify `block_version` (`1` or `2`), `block_type`, `20 + payload_length == block.size()`, and `ComputeCrc32(payload) == block_header.payload_crc32`.
7. Decode payload fields sequentially via `hbin::ByteReader`, require `r.eof()` at completion (no trailing garbage), and validate semantic/schema constraints on the decoded struct.

---

## 4. C++ Modules & APIs Responsible for HBIN

- **`native/include/friday/hbin/hbin_format.hpp` & `native/src/hbin/hbin_format.cpp`**: Core wire primitives, `ComputeCrc32`, `ComputeSha256`, `ParseFileHeader`, `ParseBlockHeader`, `ByteReader`, `ByteWriter`, `EncodeBlock`, `EncodeBlockVersioned`, `EncodeHbinFile`.
- **`native/include/friday/rules/rules_manager.hpp` & `native/src/rules/rules_manager.cpp`**: Rules registry loader, SHA-256/CRC32 integrity verifier, selective block reader, conflict resolver, atomic rule updater (`ApplyValidatedRuleUpdate`).
- **`native/include/friday/database/hbin_database_io.hpp` & `native/src/database/hbin_database_io.cpp`**: Codec methods (`HbinDatabaseCodec::Encode*` / `Decode*`), `HbinDatabaseReader`, `HbinDatabaseWriter::WriteHbinFileAtomic`.
- **`native/include/friday/database/database_manager.hpp` & `native/src/database/database_manager.cpp`**: `CacheManager`, `IndexManager`, `IntegrityManager`, `TransactionManager` (WAL), `SchemaMigrationManager`, and `DatabaseManager`.
- **`native/include/friday/config/config_manager.hpp` & `native/src/config/config_manager.cpp`**: Configuration JSONL parser, schema validator, `friday.hbin` compiler, safe atomic updater/rollback, and runtime loader.
- **`native/include/friday/dataset_pipeline/dataset_pipeline.hpp`**: Compiles `DATABASE/SOURCE_DATA/` into `.hbin` runtime shards and indexes.
- **`native/include/friday/stt/acoustic_model.hpp`**: `AcousticModel::SaveToHbin` / `LoadFromHbin`.

---

## 5. Data Organization Across FRIDAY

| Directory | Contents | File Count | Verification Scope |
|---|---|---|---|
| `RULES/` | `REGISTRY/` (manifest, index, version, integrity) + 9 rule categories (`CORE`, `SAFETY`, `PRIVACY_SECURITY`, `PERSONALITY`, `LANGUAGE`, `VOICE`, `AI_ENGINE`, `MEMORY`, `SYSTEM`). | `40` `.hbin` files (`92` rules) | `RULES/REGISTRY/rules_integrity.hbin` (size, counts, CRCs, SHA-256). |
| `DATABASE/CONVERSATIONAL/` | 16 data/index subdirectories (`CORE`, `ALPHABET`, `VOCABULARY`, `MORPHOLOGY`, `GRAMMAR`, `SENTENCE`, `SEMANTICS`, `INTENT`, `DIALOGUE`, `CONTEXT`, `MULTILINGUAL`, `PRAGMATICS`, `RESPONSE`, `TRAINING_DATA`, `INDEX`, `SYSTEM`), plus `CACHE/`, `BACKUP/`, and `TRANSACTIONS/database.wal`. | `152` `.hbin` files (`151` indexed, `6,078` records) | `CORE/database_integrity.hbin` (size, counts, CRCs, SHA-256). |
| `config/` | `source/friday_config.jsonl`, `schema/friday_config_schema.json`, `runtime/friday.hbin`. | `1` `.hbin` file | `FileHeader` + `BlockHeader` CRC32, `DbFileType::DbConfig`, `RuntimeConfigEntry` + schema rules. |

Source datasets (`DATABASE/SOURCE_DATA/`) and source configuration (`config/source/`) are strictly separated from runtime `.hbin` binaries and are not shipped inside APK assets.

---

## 6. Integrity, Validation & Reliability Guarantees

- **CRC32 (`0xEDB88320`)**: Computed independently on FileHeader `[0..23]`, full file payload `[32..]`, and every individual `HBLK` block payload `[20..]`.
- **SHA-256 (`ComputeSha256`)**: Full-file cryptographic digest checked by `RulesManager::VerifyAllIntegrity()` and `IntegrityManager::LoadAndVerify()` against signed/sealed registry entries.
- **Write-Ahead Log (`TransactionManager`)**: Writes `BEGIN|tx_id|rel_path`, `COMMIT|tx_id`, or `ROLLBACK|tx_id` to `DATABASE/CONVERSATIONAL/TRANSACTIONS/database.wal` before and after multi-file database updates (`IncrementalImportVocabulary`, `ImportVocabularyBatch`).
- **Schema Compatibility & Migrations (`SchemaMigrationManager`)**: Validates `hbin_schema_major == 1`, supports migrating `LexicalRecord`, `MorphologyRecord`, `GrammarRecord`, and `SentencePatternRecord` V1 (`kBlockVersionV1`) blocks to V2 (`kBlockVersionV2`) and `RuntimeConfig` V1 blocks forward with deterministic defaults for newly added optional fields.

---

## 7. Runtime Usage in FRIDAY

1. **Gradle Pre-Build Sync (`app/build.gradle.kts`)**: Tasks `syncRulesToAssets`, `syncDatabaseToAssets`, and `syncConfigToAssets` mirror `RULES/`, `DATABASE/CONVERSATIONAL/`, and `config/runtime/` into `app/src/main/assets/`.
2. **Android Storage Extraction (`FridayNativeBridge.ensureInitialized`)**: On a background coroutine (`Dispatchers.IO`), assets are copied into app-private `context.filesDir`. For `friday.hbin`, extraction installs the bundled binary when missing (or upgrades older schema versions if needed) without silently clobbering valid runtime updates or corrupting active state.
3. **Native Initialization (`RuntimeCoordinator::Initialize`)**:
   - Loads `config/friday.hbin` via `ConfigManager` when supplied (falling back cleanly to validated safe defaults if absent),
   - Applies configured cache capacities (`rules_cache_capacity`, `db_cache_entries`, `db_cache_max_bytes`) and audio endpoint threshold (`vad_silence_threshold_ms`),
   - Initializes `RulesManager` (verifies all `40` `.hbin` files, pins `CRITICAL` rules into `critical_pinned_`),
   - Initializes `DatabaseManager` (verifies `DATABASE/CONVERSATIONAL/*.hbin`, loads `INDEX/global_word_index.hbin`, keeps LRU cache bounded).

---

## 8. Creating, Updating & Compiling HBIN Files

- **Rules**: Author/verify via `tools/build_rules_hbin.py` (which obeys exact `<4sHHHHIQ` + `<4sHHIII` packing) and validate with `friday_rules_tests`.
- **Conversational DB**: Edit datasets under `DATABASE/SOURCE_DATA/`, then compile via `dataset_pipeline_cli DATABASE/SOURCE_DATA DATABASE/CONVERSATIONAL` and verify with `conversational_db_tests`, `vocab_db_tests`, `morphology_db_tests`, and `grammar_db_tests`.
- **Runtime Configuration**: Edit `config/source/friday_config.jsonl`, verify against `config/schema/friday_config_schema.json`, and compile via `friday_config_cli config/source/friday_config.jsonl config/runtime/friday.hbin`, then verify with `config_tests`.

### Backward-Compatibility Rules for Developers
1. **Never** alter `kFileHeaderSize` (`32`), `kBlockHeaderSize` (`20`), magic signatures (`HBIN`/`HBLK`), or `0xEDB88320` CRC32 layout.
2. **Never** change the serialized field sequence of an existing `block_version = 1` block in place; instead, increment `block_version = 2` (or allocate a new unused `DbBlockType`) and retain V1 decoding in the codec.
3. Always recompute `header_crc32`, `payload_crc32`, block `payload_crc32`, `IndexEntry` byte offsets, and `IntegrityEntry` SHA-256 digests whenever any file changes.

---

## 9. Error Codes & Troubleshooting

Defined in `native/include/friday/core/status.hpp`:

| ErrorCode | Value | Typical HBIN Trigger | Safe Recovery Behavior |
|---|---|---|---|
| `Ok` | `0` | Valid HBIN parse/write | Normal execution continues. |
| `DecodeFailure` | `7` | Truncated header, bad `HBIN`/`HBLK` magic, truncated `Str16`, missing `eof()`. | Operation aborted cleanly; no partial state committed. |
| `StorageCorruption` | `8` | `file_size < 32`, payload length mismatch, block > `64 KiB`, trailing bytes. | Rejected; prior valid config/DB state retained. |
| `IntegrityFailed` | `9` | Header CRC32, File Payload CRC32, Block CRC32, or SHA-256 mismatch. | Fail closed (`AreCriticalRulesReady() == false` on rules corruption). |
| `SchemaIncompatible` | `10` | Unsupported `schema_major`, unsupported `block_version`, wrong `file_type`/`block_type`, invalid `schema_version`, invalid rule/config constraints. | Update/load rejected cleanly; previous valid binary preserved. |
| `NotFound` | `13` | Missing `.hbin` file or unknown `rule_id`/`record_id`. | Explicit error returned (or safe defaults for optional startup config). |
| `InvalidArgument` | `14` | `..` path traversal, `Str16 > 65535`, missing/invalid mandatory config field. | Validation fails prior to writing bytes. |
| `IoError` | `15` | Failed open/write/flush/rename of temp `.tmp`/`.wal.tmp` file. | Temp file removed; original `.hbin` untouched. |

---

## 10. Wire-Level Walkthrough Example (`friday.hbin`)

A minimal single-record `friday.hbin` file begins with:
1. Bytes `0x00..0x03`: `48 42 49 4E` (`"HBIN"`)
2. Bytes `0x04..0x07`: `01 00 00 00` (`schema_major = 1`, `schema_minor = 0`)
3. Bytes `0x08..0x0B`: `20 00 04 00` (`file_type = 0x0020 DbConfig`, `flags = 0x0004 kFlagReadOnly`)
4. Bytes `0x0C..0x0F`: `01 00 00 00` (`record_count = 1`)
5. Bytes `0x10..0x17`: `uint64` (`payload_length`, little-endian)
6. Bytes `0x18..0x1B`: `uint32` (`header_crc32` of bytes `0x00..0x17`)
7. Bytes `0x1C..0x1F`: `uint32` (`payload_crc32` of bytes `0x20..`)
8. Byte `0x20..0x33`: `48 42 4C 4B` (`"HBLK"`), `02 00` (`block_version = 2`), `01 1F` (`DbBlockType::RuntimeConfigEntry = 0x1F01`), `payload_length`, `block_crc32`, `01 00 00 00` (`block_flags = 1`)
9. Byte `0x34..`: `RuntimeConfig` V2 fields serialized via `ByteWriter` and verified end-to-end with `!r.eof()`.
