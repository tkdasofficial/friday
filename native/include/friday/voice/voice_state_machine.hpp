#pragma once

#include <cstdint>
#include <mutex>
#include <string_view>

#include "friday/core/status.hpp"

namespace friday::voice {

// Explicit 11-state voice conversation machine (Specification Section 5.2).
enum class VoiceState : std::uint8_t {
  Idle = 0,
  Listening = 1,
  SpeechDetected = 2,
  Recognizing = 3,
  Understanding = 4,
  GeneratingResponse = 5,
  Synthesizing = 6,
  Speaking = 7,
  Interrupted = 8,
  Recovering = 9,
  Error = 10,
};

[[nodiscard]] constexpr std::string_view ToString(VoiceState state) noexcept {
  switch (state) {
    case VoiceState::Idle:
      return "IDLE";
    case VoiceState::Listening:
      return "LISTENING";
    case VoiceState::SpeechDetected:
      return "SPEECH_DETECTED";
    case VoiceState::Recognizing:
      return "RECOGNIZING";
    case VoiceState::Understanding:
      return "UNDERSTANDING";
    case VoiceState::GeneratingResponse:
      return "GENERATING_RESPONSE";
    case VoiceState::Synthesizing:
      return "SYNTHESIZING";
    case VoiceState::Speaking:
      return "SPEAKING";
    case VoiceState::Interrupted:
      return "INTERRUPTED";
    case VoiceState::Recovering:
      return "RECOVERING";
    case VoiceState::Error:
      return "ERROR";
  }
  return "UNKNOWN";
}

// Guarded state machine guaranteeing invalid transitions cannot corrupt audio pipelines.
class VoiceStateMachine {
 public:
  VoiceStateMachine() = default;

  [[nodiscard]] static bool IsValidTransition(VoiceState from, VoiceState to) noexcept;

  [[nodiscard]] core::Status TransitionTo(VoiceState next) noexcept;
  void ForceResetToIdle() noexcept;

  [[nodiscard]] VoiceState state() const noexcept;
  [[nodiscard]] std::uint64_t transition_count() const noexcept;

 private:
  mutable std::mutex mutex_;
  VoiceState state_{VoiceState::Idle};
  std::uint64_t transition_count_{0};
};

}  // namespace friday::voice
