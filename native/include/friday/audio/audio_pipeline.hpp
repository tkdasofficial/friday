#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <vector>

#include "friday/core/status.hpp"
#include "friday/rules/rule_enforcer.hpp"

namespace friday::audio {

struct AudioFrameMetadata {
  std::uint64_t timestamp_ns{0};
  std::uint32_t sequence_number{0};
  std::uint32_t sample_rate_hz{16000};
  std::uint16_t channels{1};
};

struct AudioPipelineStatus {
  bool capturing{false};
  bool vad_speech_active{false};
  bool endpoint_finalized{false};
  bool tts_active{false};
  bool barge_in_triggered{false};
  std::size_t buffered_samples{0};
  std::size_t ring_capacity_samples{0};
  std::uint64_t dropped_frames{0};
  std::uint64_t frames_processed{0};
  float last_rms_energy{0.0F};
};

// Bounded PCM ring buffer + VAD + adaptive endpoint detector + echo-aware barge-in gate.
// Enforces VOICE and SYSTEM rules (no unbounded allocation, no capture when disabled,
// no self-playback echo trigger, no inference during sustained silence).
class AudioPipeline {
 public:
  explicit AudioPipeline(rules::RuleEnforcer& enforcer,
                         std::size_t max_ring_samples = 16000 * 8);  // 8s bounded mono 16kHz

  [[nodiscard]] core::Status PushInputFrame(std::span<const std::int16_t> pcm,
                                            const AudioFrameMetadata& meta,
                                            bool assistant_enabled);

  [[nodiscard]] core::Status SetPlaybackReference(std::span<const std::int16_t> ref_pcm,
                                                  bool tts_active);

  void ResetSession();
  void SetEndpointSilenceThresholdMs(std::uint32_t ms) noexcept;
  [[nodiscard]] AudioPipelineStatus GetStatus() const;

 private:
  [[nodiscard]] static float ComputeRms(std::span<const std::int16_t> pcm) noexcept;

  rules::RuleEnforcer& enforcer_;
  mutable std::mutex mutex_;
  std::vector<std::int16_t> ring_buffer_;
  std::size_t ring_head_{0};
  std::size_t ring_count_{0};
  std::uint32_t last_seq_{0};
  bool has_seq_{false};

  bool vad_active_{false};
  bool endpoint_finalized_{false};
  bool tts_active_{false};
  bool barge_in_triggered_{false};
  float reference_rms_{0.0F};
  float last_rms_{0.0F};
  std::uint32_t silence_ms_{0};
  std::uint32_t silence_threshold_ms_{800};
  std::uint64_t dropped_frames_{0};
  std::uint64_t frames_processed_{0};
};

}  // namespace friday::audio
