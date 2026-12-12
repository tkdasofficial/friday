#include "friday/stt/voice_activity_detector.hpp"

#include <algorithm>
#include <cmath>

namespace friday::stt {

VoiceActivityDetector::VoiceActivityDetector(VadConfig config)
    : config_(config),
      preroll_ring_(
          std::max<std::size_t>(1U, (config.sample_rate_hz * config.pre_roll_ms) / 1000U), 0) {
  Reset();
}

void VoiceActivityDetector::Reset() noexcept {
  status_ = VadStatus{};
  status_.noise_floor_rms = 0.006F;
  status_.adaptive_threshold_rms = config_.min_speech_rms;
  std::fill(preroll_ring_.begin(), preroll_ring_.end(), 0);
  preroll_head_ = 0U;
  preroll_count_ = 0U;
  consecutive_speech_frames_ = 0U;
}

void VoiceActivityDetector::SetSilenceThresholdMs(std::uint32_t ms) noexcept {
  config_.silence_threshold_ms = std::clamp<std::uint32_t>(ms, 450U, 2000U);
}

float VoiceActivityDetector::ComputeZeroCrossingRate(std::span<const float> frame) noexcept {
  if (frame.size() < 2U) {
    return 0.0F;
  }
  std::size_t crossings = 0U;
  for (std::size_t i = 1U; i < frame.size(); ++i) {
    if ((frame[i - 1U] >= 0.0F && frame[i] < 0.0F) ||
        (frame[i - 1U] < 0.0F && frame[i] >= 0.0F)) {
      ++crossings;
    }
  }
  return static_cast<float>(crossings) / static_cast<float>(frame.size() - 1U);
}

VadEvent VoiceActivityDetector::ProcessFrame(std::span<const float> clean_float,
                                             std::span<const std::int16_t> pcm_for_preroll) noexcept {
  if (clean_float.empty()) {
    return VadEvent::Silence;
  }

  double sum_sq = 0.0;
  for (float x : clean_float) {
    sum_sq += static_cast<double>(x) * static_cast<double>(x);
  }
  const float rms = static_cast<float>(std::sqrt(sum_sq / static_cast<double>(clean_float.size())));
  const float zcr = ComputeZeroCrossingRate(clean_float);

  // Append PCM to bounded pre-roll ring while idle so onset consonants stay intact
  if (!status_.speech_active && !pcm_for_preroll.empty() && !preroll_ring_.empty()) {
    const std::size_t cap = preroll_ring_.size();
    for (std::int16_t s : pcm_for_preroll) {
      const std::size_t w = (preroll_head_ + preroll_count_) % cap;
      preroll_ring_[w] = s;
      if (preroll_count_ < cap) {
        ++preroll_count_;
      } else {
        preroll_head_ = (preroll_head_ + 1U) % cap;
      }
    }
  }

  // Update adaptive noise floor only during non-speech frames
  if (!status_.speech_active) {
    if (rms < status_.noise_floor_rms) {
      status_.noise_floor_rms = 0.85F * status_.noise_floor_rms + 0.15F * std::max(rms, 0.001F);
    } else if (rms < status_.noise_floor_rms * 1.55F) {
      status_.noise_floor_rms = 0.985F * status_.noise_floor_rms + 0.015F * rms;
    }
    status_.noise_floor_rms = std::clamp(status_.noise_floor_rms, 0.001F, 0.035F);
  }

  const float thresh = std::max(config_.min_speech_rms,
                                status_.noise_floor_rms * config_.snr_trigger_ratio);
  status_.adaptive_threshold_rms = thresh;
  status_.last_rms = rms;

  // Speech-band plausibility: speech vowels/fricatives sit below extreme impulse ZCR (0.01..0.65)
  const bool speech_energy = (rms >= thresh) && (zcr <= 0.72F);
  const std::uint32_t frame_ms = std::max<std::uint32_t>(
      10U, static_cast<std::uint32_t>((clean_float.size() * 1000ULL) /
                                      std::max<std::uint32_t>(config_.sample_rate_hz, 1U)));

  if (!status_.speech_active) {
    status_.endpoint_finalized = false;
    if (speech_energy) {
      ++consecutive_speech_frames_;
      if (consecutive_speech_frames_ >= 2U || rms >= thresh * 1.8F) {
        status_.speech_active = true;
        status_.active_speech_ms = frame_ms * consecutive_speech_frames_;
        status_.trailing_silence_ms = 0U;
        return VadEvent::SpeechStart;
      }
    } else {
      consecutive_speech_frames_ = 0U;
    }
    return VadEvent::Silence;
  }

  // Active speech tracking
  status_.active_speech_ms += frame_ms;
  if (speech_energy) {
    status_.trailing_silence_ms = 0U;
  } else {
    status_.trailing_silence_ms += frame_ms;
  }

  // Adaptive endpoint hangover: slightly faster endpoint after sustained utterances (>3s),
  // fuller patience for brief pauses inside short turns.
  const std::uint32_t effective_silence_ms =
      (status_.active_speech_ms > 3200U)
          ? std::max<std::uint32_t>(550U, (config_.silence_threshold_ms * 85U) / 100U)
          : config_.silence_threshold_ms;

  if (status_.trailing_silence_ms >= effective_silence_ms ||
      status_.active_speech_ms >= config_.max_utterance_ms) {
    status_.speech_active = false;
    status_.endpoint_finalized = true;
    consecutive_speech_frames_ = 0U;
    return VadEvent::SpeechEnd;
  }

  return VadEvent::SpeechContinue;
}

std::size_t VoiceActivityDetector::DrainPreRoll(std::span<std::int16_t> out_samples) noexcept {
  const std::size_t to_copy = std::min(out_samples.size(), preroll_count_);
  const std::size_t cap = preroll_ring_.size();
  for (std::size_t i = 0U; i < to_copy; ++i) {
    out_samples[i] = preroll_ring_[preroll_head_];
    preroll_head_ = (preroll_head_ + 1U) % cap;
  }
  preroll_count_ -= to_copy;
  if (preroll_count_ == 0U) {
    preroll_head_ = 0U;
  }
  return to_copy;
}

}  // namespace friday::stt
