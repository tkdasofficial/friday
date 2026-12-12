#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <vector>

namespace friday::audio {

struct EchoControlResult {
  float mic_rms{0.0F};
  float reference_rms{0.0F};
  float residual_rms{0.0F};
  float erle_db{0.0F};
  bool echo_dominated{false};
  bool double_talk_detected{false};
};

// Lightweight Normalized Least Mean Squares (NLMS) Acoustic Echo Canceller +
// Double-Talk Detector engineered for Snapdragon 680 CPU execution at 16 kHz mono.
class EchoController {
 public:
  static constexpr std::size_t kFilterTaps = 64U;       // 4 ms adaptive FIR
  static constexpr std::size_t kRefHistorySize = 4096U; // 256 ms reference delay capacity

  EchoController();

  void Reset() noexcept;

  // Appends speaker playback reference samples prior to echo cancellation.
  void PushPlaybackReference(std::span<const std::int16_t> ref_pcm, bool playback_active) noexcept;

  // Cancels estimated loudspeaker echo from mic_pcm into cleaned_out (must match size).
  EchoControlResult ProcessMicFrame(std::span<const std::int16_t> mic_pcm,
                                    std::span<std::int16_t> cleaned_out) noexcept;

  void SetStepSize(float mu) noexcept;

 private:
  [[nodiscard]] static float ComputeRms(std::span<const std::int16_t> pcm) noexcept;

  mutable std::mutex mutex_;
  std::array<float, kFilterTaps> weights_{};
  std::vector<float> ref_history_;
  std::size_t ref_write_pos_{0};
  bool playback_active_{false};
  float mu_{0.25F};
  float smoothed_ref_rms_{0.0F};
};

}  // namespace friday::audio
