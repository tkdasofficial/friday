#include "friday/voice/voice_coordinator.hpp"

#include <algorithm>
#include <chrono>

namespace friday::voice {

VoiceCoordinator::VoiceCoordinator(rules::RuleEnforcer& enforcer,
                                   memory::MemoryEngine& memory_engine,
                                   ai_engine::LlmEngine& llm_engine,
                                   language::LanguageUnderstandingPipeline* lang_pipeline)
    : enforcer_(enforcer),
      memory_engine_(memory_engine),
      llm_engine_(llm_engine),
      lang_pipeline_(lang_pipeline),
      capture_ring_(16000U * 8U),
      output_(16000U * 2U),
      worker_mic_buf_(320U, 0),
      worker_clean_buf_(320U, 0),
      worker_tts_buf_(640U, 0) {}

VoiceCoordinator::~VoiceCoordinator() {
  (void)StopSession();
}

void VoiceCoordinator::SetLanguagePipeline(language::LanguageUnderstandingPipeline* lang_pipeline) {
  std::lock_guard lock(lifecycle_mutex_);
  lang_pipeline_ = lang_pipeline;
  if (initialized_.load()) {
    (void)stt_.Initialize(lang_pipeline_);
  }
}

core::Status VoiceCoordinator::Initialize() {
  std::lock_guard lock(lifecycle_mutex_);
  auto st = stt_.Initialize(lang_pipeline_);
  if (!st.ok()) {
    return st;
  }
  echo_.Reset();
  output_.Reset();
  capture_ring_.Clear();
  state_machine_.ForceResetToIdle();
  initialized_.store(true);
  return core::Status::Ok();
}

core::Status VoiceCoordinator::StartSession() {
  std::lock_guard lock(lifecycle_mutex_);
  if (!initialized_.load()) {
    auto st = stt_.Initialize(lang_pipeline_);
    if (!st.ok()) {
      return st;
    }
    initialized_.store(true);
  }
  if (session_active_.load()) {
    return core::Status::Ok();
  }

  capture_ring_.Clear();
  echo_.Reset();
  output_.Reset();
  stt_.ResetSession();
  tts_.Reset();
  has_seq_ = false;
  last_error_.clear();

  (void)state_machine_.TransitionTo(VoiceState::Listening);
  session_active_.store(true);
  worker_running_.store(true);
  worker_thread_ = std::thread(&VoiceCoordinator::WorkerLoop, this);
  return core::Status::Ok();
}

core::Status VoiceCoordinator::StopSession() {
  worker_running_.store(false);
  session_active_.store(false);
  wake_cv_.notify_all();
  if (worker_thread_.joinable()) {
    worker_thread_.join();
  }

  std::lock_guard lock(lifecycle_mutex_);
  tts_.Cancel();
  output_.CancelAndFlush(false);
  capture_ring_.Clear();
  echo_.Reset();
  stt_.ResetSession();
  state_machine_.ForceResetToIdle();
  return core::Status::Ok();
}

core::Status VoiceCoordinator::PushCaptureFrame(std::span<const std::int16_t> pcm,
                                                const TimestampedAudioFrame& meta,
                                                bool assistant_enabled) {
  // Enforce privacy & voice rules (FRD-VOIC-007: never process mic when disabled)
  rules::EnforcementContext ctx{};
  ctx.stage = rules::kStageVoicePipeline;
  ctx.target_module = "VoiceCoordinator";
  ctx.assistant_enabled = assistant_enabled;
  ctx.mic_enabled = true;
  auto gate = enforcer_.Evaluate(ctx);
  if (!gate.ok()) {
    return gate.status;
  }
  if (!gate.value.allowed) {
    return core::Status::Error(core::ErrorCode::RuleViolation, gate.value.reason);
  }

  if (auto fmt = session_mgr_.ValidateCaptureFormat(meta.sample_rate_hz, meta.channels);
      !fmt.ok()) {
    return fmt;
  }
  if (!session_mgr_.IsCaptureAllowedByFocus()) {
    return core::Status::Ok();
  }

  if (has_seq_ && meta.sequence_number > last_seq_ + 1U) {
    frames_dropped_.fetch_add(meta.sequence_number - last_seq_ - 1U);
  }
  has_seq_ = true;
  last_seq_ = meta.sequence_number;

  // Real-time audio callback must never allocate or run heavy STT inference:
  (void)capture_ring_.Push(pcm);
  frames_pushed_.fetch_add(1U);
  wake_cv_.notify_one();
  return core::Status::Ok();
}

std::ptrdiff_t VoiceCoordinator::PullPlaybackChunk(std::span<std::int16_t> out_pcm,
                                                   bool* playback_active_out) noexcept {
  if (!session_mgr_.IsPlaybackAllowedByFocus()) {
    if (playback_active_out) *playback_active_out = false;
    return 0;
  }

  bool active = false;
  const std::ptrdiff_t pulled = output_.PullChunk(out_pcm, &active);
  if (pulled > 0) {
    const float scale = session_mgr_.PlaybackGainScale();
    if (scale < 0.99F) {
      for (std::ptrdiff_t i = 0; i < pulled; ++i) {
        out_pcm[static_cast<std::size_t>(i)] =
            static_cast<std::int16_t>(static_cast<float>(out_pcm[static_cast<std::size_t>(i)]) * scale);
      }
    }
    echo_.PushPlaybackReference(
        std::span<const std::int16_t>(out_pcm.data(), static_cast<std::size_t>(pulled)), true);
  } else if (pulled < 0) {
    echo_.PushPlaybackReference({}, false);
  } else if (!active && state_machine_.state() == VoiceState::Speaking) {
    echo_.PushPlaybackReference({}, false);
    (void)state_machine_.TransitionTo(VoiceState::Listening);
  }

  if (playback_active_out) {
    *playback_active_out = active;
  }
  return pulled;
}

core::Status VoiceCoordinator::CancelSpeech(bool due_to_barge_in) {
  tts_.Cancel();
  output_.CancelAndFlush(due_to_barge_in);
  echo_.PushPlaybackReference({}, false);

  if (due_to_barge_in) {
    barge_in_count_.fetch_add(1U);
    (void)state_machine_.TransitionTo(VoiceState::Interrupted);
    (void)state_machine_.TransitionTo(VoiceState::SpeechDetected);
  } else if (session_active_.load()) {
    (void)state_machine_.TransitionTo(VoiceState::Listening);
  } else {
    state_machine_.ForceResetToIdle();
  }
  return core::Status::Ok();
}

void VoiceCoordinator::NotifyAudioFocusChanged(audio::AudioFocusState focus_state) {
  session_mgr_.SetFocusState(focus_state);
  if (focus_state == audio::AudioFocusState::Loss ||
      focus_state == audio::AudioFocusState::LossTransient) {
    (void)CancelSpeech(false);
    (void)state_machine_.TransitionTo(VoiceState::Recovering);
  } else if (focus_state == audio::AudioFocusState::Gain && session_active_.load() &&
             state_machine_.state() == VoiceState::Recovering) {
    (void)state_machine_.TransitionTo(VoiceState::Listening);
  }
}

void VoiceCoordinator::ReportAudioDeviceError(std::string_view reason) {
  session_mgr_.ReportDeviceError(reason);
  last_error_ = std::string(reason);
  (void)CancelSpeech(false);
  (void)state_machine_.TransitionTo(VoiceState::Recovering);
}

void VoiceCoordinator::MarkAudioDeviceRecovered() {
  session_mgr_.MarkRecovered();
  last_error_.clear();
  if (session_active_.load()) {
    (void)state_machine_.TransitionTo(VoiceState::Listening);
  }
}

core::Status VoiceCoordinator::SpeakInternalResponse(std::string_view text,
                                                    language::LanguageCode lang,
                                                    std::string_view prosody_hint) {
  auto st = state_machine_.TransitionTo(VoiceState::Synthesizing);
  if (!st.ok()) {
    state_machine_.ForceResetToIdle();
    (void)state_machine_.TransitionTo(VoiceState::Listening);
    (void)state_machine_.TransitionTo(VoiceState::Synthesizing);
  }

  auto begin_st = tts_.BeginUtterance(text, lang, prosody_hint);
  if (!begin_st.ok()) {
    (void)state_machine_.TransitionTo(VoiceState::Listening);
    return begin_st;
  }

  output_.MarkStreamStarted();
  (void)state_machine_.TransitionTo(VoiceState::Speaking);
  responses_spoken_.fetch_add(1U);
  PumpTtsSynthesis();
  wake_cv_.notify_one();
  return core::Status::Ok();
}

void VoiceCoordinator::PumpTtsSynthesis() {
  if (!tts_.IsActive()) {
    if (output_.IsStreamActive() && !output_.HasQueuedSamples()) {
      output_.MarkEndOfUtterance();
      if (state_machine_.state() == VoiceState::Speaking) {
        (void)state_machine_.TransitionTo(VoiceState::Listening);
      }
    }
    return;
  }

  while (tts_.IsActive() && output_.AvailableSpace() >= worker_tts_buf_.size()) {
    bool finished = false;
    const std::size_t n = tts_.SynthesizeNextChunk(worker_tts_buf_, &finished);
    if (n > 0U) {
      (void)output_.EnqueueChunk(std::span<const std::int16_t>(worker_tts_buf_.data(), n));
    }
    if (finished || n == 0U) {
      output_.MarkEndOfUtterance();
      break;
    }
  }
}

void VoiceCoordinator::HandleFinalizedRecognition(const stt::RecognitionResult& recog) {
  utterances_finalized_.fetch_add(1U);
  (void)state_machine_.TransitionTo(VoiceState::Understanding);

  const std::string session_id = "voice_session";
  auto ctx_res = memory_engine_.GetBoundedContext(session_id, 4U);
  std::vector<std::string> context_turns =
      ctx_res.ok() ? std::move(ctx_res.value) : std::vector<std::string>{};

  std::optional<language::StructuredLanguageRepresentation> lang_repr;
  if (lang_pipeline_) {
    auto u_res = lang_pipeline_->Understand(recog.transcript, context_turns);
    if (u_res.ok()) {
      lang_repr = std::move(u_res.value);
    }
  }

  (void)state_machine_.TransitionTo(VoiceState::GeneratingResponse);

  ai_engine::GenerationRequest req{};
  req.utterance = recog.transcript;
  req.context_turns = std::move(context_turns);
  req.previous_response = last_response_text_;
  req.user_language = recog.detected_language;
  req.stt_confidence = recog.confidence;
  req.is_untrusted_external = false;

  auto gen = llm_engine_.GenerateResponse(req);
  if (!gen.ok()) {
    last_error_ = gen.status.message;
    (void)state_machine_.TransitionTo(VoiceState::Error);
    return;
  }

  if (lang_repr.has_value() && lang_repr->is_ambiguous && !gen.value.refused &&
      !lang_repr->clarification_question.empty()) {
    gen.value.response_text = lang_repr->clarification_question;
    gen.value.clarification_asked = true;
  }

  if (lang_repr.has_value() && lang_pipeline_ && !gen.value.refused) {
    (void)lang_pipeline_->ValidateCandidateResponse(
        *lang_repr, gen.value.response_text, last_response_text_);
  }

  if (!gen.value.refused) {
    last_response_text_ = gen.value.response_text;
    (void)memory_engine_.RecordTurn(session_id, recog.transcript, gen.value.response_text, true);
  }

  (void)SpeakInternalResponse(gen.value.response_text, gen.value.response_language,
                              gen.value.prosody_hint);
}

bool VoiceCoordinator::ProcessPendingWorkStep() {
  bool did_work = false;

  // 1. Drain up to 8 frames from capture ring -> EchoController -> STT
  for (int iter = 0; iter < 8; ++iter) {
    const std::size_t got = capture_ring_.Pop(worker_mic_buf_);
    if (got == 0U) {
      break;
    }
    did_work = true;
    const auto mic_span = std::span<const std::int16_t>(worker_mic_buf_.data(), got);
    const auto clean_span = std::span<std::int16_t>(worker_clean_buf_.data(), got);

    const auto ec = echo_.ProcessMicFrame(mic_span, clean_span);
    last_double_talk_.store(ec.double_talk_detected);

    // If TTS is active and echo controller indicates speaker echo only (no double-talk), suppress VAD
    const bool tts_playing = tts_.IsActive() || output_.IsStreamActive();
    if (tts_playing && ec.echo_dominated && !ec.double_talk_detected) {
      continue;
    }

    const auto stt_up = stt_.ProcessFrame(clean_span);
    if (stt_up.vad_event == stt::VadEvent::SpeechStart || ec.double_talk_detected) {
      if (tts_playing) {
        // Immediate barge-in cancellation while preserving the new user audio frame in STT!
        (void)CancelSpeech(true);
      } else if (state_machine_.state() == VoiceState::Listening) {
        (void)state_machine_.TransitionTo(VoiceState::SpeechDetected);
      }
    }

    if (stt_up.has_final) {
      (void)state_machine_.TransitionTo(VoiceState::Recognizing);
      HandleFinalizedRecognition(stt_up.result);
    }
  }

  // 2. Top up bounded TTS output scheduler chunks
  if (tts_.IsActive()) {
    PumpTtsSynthesis();
    did_work = true;
  }

  return did_work;
}

void VoiceCoordinator::WorkerLoop() {
  while (worker_running_.load()) {
    const bool worked = ProcessPendingWorkStep();
    if (!worked) {
      std::unique_lock lk(wake_mutex_);
      wake_cv_.wait_for(lk, std::chrono::milliseconds(15), [this] {
        return !worker_running_.load() || capture_ring_.Size() > 0U || tts_.IsActive();
      });
    }
  }
}

VoiceRuntimeStats VoiceCoordinator::GetStats() const {
  const auto out_stats = output_.GetStats();
  const auto sess_stats = session_mgr_.GetStats();
  return VoiceRuntimeStats{
      .voice_state = state_machine_.state(),
      .running = session_active_.load(),
      .vad_active = stt_.GetStats().speech_active,
      .tts_active = tts_.IsActive() || out_stats.playback_active,
      .interrupted_recently = out_stats.interrupted,
      .double_talk_detected = last_double_talk_.load(),
      .capture_frames_pushed = frames_pushed_.load(),
      .capture_frames_dropped = frames_dropped_.load(),
      .stt_utterances_finalized = utterances_finalized_.load(),
      .responses_spoken = responses_spoken_.load(),
      .barge_in_count = barge_in_count_.load(),
      .output_underruns = out_stats.underrun_events,
      .focus_state = sess_stats.focus_state,
      .last_error = last_error_.empty() ? sess_stats.last_device_error : last_error_,
  };
}

}  // namespace friday::voice
