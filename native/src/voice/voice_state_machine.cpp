#include "friday/voice/voice_state_machine.hpp"

namespace friday::voice {

bool VoiceStateMachine::IsValidTransition(VoiceState from, VoiceState to) noexcept {
  if (from == to) {
    return true;
  }
  // Idle or Error recovery is always permitted on stop/fatal fault.
  if (to == VoiceState::Idle || to == VoiceState::Error || to == VoiceState::Recovering) {
    return true;
  }

  switch (from) {
    case VoiceState::Idle:
      return to == VoiceState::Listening;
    case VoiceState::Listening:
      return to == VoiceState::SpeechDetected || to == VoiceState::Speaking;
    case VoiceState::SpeechDetected:
      return to == VoiceState::Recognizing || to == VoiceState::Listening;
    case VoiceState::Recognizing:
      return to == VoiceState::Understanding || to == VoiceState::Listening;
    case VoiceState::Understanding:
      return to == VoiceState::GeneratingResponse || to == VoiceState::Listening;
    case VoiceState::GeneratingResponse:
      return to == VoiceState::Synthesizing || to == VoiceState::Interrupted ||
             to == VoiceState::Listening;
    case VoiceState::Synthesizing:
      return to == VoiceState::Speaking || to == VoiceState::Interrupted ||
             to == VoiceState::Listening;
    case VoiceState::Speaking:
      return to == VoiceState::Interrupted || to == VoiceState::Listening;
    case VoiceState::Interrupted:
      return to == VoiceState::SpeechDetected || to == VoiceState::Listening;
    case VoiceState::Recovering:
      return to == VoiceState::Listening;
    case VoiceState::Error:
      return false;
  }
  return false;
}

core::Status VoiceStateMachine::TransitionTo(VoiceState next) noexcept {
  std::lock_guard lock(mutex_);
  if (!IsValidTransition(state_, next)) {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               std::string("Invalid voice state transition from ") +
                                   std::string(ToString(state_)) + " to " +
                                   std::string(ToString(next)));
  }
  if (state_ != next) {
    state_ = next;
    ++transition_count_;
  }
  return core::Status::Ok();
}

void VoiceStateMachine::ForceResetToIdle() noexcept {
  std::lock_guard lock(mutex_);
  state_ = VoiceState::Idle;
  ++transition_count_;
}

VoiceState VoiceStateMachine::state() const noexcept {
  std::lock_guard lock(mutex_);
  return state_;
}

std::uint64_t VoiceStateMachine::transition_count() const noexcept {
  std::lock_guard lock(mutex_);
  return transition_count_;
}

}  // namespace friday::voice
