#pragma once

#include <cstdint>

namespace friday::tts {

// Fundamental frequency (F0) and glottal phase generator for FRIDAY's synthetic female voice.
class PitchGenerator {
 public:
  PitchGenerator() = default;

  void Reset() noexcept;

  // Advances phase for one sample at `sample_rate_hz` with instantaneous F0 (Hz).
  // Returns normalized glottal phase in [0.0, 1.0).
  float StepPhase(float f0_hz, std::uint32_t sample_rate_hz = 16000U) noexcept;

 private:
  double phase_{0.0};
};

}  // namespace friday::tts
