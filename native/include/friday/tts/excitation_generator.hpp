#pragma once

#include <cstdint>

namespace friday::tts {

struct ExcitationFrame {
  float glottal_sample{0.0F};
  float aspiration_noise{0.0F};
  float frication_noise{0.0F};
};

// Generates glottal voiced excitation pulses (smooth Rosenberg/LF-inspired opening & closing phases)
// plus deterministic unvoiced aspiration & frication noise in C++23 DSP.
class ExcitationGenerator {
 public:
  ExcitationGenerator() = default;

  void Reset() noexcept;

  // Generates one sample of voiced glottal excitation + unvoiced frication/aspiration noise.
  // `glottal_phase` is in [0, 1); `open_quotient` controls female breathiness/clarity (e.g. 0.56).
  ExcitationFrame Step(float glottal_phase,
                       float open_quotient,
                       bool voiced,
                       bool aspiration,
                       bool frication) noexcept;

 private:
  float NextWhiteNoise() noexcept;

  std::uint32_t lfsr_state_{0x6D2B79F5U};
  float prev_glottal_{0.0F};
  float prev_noise_{0.0F};
};

}  // namespace friday::tts
