#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace friday::stt {

enum class VadEvent : std::uint8_t {
  Silence = 0,
  SpeechStart = 1,
  SpeechContinue = 2,
  SpeechEnd = 3,
};

struct VadConfig {
  std::uint32_t sample_rate_hz{16000U};
  std::uint32_t silence_threshold_ms{800U};     // Initial configurable 700-1000 ms target
  std::uint32_t max_utterance_ms{10000U};       // Bounded utterance duration cap
  std::uint32_t pre_roll_ms{180U};              // Preserve initial phoneme onset
  float min_speech_rms{0.022F};
  float snr_trigger_ratio{2.4F};
};

struct VadStatus {
  bool speech_active{false};
  bool endpoint_finalized{false};
  float noise_floor_rms{0.006F};
  float adaptive_threshold_rms{0.022F};
  float last_rms{0.0F};
  std::uint32_t active_speech_ms{0};
  std::uint32_t trailing_silence_ms{0};
};

// Adaptive energy + zero-crossing + SNR voice activity and endpoint detector
// with pre-roll preservation so sentence-initial consonants are never clipped.
class VoiceActivityDetector {
 public:
  explicit VoiceActivityDetector(VadConfig config = {});

  void Reset() noexcept;
  void SetSilenceThresholdMs(std::uint32_t ms) noexcept;

  // Evaluates cleaned normalized float frame and returns VAD state transition.
  // Note: When SpeechStart fires, `DrainPreRoll()` returns buffered pre-onset PCM16 samples.
  VadEvent ProcessFrame(std::span<const float> clean_float,
                        std::span<const std::int16_t> pcm_for_preroll) noexcept;

  std::size_t DrainPreRoll(std::span<std::int16_t> out_samples) noexcept;
  [[nodiscard]] VadStatus GetStatus() const noexcept { return status_; }

 private:
  [[nodiscard]] static float ComputeZeroCrossingRate(std::span<const float> frame) noexcept;

  VadConfig config_;
  VadStatus status_{};
  std::vector<std::int16_t> preroll_ring_;
  std::size_t preroll_head_{0};
  std::size_t preroll_count_{0};
  std::uint32_t consecutive_speech_frames_{0};
};

}  // namespace friday::stt
