#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>

#include "friday/core/status.hpp"

namespace friday::audio {

enum class AudioFocusState : std::uint8_t {
  None = 0,
  Gain = 1,
  Loss = 2,
  LossTransient = 3,
  LossTransientCanDuck = 4,
};

struct AudioSessionConfig {
  std::uint32_t sample_rate_hz{16000U};
  std::uint16_t channels{1U};
  std::uint32_t capture_frame_samples{320U};   // 20 ms @ 16 kHz
  std::uint32_t playback_chunk_samples{640U};  // 40 ms @ 16 kHz
};

struct AudioSessionStats {
  AudioFocusState focus_state{AudioFocusState::None};
  bool capture_route_healthy{true};
  bool playback_route_healthy{true};
  std::uint32_t recovery_attempts{0};
  std::string last_device_error;
};

// Coordinates audio hardware format validation, Android audio focus transitions,
// and temporary audio device failure recovery metadata.
class AudioSessionManager {
 public:
  AudioSessionManager() = default;

  [[nodiscard]] core::Status ValidateCaptureFormat(std::uint32_t sample_rate_hz,
                                                   std::uint16_t channels) const noexcept;
  void SetFocusState(AudioFocusState state) noexcept;
  [[nodiscard]] AudioFocusState GetFocusState() const noexcept;

  [[nodiscard]] bool IsCaptureAllowedByFocus() const noexcept;
  [[nodiscard]] bool IsPlaybackAllowedByFocus() const noexcept;
  [[nodiscard]] float PlaybackGainScale() const noexcept;

  void ReportDeviceError(std::string_view reason);
  void MarkRecovered() noexcept;
  [[nodiscard]] AudioSessionStats GetStats() const;

 private:
  mutable std::mutex mutex_;
  AudioSessionConfig config_{};
  AudioFocusState focus_state_{AudioFocusState::Gain};
  bool capture_healthy_{true};
  bool playback_healthy_{true};
  std::uint32_t recovery_attempts_{0};
  std::string last_error_;
};

}  // namespace friday::audio
