#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace friday::stt {

struct PreprocessorMetrics {
  float rms_energy{0.0F};
  float noise_floor_rms{0.005F};
  float snr_db{0.0F};
  std::uint64_t clipped_samples{0};
  std::uint64_t total_samples{0};
  bool clipping_detected{false};
};

// Lightweight PCM16 preprocessor for Snapdragon 680:
// sample validation, normalization, IIR DC offset removal, adaptive noise floor tracking,
// gentle noise gate, and pre-emphasis. Allocates zero heap memory during ProcessFrame.
class AudioPreprocessor {
 public:
  explicit AudioPreprocessor(std::size_t max_frame_samples = 640U);

  void Reset() noexcept;

  // Normalizes PCM16 -> cleaned float [-1, 1] in caller/internal span.
  // Returns number of samples processed.
  std::size_t ProcessFrame(std::span<const std::int16_t> pcm_in,
                           std::span<float> clean_out,
                           std::span<float> preemph_out = {}) noexcept;

  [[nodiscard]] PreprocessorMetrics GetMetrics() const noexcept { return metrics_; }

 private:
  float dc_prev_x_{0.0F};
  float dc_prev_y_{0.0F};
  float preemph_prev_x_{0.0F};
  float noise_floor_rms_{0.006F};
  PreprocessorMetrics metrics_{};
};

}  // namespace friday::stt
