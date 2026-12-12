#include "friday/audio/echo_controller.hpp"

#include <algorithm>
#include <cmath>

namespace friday::audio {

EchoController::EchoController() : ref_history_(kRefHistorySize, 0.0F) {}

void EchoController::Reset() noexcept {
  std::lock_guard lock(mutex_);
  weights_.fill(0.0F);
  std::fill(ref_history_.begin(), ref_history_.end(), 0.0F);
  ref_write_pos_ = 0U;
  playback_active_ = false;
  smoothed_ref_rms_ = 0.0F;
}

void EchoController::SetStepSize(float mu) noexcept {
  std::lock_guard lock(mutex_);
  mu_ = std::clamp(mu, 0.02F, 0.9F);
}

float EchoController::ComputeRms(std::span<const std::int16_t> pcm) noexcept {
  if (pcm.empty()) {
    return 0.0F;
  }
  double sum_sq = 0.0;
  for (std::int16_t s : pcm) {
    const double n = static_cast<double>(s) / 32768.0;
    sum_sq += n * n;
  }
  return static_cast<float>(std::sqrt(sum_sq / static_cast<double>(pcm.size())));
}

void EchoController::PushPlaybackReference(std::span<const std::int16_t> ref_pcm,
                                           bool playback_active) noexcept {
  std::lock_guard lock(mutex_);
  playback_active_ = playback_active;
  if (!playback_active) {
    smoothed_ref_rms_ *= 0.5F;
    return;
  }
  if (ref_pcm.empty()) {
    return;
  }
  const float rms = ComputeRms(ref_pcm);
  smoothed_ref_rms_ = 0.65F * smoothed_ref_rms_ + 0.35F * rms;

  const std::size_t cap = ref_history_.size();
  for (std::int16_t sample : ref_pcm) {
    ref_history_[ref_write_pos_] = static_cast<float>(sample) / 32768.0F;
    ref_write_pos_ = (ref_write_pos_ + 1U) % cap;
  }
}

EchoControlResult EchoController::ProcessMicFrame(std::span<const std::int16_t> mic_pcm,
                                                  std::span<std::int16_t> cleaned_out) noexcept {
  EchoControlResult res{};
  if (mic_pcm.empty() || cleaned_out.size() < mic_pcm.size()) {
    return res;
  }

  std::lock_guard lock(mutex_);
  res.mic_rms = ComputeRms(mic_pcm);
  res.reference_rms = playback_active_ ? smoothed_ref_rms_ : 0.0F;

  if (!playback_active_ || smoothed_ref_rms_ < 0.002F) {
    std::copy(mic_pcm.begin(), mic_pcm.end(), cleaned_out.begin());
    res.residual_rms = res.mic_rms;
    return res;
  }

  // Check whether user speech overrides speaker echo (double-talk condition).
  const bool double_talk = res.mic_rms > std::max(0.055F, smoothed_ref_rms_ * 1.45F + 0.025F);
  res.double_talk_detected = double_talk;

  const std::size_t cap = ref_history_.size();
  const std::size_t n_samples = mic_pcm.size();
  const std::size_t frame_ref_start =
      (ref_write_pos_ + cap - std::min(cap, n_samples + kFilterTaps)) % cap;

  double res_sum_sq = 0.0;
  for (std::size_t n = 0U; n < n_samples; ++n) {
    const float d = static_cast<float>(mic_pcm[n]) / 32768.0F;

    // Estimated echo y_hat = w^T x
    float y_hat = 0.0F;
    float x_energy = 1e-4F;
    for (std::size_t k = 0U; k < kFilterTaps; ++k) {
      const std::size_t r_idx = (frame_ref_start + n + kFilterTaps - k) % cap;
      const float xk = ref_history_[r_idx];
      y_hat += weights_[k] * xk;
      x_energy += xk * xk;
    }

    const float e = std::clamp(d - y_hat, -1.0F, 1.0F);
    if (!double_talk && x_energy > 1e-3F) {
      const float step = (mu_ * e) / x_energy;
      for (std::size_t k = 0U; k < kFilterTaps; ++k) {
        const std::size_t r_idx = (frame_ref_start + n + kFilterTaps - k) % cap;
        weights_[k] = std::clamp(weights_[k] + step * ref_history_[r_idx], -2.0F, 2.0F);
      }
    }

    const float out_val = double_talk ? d : e;
    const auto q = static_cast<std::int32_t>(std::lround(out_val * 32767.0F));
    cleaned_out[n] = static_cast<std::int16_t>(std::clamp(q, -32768, 32767));
    res_sum_sq += static_cast<double>(e) * static_cast<double>(e);
  }

  res.residual_rms = static_cast<float>(std::sqrt(res_sum_sq / static_cast<double>(n_samples)));
  if (res.residual_rms > 1e-5F && res.mic_rms > 1e-5F) {
    res.erle_db = 20.0F * std::log10(res.mic_rms / res.residual_rms);
  }
  res.echo_dominated =
      !double_talk && (res.residual_rms <= 0.025F || res.mic_rms <= smoothed_ref_rms_ * 1.25F + 0.015F);
  return res;
}

}  // namespace friday::audio
