#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "friday/tts/phoneme_duration.hpp"

namespace friday::tts {

// Controls THURSDAY/FRIDAY female robotic prosody:
// fundamental frequency contour, sentence-final rise (question) vs fall (declarative),
// emphasis modulation, and gentle pause/timing variation.
struct VoiceProfile {
  float base_f0_hz{212.0F};          // Synthetic female-like F0 center (205-220 Hz range)
  float pitch_range_hz{48.0F};       // Intonation swing
  float formant_scale{1.16F};        // Female vocal tract resonance ratio
  float bandwidth_scale{1.05F};      // Controlled robotic clarity
  float open_quotient{0.56F};        // Glottal open quotient (female synthetic timbre)
  float speaking_rate{1.0F};
  float loudness_gain{0.82F};
  float pause_scale{1.0F};
  float spectral_brightness{1.08F};
};

struct ProsodyPoint {
  float f0_hz{212.0F};
  float amplitude_scale{1.0F};
};

class ProsodyController {
 public:
  ProsodyController() = default;

  [[nodiscard]] std::vector<ProsodyPoint> GenerateContour(
      const std::vector<TimedPhoneme>& sequence,
      const VoiceProfile& profile,
      std::string_view prosody_hint = "warm_neutral",
      std::uint64_t utterance_seed = 0U) const;
};

}  // namespace friday::tts
