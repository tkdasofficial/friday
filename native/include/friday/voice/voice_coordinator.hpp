#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "friday/ai_engine/llm_engine.hpp"
#include "friday/audio/audio_output_scheduler.hpp"
#include "friday/audio/audio_ring_buffer.hpp"
#include "friday/audio/audio_session_manager.hpp"
#include "friday/audio/echo_controller.hpp"
#include "friday/core/status.hpp"
#include "friday/language/language_pipeline.hpp"
#include "friday/memory/memory_engine.hpp"
#include "friday/rules/rule_enforcer.hpp"
#include "friday/stt/stt_engine.hpp"
#include "friday/tts/tts_engine.hpp"
#include "friday/voice/audio_frame.hpp"
#include "friday/voice/voice_state_machine.hpp"

namespace friday::voice {

struct VoiceRuntimeStats {
  VoiceState voice_state{VoiceState::Idle};
  bool running{false};
  bool vad_active{false};
  bool tts_active{false};
  bool interrupted_recently{false};
  bool double_talk_detected{false};
  std::uint64_t capture_frames_pushed{0};
  std::uint64_t capture_frames_dropped{0};
  std::uint64_t stt_utterances_finalized{0};
  std::uint64_t responses_spoken{0};
  std::uint64_t barge_in_count{0};
  std::uint64_t output_underruns{0};
  audio::AudioFocusState focus_state{audio::AudioFocusState::None};
  std::string last_error;
};

// Continuous full-duplex voice conversation coordinator (Specification Sections 5, 7, 10, 11).
// Owns worker thread, bounded capture ring buffer, EchoController, SttEngine, TtsEngine,
// and bounded AudioOutputScheduler. Never runs heavy STT/LLM/TTS on Android audio callbacks.
class VoiceCoordinator {
 public:
  VoiceCoordinator(rules::RuleEnforcer& enforcer,
                   memory::MemoryEngine& memory_engine,
                   ai_engine::LlmEngine& llm_engine,
                   language::LanguageUnderstandingPipeline* lang_pipeline = nullptr);
  ~VoiceCoordinator();

  VoiceCoordinator(const VoiceCoordinator&) = delete;
  VoiceCoordinator& operator=(const VoiceCoordinator&) = delete;

  void SetLanguagePipeline(language::LanguageUnderstandingPipeline* lang_pipeline);

  [[nodiscard]] core::Status Initialize();
  [[nodiscard]] core::Status StartSession();
  [[nodiscard]] core::Status StopSession();

  // Fast non-blocking capture callback entry point (allocates zero heap memory).
  [[nodiscard]] core::Status PushCaptureFrame(std::span<const std::int16_t> pcm,
                                              const TimestampedAudioFrame& meta,
                                              bool assistant_enabled);

  // Fast non-blocking playback pull entry point for Android AudioTrack thread.
  // Returns >= 0 samples copied, or -1 if interrupted by user speech / cancel.
  std::ptrdiff_t PullPlaybackChunk(std::span<std::int16_t> out_pcm,
                                   bool* playback_active_out = nullptr) noexcept;

  // Immediate interruption & flush (from barge-in or external stop).
  [[nodiscard]] core::Status CancelSpeech(bool due_to_barge_in);

  void NotifyAudioFocusChanged(audio::AudioFocusState focus_state);
  void ReportAudioDeviceError(std::string_view reason);
  void MarkAudioDeviceRecovered();

  // Deterministic single-step worker pump (used both by worker thread and unit tests).
  // Returns true if work was processed.
  bool ProcessPendingWorkStep();

  // Convenience test/harness helper for spoken text turn through TTS streaming.
  [[nodiscard]] core::Status SpeakInternalResponse(std::string_view text,
                                                   language::LanguageCode lang,
                                                   std::string_view prosody_hint = "warm_neutral");

  [[nodiscard]] VoiceRuntimeStats GetStats() const;
  [[nodiscard]] VoiceState state() const noexcept { return state_machine_.state(); }
  [[nodiscard]] stt::SttEngine& stt_engine() noexcept { return stt_; }
  [[nodiscard]] tts::TtsEngine& tts_engine() noexcept { return tts_; }
  [[nodiscard]] audio::EchoController& echo_controller() noexcept { return echo_; }
  [[nodiscard]] audio::AudioOutputScheduler& output_scheduler() noexcept { return output_; }
  [[nodiscard]] audio::AudioSessionManager& session_manager() noexcept { return session_mgr_; }

 private:
  void WorkerLoop();
  void PumpTtsSynthesis();
  void HandleFinalizedRecognition(const stt::RecognitionResult& recog);

  rules::RuleEnforcer& enforcer_;
  memory::MemoryEngine& memory_engine_;
  ai_engine::LlmEngine& llm_engine_;
  language::LanguageUnderstandingPipeline* lang_pipeline_{nullptr};

  VoiceStateMachine state_machine_;
  audio::AudioRingBuffer capture_ring_;
  audio::EchoController echo_;
  audio::AudioOutputScheduler output_;
  audio::AudioSessionManager session_mgr_;
  stt::SttEngine stt_;
  tts::TtsEngine tts_;

  mutable std::mutex lifecycle_mutex_;
  std::mutex wake_mutex_;
  std::condition_variable wake_cv_;
  std::thread worker_thread_;
  std::atomic<bool> worker_running_{false};
  std::atomic<bool> initialized_{false};
  std::atomic<bool> session_active_{false};

  // Preallocated fixed worker scratch buffers (zero allocation inside worker loop)
  std::vector<std::int16_t> worker_mic_buf_;
  std::vector<std::int16_t> worker_clean_buf_;
  std::vector<std::int16_t> worker_tts_buf_;

  std::uint32_t last_seq_{0};
  bool has_seq_{false};
  std::string last_response_text_;

  std::atomic<std::uint64_t> frames_pushed_{0};
  std::atomic<std::uint64_t> frames_dropped_{0};
  std::atomic<std::uint64_t> utterances_finalized_{0};
  std::atomic<std::uint64_t> responses_spoken_{0};
  std::atomic<std::uint64_t> barge_in_count_{0};
  std::atomic<bool> last_double_talk_{false};
  std::string last_error_;
};

}  // namespace friday::voice
