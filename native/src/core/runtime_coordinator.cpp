#include "friday/core/runtime_coordinator.hpp"

#include <sstream>

namespace friday::core {

namespace {

std::string EscapeJson(std::string_view in) {
  std::string out;
  out.reserve(in.size() + 8);
  for (unsigned char c : in) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20U) {
          out.push_back(' ');
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  return out;
}

}  // namespace

RuntimeCoordinator::RuntimeCoordinator()
    : rules_manager_(32),
      rule_enforcer_(rules_manager_),
      db_manager_(64, 256 * 1024),
      audio_pipeline_(rule_enforcer_),
      memory_engine_(rule_enforcer_),
      llm_engine_(rule_enforcer_, language_engine_),
      voice_coordinator_(std::make_unique<voice::VoiceCoordinator>(
          rule_enforcer_, memory_engine_, llm_engine_, nullptr)) {}

void RuntimeCoordinator::ApplyActiveConfigLocked() {
  const auto cfg = config_manager_.GetConfig();
  db_manager_.ConfigureCache(cfg.db_cache_entries, cfg.db_cache_max_bytes);
  audio_pipeline_.SetEndpointSilenceThresholdMs(cfg.vad_silence_threshold_ms);
}

Status RuntimeCoordinator::Initialize(const std::filesystem::path& rules_root,
                                      const std::filesystem::path& db_root,
                                      const std::filesystem::path& config_hbin_path) {
  std::lock_guard lock(mutex_);
  config_manager_.LoadWithSafeFallback(config_hbin_path);
  ApplyActiveConfigLocked();

  auto st = rules_manager_.Initialize(rules_root);
  if (!st.ok()) {
    state_ = AssistantState::Error;
    last_error_code_ = std::string(ToString(st.code));
    last_error_message_ = st.message;
    return st;
  }

  if (!db_root.empty()) {
    auto db_st = db_manager_.Initialize(db_root);
    if (!db_st.ok()) {
      state_ = AssistantState::Error;
      last_error_code_ = std::string(ToString(db_st.code));
      last_error_message_ = db_st.message;
      return db_st;
    }
    lang_pipeline_ = std::make_unique<language::LanguageUnderstandingPipeline>(db_manager_);
    auto sync_st = lang_pipeline_->SyncTokenizerWithDatabase();
    if (!sync_st.ok()) {
      state_ = AssistantState::Error;
      last_error_code_ = std::string(ToString(sync_st.code));
      last_error_message_ = sync_st.message;
      return sync_st;
    }
  }

  voice_coordinator_->SetLanguagePipeline(lang_pipeline_.get());
  if (auto vst = voice_coordinator_->Initialize(); !vst.ok()) {
    state_ = AssistantState::Error;
    last_error_code_ = std::string(ToString(vst.code));
    last_error_message_ = vst.message;
    return vst;
  }

  state_ = AssistantState::Disabled;
  last_error_code_ = "OK";
  last_error_message_.clear();
  last_rule_checked_ = "FRD-CORE-011";
  return Status::Ok();
}

Status RuntimeCoordinator::ReloadConfig(const std::filesystem::path& config_hbin_path) {
  std::lock_guard lock(mutex_);
  auto st = config_manager_.LoadFromHbin(config_hbin_path);
  if (!st.ok()) {
    last_error_code_ = std::string(ToString(st.code));
    last_error_message_ = st.message;
    return st;
  }
  ApplyActiveConfigLocked();
  return Status::Ok();
}

Status RuntimeCoordinator::SafeUpdateConfigFromJsonl(
    const std::filesystem::path& jsonl_path,
    const std::filesystem::path& target_hbin_path) {
  std::lock_guard lock(mutex_);
  auto st = config_manager_.SafeUpdateFromJsonl(jsonl_path, target_hbin_path);
  if (!st.ok()) {
    last_error_code_ = std::string(ToString(st.code));
    last_error_message_ = st.message;
    return st;
  }
  ApplyActiveConfigLocked();
  return Status::Ok();
}

Status RuntimeCoordinator::Start(bool mic_permission_granted, bool fgs_eligible) {
  std::lock_guard lock(mutex_);
  if (!rules_manager_.AreCriticalRulesReady()) {
    state_ = AssistantState::Error;
    last_error_code_ = "INTEGRITY_FAILED";
    last_error_message_ = "Critical rules registry not verified";
    return Status::Error(ErrorCode::IntegrityFailed, last_error_message_);
  }
  if (!mic_permission_granted) {
    state_ = AssistantState::PermissionRequired;
    last_error_code_ = "PERMISSION_DENIED";
    last_error_message_ = "Microphone permission required";
    return Status::Error(ErrorCode::PermissionDenied, last_error_message_);
  }
  if (!fgs_eligible) {
    state_ = AssistantState::PausedRestricted;
    last_error_code_ = "SERVICE_RESTRICTED";
    last_error_message_ = "Android foreground service start restricted";
    return Status::Error(ErrorCode::ServiceRestricted, last_error_message_);
  }

  rules::EnforcementContext sys_ctx{};
  sys_ctx.stage = rules::kStageSystemLifecycle;
  sys_ctx.target_module = "RuntimeCoordinator";
  sys_ctx.assistant_enabled = true;
  auto gate = rule_enforcer_.Evaluate(sys_ctx);
  if (!gate.ok() || !gate.value.allowed) {
    state_ = AssistantState::Error;
    last_error_code_ = "RULE_VIOLATION";
    last_error_message_ = gate.ok() ? gate.value.reason : gate.status.message;
    return Status::Error(ErrorCode::RuleViolation, last_error_message_);
  }

  audio_pipeline_.ResetSession();
  if (auto vst = voice_coordinator_->StartSession(); !vst.ok()) {
    state_ = AssistantState::Error;
    last_error_code_ = std::string(ToString(vst.code));
    last_error_message_ = vst.message;
    return vst;
  }
  state_ = AssistantState::Listening;
  last_error_code_ = "OK";
  last_error_message_.clear();
  last_rule_checked_ = "FRD-PRIV-004";
  return Status::Ok();
}

Status RuntimeCoordinator::Stop() {
  std::lock_guard lock(mutex_);
  (void)voice_coordinator_->StopSession();
  audio_pipeline_.ResetSession();
  state_ = AssistantState::Disabled;
  last_error_code_ = "OK";
  last_error_message_.clear();
  last_rule_checked_ = "FRD-PRIV-007";
  return Status::Ok();
}

void RuntimeCoordinator::SetPausedRestricted(const std::string& reason) {
  std::lock_guard lock(mutex_);
  (void)voice_coordinator_->StopSession();
  audio_pipeline_.ResetSession();
  state_ = AssistantState::PausedRestricted;
  last_error_code_ = "SERVICE_RESTRICTED";
  last_error_message_ = reason;
}

Status RuntimeCoordinator::PushAudioFrame(std::span<const std::int16_t> pcm,
                                          const audio::AudioFrameMetadata& meta) {
  bool enabled = false;
  {
    std::lock_guard lock(mutex_);
    enabled = (state_ == AssistantState::Listening || state_ == AssistantState::Speaking ||
               state_ == AssistantState::Processing);
  }
  auto st = audio_pipeline_.PushInputFrame(pcm, meta, enabled);
  if (!st.ok()) {
    std::lock_guard lock(mutex_);
    last_error_code_ = std::string(ToString(st.code));
    last_error_message_ = st.message;
    return st;
  }

  const voice::TimestampedAudioFrame vmeta{
      .timestamp_ns = meta.timestamp_ns,
      .sequence_number = meta.sequence_number,
      .sample_rate_hz = meta.sample_rate_hz,
      .channels = meta.channels,
      .sample_count = static_cast<std::uint16_t>(pcm.size()),
  };
  return voice_coordinator_->PushCaptureFrame(pcm, vmeta, enabled);
}

std::ptrdiff_t RuntimeCoordinator::PullPlaybackChunk(std::span<std::int16_t> out_pcm,
                                                       bool* playback_active_out) noexcept {
  return voice_coordinator_->PullPlaybackChunk(out_pcm, playback_active_out);
}

Status RuntimeCoordinator::SetPlaybackReference(std::span<const std::int16_t> ref_pcm,
                                                bool tts_active) {
  {
    std::lock_guard lock(mutex_);
    if (tts_active && state_ == AssistantState::Listening) {
      state_ = AssistantState::Speaking;
    } else if (!tts_active && state_ == AssistantState::Speaking) {
      state_ = AssistantState::Listening;
    }
  }
  voice_coordinator_->echo_controller().PushPlaybackReference(ref_pcm, tts_active);
  return audio_pipeline_.SetPlaybackReference(ref_pcm, tts_active);
}

Status RuntimeCoordinator::CancelSpeech() {
  (void)voice_coordinator_->CancelSpeech(false);
  std::lock_guard lock(mutex_);
  (void)audio_pipeline_.SetPlaybackReference({}, false);
  if (state_ == AssistantState::Speaking) {
    state_ = AssistantState::Listening;
  }
  last_rule_checked_ = "FRD-VOIC-011";
  return Status::Ok();
}

void RuntimeCoordinator::NotifyAudioFocusChanged(int android_focus_change) {
  // Maps Android AudioManager AUDIOFOCUS_* constants cleanly
  auto mapped = audio::AudioFocusState::Gain;
  switch (android_focus_change) {
    case 1:   // AUDIOFOCUS_GAIN
      mapped = audio::AudioFocusState::Gain;
      break;
    case -1:  // AUDIOFOCUS_LOSS
      mapped = audio::AudioFocusState::Loss;
      break;
    case -2:  // AUDIOFOCUS_LOSS_TRANSIENT
      mapped = audio::AudioFocusState::LossTransient;
      break;
    case -3:  // AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK
      mapped = audio::AudioFocusState::LossTransientCanDuck;
      break;
    default:
      break;
  }
  voice_coordinator_->NotifyAudioFocusChanged(mapped);
}

void RuntimeCoordinator::ReportAudioDeviceError(const std::string& reason) {
  voice_coordinator_->ReportAudioDeviceError(reason);
}

void RuntimeCoordinator::MarkAudioDeviceRecovered() {
  voice_coordinator_->MarkAudioDeviceRecovered();
}

Result<language::StructuredLanguageRepresentation> RuntimeCoordinator::AnalyzeUtterance(
    const std::string& utterance, const std::vector<std::string>& prior_turns) {
  std::lock_guard lock(mutex_);
  if (!lang_pipeline_) {
    return Result<language::StructuredLanguageRepresentation>::Error(
        ErrorCode::ServiceRestricted, "Conversational Knowledge Database not initialized");
  }
  return lang_pipeline_->Understand(utterance, prior_turns);
}

Result<ai_engine::GenerationResult> RuntimeCoordinator::ProcessUtterance(
    const std::string& utterance,
    const std::string& session_id,
    float stt_confidence,
    bool is_untrusted_external) {
  {
    std::lock_guard lock(mutex_);
    if (!rules_manager_.AreCriticalRulesReady()) {
      return Result<ai_engine::GenerationResult>::Error(
          ErrorCode::IntegrityFailed, "Critical rules not ready");
    }
    state_ = AssistantState::Processing;
  }

  auto ctx_res = memory_engine_.GetBoundedContext(session_id, 4);
  if (!ctx_res.ok()) {
    return Result<ai_engine::GenerationResult>::Error(ctx_res.status.code,
                                                      ctx_res.status.message);
  }

  std::optional<language::StructuredLanguageRepresentation> lang_repr;
  {
    std::lock_guard lock(mutex_);
    if (lang_pipeline_) {
      auto u_res = lang_pipeline_->Understand(utterance, ctx_res.value);
      if (u_res.ok()) {
        lang_repr = std::move(u_res.value);
      }
    }
  }

  ai_engine::GenerationRequest req{};
  req.utterance = utterance;
  req.context_turns = std::move(ctx_res.value);
  req.stt_confidence = stt_confidence;
  req.is_untrusted_external = is_untrusted_external;

  auto gen = llm_engine_.GenerateResponse(req);
  if (!gen.ok()) {
    std::lock_guard lock(mutex_);
    state_ = AssistantState::Error;
    last_error_code_ = std::string(ToString(gen.status.code));
    last_error_message_ = gen.status.message;
    return gen;
  }

  if (lang_repr.has_value() && lang_repr->is_ambiguous && !gen.value.refused &&
      !lang_repr->clarification_question.empty()) {
    gen.value.response_text = lang_repr->clarification_question;
    gen.value.clarification_asked = true;
  }

  if (lang_repr.has_value() && lang_pipeline_ && !gen.value.refused) {
    (void)lang_pipeline_->ValidateCandidateResponse(*lang_repr, gen.value.response_text);
  }

  if (!gen.value.refused) {
    (void)memory_engine_.RecordTurn(session_id, utterance, gen.value.response_text, true);
  }

  {
    std::lock_guard lock(mutex_);
    last_rule_checked_ = gen.value.enforcement_rule_id;
    state_ = AssistantState::Listening;
  }
  return gen;
}

std::string RuntimeCoordinator::InspectKnowledgeJson(const std::string& mode,
                                                     const std::string& query) {
  std::lock_guard lock(mutex_);
  if (!lang_pipeline_) {
    return "{\"error\":\"DB_NOT_INITIALIZED\"}";
  }

  std::ostringstream oss;
  if (mode == "VOCABULARY") {
    auto res = query.empty() ? lang_pipeline_->vocabulary_manager().GetByLanguage("en", 24)
                             : lang_pipeline_->vocabulary_manager().LookupWord(query);
    if (!res.ok()) return "{\"items\":[]}";
    oss << "{\"mode\":\"VOCABULARY\",\"items\":[";
    bool first = true;
    for (const auto& v : res.value) {
      if (!first) oss << ",";
      first = false;
      const std::string& meaning =
          !v.primary_meaning.empty()
              ? v.primary_meaning
              : (v.senses.empty() ? "" : v.senses.front().definition);
      oss << "{\"id\":\"" << EscapeJson(v.word_id) << "\","
          << "\"canonical\":\"" << EscapeJson(v.canonical) << "\","
          << "\"language\":\"" << EscapeJson(v.language) << "\","
          << "\"script\":\"" << EscapeJson(v.script) << "\","
          << "\"pos\":\"" << EscapeJson(v.pos) << "\","
          << "\"senseCount\":" << v.senses.size() << ","
          << "\"primaryMeaning\":\"" << EscapeJson(meaning) << "\","
          << "\"verified\":" << (v.verified ? "true" : "false") << "}";
    }
    oss << "]}";
    return oss.str();
  }

  if (mode == "GRAMMAR") {
    const std::string lang = query.empty() ? "hi" : query;
    auto res = lang_pipeline_->grammar_manager().GetRulesForLanguage(lang);
    if (!res.ok()) return "{\"items\":[]}";
    oss << "{\"mode\":\"GRAMMAR\",\"language\":\"" << EscapeJson(lang) << "\",\"items\":[";
    bool first = true;
    for (std::size_t i = 0; i < res.value.size() && i < 12; ++i) {
      const auto& g = res.value[i];
      if (!first) oss << ",";
      first = false;
      oss << "{\"id\":\"" << EscapeJson(g.grammar_id) << "\","
          << "\"category\":\"" << EscapeJson(g.category) << "\","
          << "\"title\":\"" << EscapeJson(g.title) << "\","
          << "\"positive\":\"" << EscapeJson(g.positive_example) << "\","
          << "\"negative\":\"" << EscapeJson(g.negative_example) << "\"}";
    }
    oss << "]}";
    return oss.str();
  }

  if (mode == "SEMANTICS") {
    auto res = query.empty() ? lang_pipeline_->semantic_manager().GetByRelationType("polysemy")
                             : lang_pipeline_->semantic_manager().LookupTerm(query);
    if (!res.ok()) return "{\"items\":[]}";
    oss << "{\"mode\":\"SEMANTICS\",\"items\":[";
    bool first = true;
    for (const auto& s : res.value) {
      if (!first) oss << ",";
      first = false;
      oss << "{\"id\":\"" << EscapeJson(s.semantic_id) << "\","
          << "\"relation\":\"" << EscapeJson(s.relation_type) << "\","
          << "\"source\":\"" << EscapeJson(s.source_term) << "\","
          << "\"target\":\"" << EscapeJson(s.target_term) << "\","
          << "\"interchangeable\":" << (s.interchangeable ? "true" : "false") << ","
          << "\"explanation\":\"" << EscapeJson(s.explanation) << "\"}";
    }
    oss << "]}";
    return oss.str();
  }

  if (mode == "DIALOGUE") {
    const std::string cid = query.empty() ? "DLG-HI-001" : query;
    auto res = lang_pipeline_->dialogue_manager().GetConversation(cid);
    if (!res.ok()) return "{\"items\":[]}";
    oss << "{\"mode\":\"DIALOGUE\",\"conversationId\":\"" << EscapeJson(cid) << "\",\"items\":[";
    bool first = true;
    for (const auto& t : res.value) {
      if (!first) oss << ",";
      first = false;
      oss << "{\"turn\":" << t.turn_id << ","
          << "\"role\":\"" << EscapeJson(t.speaker_role) << "\","
          << "\"text\":\"" << EscapeJson(t.original_text) << "\","
          << "\"intent\":\"" << EscapeJson(t.intent) << "\","
          << "\"synthetic\":" << (t.is_synthetic ? "true" : "false") << "}";
    }
    oss << "]}";
    return oss.str();
  }

  if (mode == "MULTILINGUAL") {
    auto res = query.empty() ? lang_pipeline_->multilingual_manager().GetAllMappings()
                             : lang_pipeline_->multilingual_manager().FindConceptEquivalents(query);
    if (!res.ok()) return "{\"items\":[]}";
    oss << "{\"mode\":\"MULTILINGUAL\",\"items\":[";
    bool first = true;
    for (const auto& m : res.value) {
      if (!first) oss << ",";
      first = false;
      oss << "{\"id\":\"" << EscapeJson(m.multi_id) << "\","
          << "\"kind\":\"" << EscapeJson(m.record_kind) << "\","
          << "\"concept\":\"" << EscapeJson(m.concept_id) << "\","
          << "\"en\":\"" << EscapeJson(m.english_text) << "\","
          << "\"hi\":\"" << EscapeJson(m.hindi_devanagari) << "\","
          << "\"hinglish\":\"" << EscapeJson(m.hinglish_roman) << "\"}";
    }
    oss << "]}";
    return oss.str();
  }

  // Default: Section 19 PIPELINE analysis on `query`
  auto ana = lang_pipeline_->Understand(query);
  if (!ana.ok()) return "{\"error\":\"ANALYSIS_FAILED\"}";
  const auto& r = ana.value;
  oss << "{\"mode\":\"PIPELINE\","
      << "\"original\":\"" << EscapeJson(r.original_text) << "\","
      << "\"normalized\":\"" << EscapeJson(r.normalized_text) << "\","
      << "\"language\":\"" << EscapeJson(r.language_tag) << "\","
      << "\"script\":\"" << tokenizer::UnicodeProcessor::ScriptName(r.script_type) << "\","
      << "\"graphemeCount\":" << r.graphemes.size() << ","
      << "\"tokenCount\":" << r.tokenization.tokens.size() << ","
      << "\"vocabVersion\":\"" << EscapeJson(r.tokenization.vocab_version) << "\","
      << "\"lexMatches\":" << r.lexical_matches.size() << ","
      << "\"morphMatches\":" << r.morphology_analyses.size() << ","
      << "\"semanticMatches\":" << r.semantic_relations.size() << ","
      << "\"intent\":\""
      << EscapeJson(r.detected_intent ? r.detected_intent->intent_name : "unknown") << "\","
      << "\"ambiguous\":" << (r.is_ambiguous ? "true" : "false") << ","
      << "\"clarification\":\"" << EscapeJson(r.clarification_question) << "\","
      << "\"unknownFallback\":" << (r.used_unknown_word_fallback ? "true" : "false") << "}";
  return oss.str();
}

RuntimeSnapshot RuntimeCoordinator::GetSnapshot() const {
  std::lock_guard lock(mutex_);
  const auto reg_stats = rules_manager_.GetStats();
  const auto db_stats = db_manager_.GetStats();
  const auto audio_stats = audio_pipeline_.GetStatus();
  const auto v_stats = voice_coordinator_->GetStats();
  const auto cfg_status = config_manager_.GetStatus();
  return RuntimeSnapshot{
      .state = state_,
      .voice_state = v_stats.voice_state,
      .rules_ready = reg_stats.initialized && reg_stats.critical_rules_loaded,
      .integrity_verified = reg_stats.integrity_verified,
      .total_rules = reg_stats.total_indexed_rules,
      .cached_rules = reg_stats.cached_rules_count,
      .ruleset_version = reg_stats.ruleset_version,
      .db_ready = db_stats.initialized,
      .db_integrity_verified = db_stats.integrity_verified,
      .db_indexed_records = db_stats.total_indexed_records,
      .db_cache_entries = db_stats.cache_entries,
      .db_cache_capacity = db_stats.cache_capacity,
      .db_ram_bytes = db_stats.estimated_ram_bytes,
      .db_version = db_stats.db_version,
      .last_error_code = last_error_code_,
      .last_error_message = last_error_message_,
      .frames_processed = std::max(audio_stats.frames_processed, v_stats.capture_frames_pushed),
      .dropped_frames = audio_stats.dropped_frames + v_stats.capture_frames_dropped,
      .responses_spoken = v_stats.responses_spoken,
      .barge_in_count = v_stats.barge_in_count,
      .vad_speech_active = v_stats.vad_active || audio_stats.vad_speech_active,
      .tts_active = v_stats.tts_active || audio_stats.tts_active,
      .last_rule_checked = last_rule_checked_,
      .config_loaded = cfg_status.loaded_from_hbin,
      .config_using_defaults = cfg_status.using_safe_defaults,
      .config_version = cfg_status.version,
  };
}

}  // namespace friday::core
