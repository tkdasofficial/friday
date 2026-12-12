#include "friday/stt/audio_preprocessor.hpp"

#include <algorithm>
#include <cmath>

namespace friday::stt {

AudioPreprocessor::AudioPreprocessor(std::size_t max_frame_samples) {
  (void)max_frame_samples;
  Reset();
}

void AudioPreprocessor::Reset() noexcept {
  dc_prev_x_ = 0.0F;
  dc_prev_y_ = 0.0F;
  preemph_prev_x_ = 0.0F;
  noise_floor_rms_ = 0.006F;
  metrics_ = PreprocessorMetrics{};
}

std::size_t AudioPreprocessor::ProcessFrame(std::span<const std::int16_t> pcm_in,
                                            std::span<float> clean_out,
                                            std::span<float> preemph_out) noexcept {
  const std::size_t n = std::min(pcm_in.size(), clean_out.size());
  if (n == 0U) {
    return 0U;
  }

  std::uint64_t clipped = 0U;
  double sum_sq = 0.0;
  for (std::size_t i = 0U; i < n; ++i) {
    const std::int16_t raw = pcm_in[i];
    if (raw >= 32700 || raw <= -32700) {
      ++clipped;
    }
    const float x = static_cast<float>(raw) / 32768.0F;
    // IIR DC offset removal (cutoff ~12 Hz at 16 kHz)
    const float dc_clean = x - dc_prev_x_ + 0.995F * dc_prev_y_;
    dc_prev_x_ = x;
    dc_prev_y_ = std::clamp(dc_clean, -1.0F, 1.0F);
    clean_out[i] = dc_prev_y_;
    sum_sq += static_cast<double>(dc_prev_y_) * static_cast<double>(dc_prev_y_);
  }

  const float raw_rms = static_cast<float>(std::sqrt(sum_sq / static_cast<double>(n)));

  // Asymmetric minimum-statistics noise floor tracker
  if (raw_rms < noise_floor_rms_) {
    noise_floor_rms_ = 0.85F * noise_floor_rms_ + 0.15F * std::max(raw_rms, 0.001F);
  } else if (raw_rms < noise_floor_rms_ * 1.6F) {
    noise_floor_rms_ = 0.985F * noise_floor_rms_ + 0.015F * raw_rms;
  }
  noise_floor_rms_ = std::clamp(noise_floor_rms_, 0.001F, 0.04F);

  // Soft Wiener-like spectral-gain approximation in time domain for stationary noise floor
  const float snr_linear = raw_rms / std::max(noise_floor_rms_, 1e-4F);
  const float frame_gain =
      (snr_linear > 1.8F) ? 1.0F : std::clamp((snr_linear - 0.6F) / 1.2F, 0.25F, 1.0F);

  double clean_sum_sq = 0.0;
  for (std::size_t i = 0U; i < n; ++i) {
    const float gated = clean_out[i] * frame_gain;
    clean_out[i] = gated;
    clean_sum_sq += static_cast<double>(gated) * static_cast<double>(gated);
    if (i < preemph_out.size()) {
      const float pe = gated - 0.97F * preemph_prev_x_;
      preemph_prev_x_ = gated;
      preemph_out[i] = std::clamp(pe, -1.5F, 1.5F);
    }
  }

  metrics_.rms_energy = static_cast<float>(std::sqrt(clean_sum_sq / static_cast<double>(n)));
  metrics_.noise_floor_rms = noise_floor_rms_;
  metrics_.snr_db =
      20.0F * std::log10(std::max(metrics_.rms_energy, 1e-5F) / std::max(noise_floor_rms_, 1e-5F));
  metrics_.clipped_samples += clipped;
  metrics_.total_samples += n;
  metrics_.clipping_detected = (clipped > 0U);
  return n;
}

}  // namespace friday::stt
