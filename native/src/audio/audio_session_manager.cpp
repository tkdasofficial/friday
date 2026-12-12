#include "friday/audio/audio_session_manager.hpp"

namespace friday::audio {

core::Status AudioSessionManager::ValidateCaptureFormat(std::uint32_t sample_rate_hz,
                                                        std::uint16_t channels) const noexcept {
  if (sample_rate_hz != config_.sample_rate_hz || channels != config_.channels) {
    return core::Status::Error(
        core::ErrorCode::InvalidArgument,
        "Unsupported audio capture format; expected 16000 Hz mono PCM16");
  }
  return core::Status::Ok();
}

void AudioSessionManager::SetFocusState(AudioFocusState state) noexcept {
  std::lock_guard lock(mutex_);
  focus_state_ = state;
}

AudioFocusState AudioSessionManager::GetFocusState() const noexcept {
  std::lock_guard lock(mutex_);
  return focus_state_;
}

bool AudioSessionManager::IsCaptureAllowedByFocus() const noexcept {
  std::lock_guard lock(mutex_);
  return focus_state_ == AudioFocusState::Gain ||
         focus_state_ == AudioFocusState::LossTransientCanDuck ||
         focus_state_ == AudioFocusState::None;
}

bool AudioSessionManager::IsPlaybackAllowedByFocus() const noexcept {
  std::lock_guard lock(mutex_);
  return focus_state_ == AudioFocusState::Gain ||
         focus_state_ == AudioFocusState::LossTransientCanDuck ||
         focus_state_ == AudioFocusState::None;
}

float AudioSessionManager::PlaybackGainScale() const noexcept {
  std::lock_guard lock(mutex_);
  switch (focus_state_) {
    case AudioFocusState::Gain:
    case AudioFocusState::None:
      return 1.0F;
    case AudioFocusState::LossTransientCanDuck:
      return 0.35F;
    case AudioFocusState::LossTransient:
    case AudioFocusState::Loss:
      return 0.0F;
  }
  return 1.0F;
}

void AudioSessionManager::ReportDeviceError(std::string_view reason) {
  std::lock_guard lock(mutex_);
  capture_healthy_ = false;
  ++recovery_attempts_;
  last_error_ = std::string(reason);
}

void AudioSessionManager::MarkRecovered() noexcept {
  std::lock_guard lock(mutex_);
  capture_healthy_ = true;
  playback_healthy_ = true;
  last_error_.clear();
}

AudioSessionStats AudioSessionManager::GetStats() const {
  std::lock_guard lock(mutex_);
  return AudioSessionStats{
      .focus_state = focus_state_,
      .capture_route_healthy = capture_healthy_,
      .playback_route_healthy = playback_healthy_,
      .recovery_attempts = recovery_attempts_,
      .last_device_error = last_error_,
  };
}

}  // namespace friday::audio
