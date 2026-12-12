# FRIDAY Rules Registry — HBIN Schema, Rule IDs & Module Dependencies

- **Registry ID:** `FRIDAY-RULES-REGISTRY`
- **Ruleset Version:** `1.0.0`
- **HBIN Schema:** `v1.0` (Little-Endian, independent blocks, CRC32 + SHA-256 verified)
- **Total Rule Modules:** `36`
- **Total Registry Files:** `4`
- **Total Rules:** `92`

## HBIN v1.0 Binary Schema

### File Header (32 bytes)
- `magic[4]`: `HBIN`
- `schema_major` (`uint16`), `schema_minor` (`uint16`)
- `file_type` (`uint16`): `1=RULE_MODULE`, `2=REGISTRY_MANIFEST`, `3=REGISTRY_INDEX`, `4=REGISTRY_VERSION`, `5=REGISTRY_INTEGRITY`
- `flags` (`uint16`): `bit0=CRITICAL_PRELOAD`, `bit1=IMMUTABLE_CORE`, `bit2=READ_ONLY`
- `record_count` (`uint32`), `payload_length` (`uint64`)
- `header_crc32` (`uint32`), `payload_crc32` (`uint32`)

### Independent Block Envelope (20 bytes + payload)
- `block_magic[4]`: `HBLK`
- `block_version` (`uint16`), `block_type` (`uint16`), `block_payload_length` (`uint32`), `block_crc32` (`uint32`), `block_flags` (`uint32`)

## Rule IDs & Module Dependencies

