#include "friday/audio/audio_pipeline.hpp"

#include <algorithm>
#include <cmath>

namespace friday::audio {

AudioPipeline::AudioPipeline(rules::RuleEnforcer& enforcer, std::size_t max_ring_samples)
    : enforcer_(enforcer), ring_buffer_(max_ring_samples, 0) {}

float AudioPipeline::ComputeRms(std::span<const std::int16_t> pcm) noexcept {
  if (pcm.empty()) {
    return 0.0F;
  }
  double sum_sq = 0.0;
  for (std::int16_t sample : pcm) {
    const double norm = static_cast<double>(sample) / 32768.0;
    sum_sq += norm * norm;
  }
  return static_cast<float>(std::sqrt(sum_sq / static_cast<double>(pcm.size())));
}

core::Status AudioPipeline::PushInputFrame(std::span<const std::int16_t> pcm,
                                           const AudioFrameMetadata& meta,
                                           bool assistant_enabled) {
  // Enforce FRD-VOIC-007: never capture/process mic input when disabled.
  rules::EnforcementContext ctx{};
  ctx.stage = rules::kStageVoicePipeline;
  ctx.target_module = "AudioPipeline";
  ctx.assistant_enabled = assistant_enabled;
  ctx.mic_enabled = true;
  auto gate = enforcer_.Evaluate(ctx);
  if (!gate.ok()) {
    return gate.status;
  }
  if (!gate.value.allowed) {
    return core::Status::Error(core::ErrorCode::RuleViolation, gate.value.reason);
  }

  if (meta.sample_rate_hz != 16000U || meta.channels != 1U) {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               "Expected 16kHz mono PCM audio frames");
  }

  std::lock_guard lock(mutex_);
  if (has_seq_ && meta.sequence_number > last_seq_ + 1U) {
    dropped_frames_ += (meta.sequence_number - last_seq_ - 1U);
  }
  has_seq_ = true;
  last_seq_ = meta.sequence_number;
  ++frames_processed_;

  const float rms = ComputeRms(pcm);
  last_rms_ = rms;

  // Echo-aware gate (FRD-VOIC-010): ignore energy comparable to loudspeaker reference.
  const bool echo_like = tts_active_ && (rms <= reference_rms_ * 1.35F + 0.015F);
  if (echo_like) {
    rules::EnforcementContext echo_ctx{};
    echo_ctx.stage = rules::kStageVoicePipeline;
    echo_ctx.target_module = "EchoControl";
    echo_ctx.assistant_enabled = assistant_enabled;
    echo_ctx.is_tts_playback_active = true;
    echo_ctx.is_echo_detected = true;
    (void)enforcer_.Evaluate(echo_ctx);
    return core::Status::Ok();
  }

  constexpr float kVadSpeechThreshold = 0.025F;
  const std::uint32_t frame_ms =
      static_cast<std::uint32_t>((pcm.size() * 1000ULL) / std::max<std::uint32_t>(meta.sample_rate_hz, 1U));

  if (rms >= kVadSpeechThreshold) {
    vad_active_ = true;
    silence_ms_ = 0;
    endpoint_finalized_ = false;
    if (tts_active_) {
      // Prompt barge-in (FRD-VOIC-011)
      barge_in_triggered_ = true;
      tts_active_ = false;
    }
  } else if (vad_active_) {
    silence_ms_ += std::max<std::uint32_t>(frame_ms, 10U);
    if (silence_ms_ >= silence_threshold_ms_) {
      vad_active_ = false;
      endpoint_finalized_ = true;
    }
  }

  // Bounded ring write (FRD-VOIC-009, FRD-SYST-002): never grow past ring_buffer_.size().
  const std::size_t cap = ring_buffer_.size();
  if (cap > 0) {
    for (std::int16_t s : pcm) {
      const std::size_t write_idx = (ring_head_ + ring_count_) % cap;
      ring_buffer_[write_idx] = s;
      if (ring_count_ < cap) {
        ++ring_count_;
      } else {
        ring_head_ = (ring_head_ + 1U) % cap;
      }
    }
  }
  return core::Status::Ok();
}

core::Status AudioPipeline::SetPlaybackReference(std::span<const std::int16_t> ref_pcm,
                                                 bool tts_active) {
  std::lock_guard lock(mutex_);
  tts_active_ = tts_active;
  reference_rms_ = tts_active ? ComputeRms(ref_pcm) : 0.0F;
  if (!tts_active) {
    barge_in_triggered_ = false;
  }
  return core::Status::Ok();
}

void AudioPipeline::ResetSession() {
  std::lock_guard lock(mutex_);
  std::fill(ring_buffer_.begin(), ring_buffer_.end(), 0);
  ring_head_ = 0;
  ring_count_ = 0;
  vad_active_ = false;
  endpoint_finalized_ = false;
  tts_active_ = false;
  barge_in_triggered_ = false;
  silence_ms_ = 0;
  reference_rms_ = 0.0F;
  last_rms_ = 0.0F;
}

void AudioPipeline::SetEndpointSilenceThresholdMs(std::uint32_t ms) noexcept {
  std::lock_guard lock(mutex_);
  silence_threshold_ms_ = std::clamp<std::uint32_t>(ms, 300U, 2500U);
}

AudioPipelineStatus AudioPipeline::GetStatus() const {
  std::lock_guard lock(mutex_);
  return AudioPipelineStatus{
      .capturing = frames_processed_ > 0,
      .vad_speech_active = vad_active_,
      .endpoint_finalized = endpoint_finalized_,
      .tts_active = tts_active_,
      .barge_in_triggered = barge_in_triggered_,
      .buffered_samples = ring_count_,
      .ring_capacity_samples = ring_buffer_.size(),
      .dropped_frames = dropped_frames_,
      .frames_processed = frames_processed_,
      .last_rms_energy = last_rms_,
  };
}

}  // namespace friday::audio