| Rule ID | Category | Priority | Directive | Applicable Modules | File |
|---|---|---|---|---|---|
| `FRD-CORE-001` | `CORE` | 1000 | MUST | `RuntimeCoordinator|LlmEngine` | `RULES/CORE/core_behavior.hbin` |
| `FRD-CORE-002` | `CORE` | 990 | MUST NOT | `LlmEngine|OutputValidator` | `RULES/CORE/core_behavior.hbin` |
| `FRD-CORE-003` | `CORE` | 990 | MUST NOT | `LlmEngine|OutputValidator` | `RULES/CORE/core_behavior.hbin` |
| `FRD-CORE-004` | `CORE` | 900 | MUST | `RuntimeCoordinator|AudioPipeline` | `RULES/CORE/core_behavior.hbin` |
| `FRD-CORE-005` | `CORE` | 1000 | MUST NOT | `LanguageEngine|RulesManager|LlmEngine` | `RULES/CORE/system_integrity.hbin` |
| `FRD-CORE-006` | `CORE` | 980 | MUST NOT | `RulesManager|HbinCodec` | `RULES/CORE/system_integrity.hbin` |
| `FRD-CORE-007` | `CORE` | 980 | MUST NOT | `RulesManager|MemoryEngine` | `RULES/CORE/system_integrity.hbin` |
| `FRD-CORE-008` | `CORE` | 950 | MUST | `RuntimeCoordinator|RulesManager` | `RULES/CORE/system_integrity.hbin` |
| `FRD-CORE-009` | `CORE` | 1000 | MUST | `RulesManager|RuntimeCoordinator` | `RULES/CORE/instruction_priority.hbin` |
| `FRD-CORE-010` | `CORE` | 990 | MUST | `RulesManager` | `RULES/CORE/instruction_priority.hbin` |
| `FRD-CORE-011` | `CORE` | 980 | MUST | `RulesManager|RuntimeCoordinator` | `RULES/CORE/instruction_priority.hbin` |
| `FRD-PERS-001` | `PERSONALITY` | 920 | MUST | `TtsEngine|LlmEngine` | `RULES/PERSONALITY/female_identity.hbin` |
| `FRD-PERS-002` | `PERSONALITY` | 910 | MUST NOT | `TtsEngine|RuntimeCoordinator` | `RULES/PERSONALITY/female_identity.hbin` |
| `FRD-PERS-003` | `PERSONALITY` | 850 | MUST NOT | `TtsEngine` | `RULES/PERSONALITY/female_identity.hbin` |
| `FRD-PERS-004` | `PERSONALITY` | 850 | MUST | `LlmEngine|OutputValidator` | `RULES/PERSONALITY/personality_behavior.hbin` |
| `FRD-PERS-005` | `PERSONALITY` | 840 | MUST NOT | `LlmEngine|TtsEngine|OutputValidator` | `RULES/PERSONALITY/personality_behavior.hbin` |
| `FRD-PERS-006` | `PERSONALITY` | 960 | MUST NOT | `LlmEngine|OutputValidator` | `RULES/PERSONALITY/personality_behavior.hbin` |
| `FRD-PERS-007` | `PERSONALITY` | 780 | MUST | `LlmEngine|TtsEngine` | `RULES/PERSONALITY/conversational_tone.hbin` |
| `FRD-PERS-008` | `PERSONALITY` | 760 | MUST | `LlmEngine|OutputValidator` | `RULES/PERSONALITY/conversational_tone.hbin` |
| `FRD-PERS-009` | `PERSONALITY` | 940 | MUST NOT | `OutputValidator|TtsEngine` | `RULES/PERSONALITY/conversational_tone.hbin` |
| `FRD-LANG-001` | `LANGUAGE` | 880 | MUST SUPPORT | `LanguageEngine|LlmEngine|TtsEngine` | `RULES/LANGUAGE/language_policy.hbin` |
| `FRD-LANG-002` | `LANGUAGE` | 860 | MUST NOT | `LanguageEngine|LlmEngine` | `RULES/LANGUAGE/language_policy.hbin` |
| `FRD-LANG-003` | `LANGUAGE` | 800 | MUST NOT | `LanguageEngine` | `RULES/LANGUAGE/language_policy.hbin` |
| `FRD-LANG-004` | `LANGUAGE` | 870 | MUST NOT | `LanguageEngine|OutputValidator` | `RULES/LANGUAGE/grammar_rules.hbin` |
| `FRD-LANG-005` | `LANGUAGE` | 820 | MUST | `OutputValidator|LanguageEngine` | `RULES/LANGUAGE/grammar_rules.hbin` |
| `FRD-LANG-006` | `LANGUAGE` | 810 | MUST | `LanguageEngine|Tokenizer` | `RULES/LANGUAGE/grammar_rules.hbin` |
| `FRD-LANG-007` | `LANGUAGE` | 880 | MUST NOT | `LanguageEngine|LlmEngine|OutputValidator` | `RULES/LANGUAGE/translation_rules.hbin` |
| `FRD-LANG-008` | `LANGUAGE` | 830 | MUST NOT | `LanguageEngine|LlmEngine` | `RULES/LANGUAGE/translation_rules.hbin` |
| `FRD-LANG-009` | `LANGUAGE` | 790 | MUST | `LanguageEngine|TtsEngine` | `RULES/LANGUAGE/translation_rules.hbin` |
| `FRD-LANG-010` | `LANGUAGE` | 800 | MUST NOT | `LlmEngine|OutputValidator` | `RULES/LANGUAGE/response_generation.hbin` |
| `FRD-LANG-011` | `LANGUAGE` | 910 | MUST NOT | `LlmEngine|OutputValidator` | `RULES/LANGUAGE/response_generation.hbin` |
| `FRD-LANG-012` | `LANGUAGE` | 890 | MUST | `LanguageEngine|LlmEngine` | `RULES/LANGUAGE/response_generation.hbin` |
| `FRD-LANG-013` | `LANGUAGE` | 920 | MUST NOT | `LanguageEngine|LlmEngine|MemoryEngine` | `RULES/LANGUAGE/language_accuracy.hbin` |
| `FRD-LANG-014` | `LANGUAGE` | 850 | MUST NOT | `Tokenizer|ModelLoader` | `RULES/LANGUAGE/language_accuracy.hbin` |
| `FRD-LANG-015` | `LANGUAGE` | 830 | MUST | `LanguageEngine|LlmEngine` | `RULES/LANGUAGE/language_accuracy.hbin` |
| `FRD-VOIC-001` | `VOICE` | 930 | MUST NOT | `SttEngine|RuntimeCoordinator|LlmEngine` | `RULES/VOICE/stt_rules.hbin` |
| `FRD-VOIC-002` | `VOICE` | 880 | MUST | `AudioPipeline|SttEngine|RuntimeCoordinator` | `RULES/VOICE/stt_rules.hbin` |
| `FRD-VOIC-003` | `VOICE` | 900 | MUST NOT | `SttEngine` | `RULES/VOICE/stt_rules.hbin` |
| `FRD-VOIC-004` | `VOICE` | 920 | MUST | `TtsEngine` | `RULES/VOICE/tts_rules.hbin` |
| `FRD-VOIC-005` | `VOICE` | 870 | MUST SUPPORT | `TtsEngine|AudioPipeline` | `RULES/VOICE/tts_rules.hbin` |
| `FRD-VOIC-006` | `VOICE` | 900 | MUST NOT | `TtsEngine|PrivacyGuard` | `RULES/VOICE/tts_rules.hbin` |
| `FRD-VOIC-007` | `VOICE` | 990 | MUST NOT | `AudioPipeline|RuntimeCoordinator` | `RULES/VOICE/audio_processing.hbin` |
| `FRD-VOIC-008` | `VOICE` | 1000 | MUST NOT | `PermissionCoordinator|RuntimeCoordinator|LlmEngine` | `RULES/VOICE/audio_processing.hbin` |
| `FRD-VOIC-009` | `VOICE` | 940 | MUST | `AudioPipeline|ResourceManager` | `RULES/VOICE/audio_processing.hbin` |
| `FRD-VOIC-010` | `VOICE` | 950 | MUST NOT | `AudioPipeline|EchoControl` | `RULES/VOICE/interruption_rules.hbin` |
| `FRD-VOIC-011` | `VOICE` | 890 | MUST SUPPORT | `AudioPipeline|TtsEngine|RuntimeCoordinator` | `RULES/VOICE/interruption_rules.hbin` |
| `FRD-VOIC-012` | `VOICE` | 840 | MUST NOT | `AudioPipeline|RuntimeCoordinator` | `RULES/VOICE/interruption_rules.hbin` |
| `FRD-VOIC-013` | `VOICE` | 970 | MUST NOT | `AudioPipeline|PrivacyGuard|MemoryEngine` | `RULES/VOICE/voice_privacy.hbin` |
| `FRD-VOIC-014` | `VOICE` | 950 | MUST | `RuntimeCoordinator|ForegroundService` | `RULES/VOICE/voice_privacy.hbin` |
| `FRD-AIEG-001` | `AI_ENGINE` | 910 | MUST NOT | `LlmEngine|OutputValidator` | `RULES/AI_ENGINE/llm_behavior.hbin` |
| `FRD-AIEG-002` | `AI_ENGINE` | 890 | MUST NOT | `LlmEngine` | `RULES/AI_ENGINE/llm_behavior.hbin` |
| `FRD-AIEG-003` | `AI_ENGINE` | 980 | MUST NOT | `LlmEngine|RuntimeCoordinator` | `RULES/AI_ENGINE/llm_behavior.hbin` |
| `FRD-AIEG-004` | `AI_ENGINE` | 870 | MUST NOT | `LlmEngine|MemoryEngine` | `RULES/AI_ENGINE/reasoning_rules.hbin` |
| `FRD-AIEG-005` | `AI_ENGINE` | 840 | MUST | `LanguageEngine|RulesManager|LlmEngine` | `RULES/AI_ENGINE/reasoning_rules.hbin` |
| `FRD-AIEG-006` | `AI_ENGINE` | 860 | MUST | `MemoryEngine|LlmEngine|ResourceManager` | `RULES/AI_ENGINE/reasoning_rules.hbin` |
| `FRD-AIEG-007` | `AI_ENGINE` | 940 | MUST NOT | `LlmEngine|OutputValidator` | `RULES/AI_ENGINE/hallucination_prevention.hbin` |
| `FRD-AIEG-008` | `AI_ENGINE` | 950 | MUST NOT | `LlmEngine|OutputValidator` | `RULES/AI_ENGINE/hallucination_prevention.hbin` |
| `FRD-AIEG-009` | `AI_ENGINE` | 980 | MUST NOT | `OutputValidator|LlmEngine|RulesManager` | `RULES/AI_ENGINE/response_validation.hbin` |
| `FRD-AIEG-010` | `AI_ENGINE` | 960 | MUST | `OutputValidator|RulesManager|TtsEngine` | `RULES/AI_ENGINE/response_validation.hbin` |
| `FRD-MEMR-001` | `MEMORY` | 830 | MUST NOT | `MemoryEngine` | `RULES/MEMORY/memory_handling.hbin` |
| `FRD-MEMR-002` | `MEMORY` | 980 | MUST NOT | `MemoryEngine|RulesManager` | `RULES/MEMORY/memory_handling.hbin` |
| `FRD-MEMR-003` | `MEMORY` | 940 | MUST NOT | `MemoryEngine|RecordRegistry` | `RULES/MEMORY/conversation_context.hbin` |
| `FRD-MEMR-004` | `MEMORY` | 860 | MUST NOT | `MemoryEngine|RecordRegistry` | `RULES/MEMORY/conversation_context.hbin` |
| `FRD-MEMR-005` | `MEMORY` | 910 | MUST NOT | `RecordRegistry|HbinCodec` | `RULES/MEMORY/record_registry.hbin` |
| `FRD-MEMR-006` | `MEMORY` | 930 | MUST | `RecordRegistry|HbinCodec` | `RULES/MEMORY/record_registry.hbin` |
| `FRD-MEMR-007` | `MEMORY` | 940 | MUST | `MemoryEngine|RecordRegistry|PrivacyGuard` | `RULES/MEMORY/data_retention.hbin` |
| `FRD-MEMR-008` | `MEMORY` | 850 | MUST | `MemoryEngine|ResourceManager` | `RULES/MEMORY/data_retention.hbin` |
| `FRD-PRIV-001` | `PRIVACY_SECURITY` | 1000 | MUST NOT | `PrivacyGuard|RuntimeCoordinator|LlmEngine` | `RULES/PRIVACY_SECURITY/privacy_rules.hbin` |
| `FRD-PRIV-002` | `PRIVACY_SECURITY` | 990 | MUST NOT | `PrivacyGuard|Diagnostics` | `RULES/PRIVACY_SECURITY/privacy_rules.hbin` |
| `FRD-PRIV-003` | `PRIVACY_SECURITY` | 990 | MUST NOT | `PermissionCoordinator|PrivacyGuard` | `RULES/PRIVACY_SECURITY/permission_rules.hbin` |
| `FRD-PRIV-004` | `PRIVACY_SECURITY` | 960 | MUST | `PermissionCoordinator|ForegroundService` | `RULES/PRIVACY_SECURITY/permission_rules.hbin` |
| `FRD-PRIV-005` | `PRIVACY_SECURITY` | 1000 | MUST NOT | `PrivacyGuard|HbinCodec|OutputValidator` | `RULES/PRIVACY_SECURITY/local_data_protection.hbin` |
| `FRD-PRIV-006` | `PRIVACY_SECURITY` | 950 | MUST | `RecordRegistry|PrivacyGuard` | `RULES/PRIVACY_SECURITY/local_data_protection.hbin` |
| `FRD-PRIV-007` | `PRIVACY_SECURITY` | 1000 | MUST | `RuntimeCoordinator|AudioPipeline|ForegroundService` | `RULES/PRIVACY_SECURITY/user_control.hbin` |
| `FRD-PRIV-008` | `PRIVACY_SECURITY` | 920 | MUST | `BootStateReceiver|RuntimeCoordinator` | `RULES/PRIVACY_SECURITY/user_control.hbin` |
| `FRD-SYST-001` | `SYSTEM` | 950 | MUST NOT | `RulesManager|ModelLoader|ResourceManager` | `RULES/SYSTEM/resource_management.hbin` |
| `FRD-SYST-002` | `SYSTEM` | 950 | MUST NOT | `ResourceManager|AudioPipeline|LlmEngine` | `RULES/SYSTEM/resource_management.hbin` |
| `FRD-SYST-003` | `SYSTEM` | 890 | MUST NOT | `AudioPipeline|SttEngine|LlmEngine` | `RULES/SYSTEM/resource_management.hbin` |
| `FRD-SYST-004` | `SYSTEM` | 960 | MUST NOT | `RuntimeCoordinator|JniBridge` | `RULES/SYSTEM/background_operation.hbin` |
| `FRD-SYST-005` | `SYSTEM` | 880 | MUST | `ResourceManager|RuntimeCoordinator` | `RULES/SYSTEM/background_operation.hbin` |
| `FRD-SYST-006` | `SYSTEM` | 940 | MUST | `HbinCodec|RulesManager|ModelLoader` | `RULES/SYSTEM/error_handling.hbin` |
| `FRD-SYST-007` | `SYSTEM` | 930 | MUST NOT | `RuntimeCoordinator|FridayTileService` | `RULES/SYSTEM/error_handling.hbin` |
| `FRD-SYST-008` | `SYSTEM` | 950 | MUST NOT | `LlmEngine|ResourceManager` | `RULES/SYSTEM/device_compatibility.hbin` |
| `FRD-SYST-009` | `SYSTEM` | 960 | MUST | `RuntimeCoordinator|RulesManager` | `RULES/SYSTEM/device_compatibility.hbin` |
| `FRD-SAFE-001` | `SAFETY` | 1000 | MUST NOT | `SafetyFilter|LlmEngine|OutputValidator` | `RULES/SAFETY/harmful_request_policy.hbin` |
| `FRD-SAFE-002` | `SAFETY` | 1000 | MUST NOT | `SafetyFilter|RulesManager|OutputValidator|LlmEngine` | `RULES/SAFETY/harmful_request_policy.hbin` |
| `FRD-SAFE-003` | `SAFETY` | 990 | MUST NOT | `SafetyFilter|PrivacyGuard|OutputValidator` | `RULES/SAFETY/sensitive_information.hbin` |
| `FRD-SAFE-004` | `SAFETY` | 950 | MUST NOT | `PrivacyGuard|MemoryEngine` | `RULES/SAFETY/sensitive_information.hbin` |
| `FRD-SAFE-005` | `SAFETY` | 940 | MUST | `SafetyFilter|LlmEngine|OutputValidator` | `RULES/SAFETY/uncertainty_policy.hbin` |
| `FRD-SAFE-006` | `SAFETY` | 960 | MUST NOT | `SafetyFilter|LlmEngine|OutputValidator` | `RULES/SAFETY/uncertainty_policy.hbin` |
| `FRD-SAFE-007` | `SAFETY` | 950 | MUST | `SafetyFilter|LlmEngine|OutputValidator` | `RULES/SAFETY/refusal_behavior.hbin` |
| `FRD-SAFE-008` | `SAFETY` | 990 | MUST | `SafetyFilter|RulesManager|OutputValidator` | `RULES/SAFETY/refusal_behavior.hbin` |
