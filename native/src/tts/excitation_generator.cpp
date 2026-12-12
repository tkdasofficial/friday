#include "friday/tts/excitation_generator.hpp"

#include <algorithm>
#include <cmath>

namespace friday::tts {

void ExcitationGenerator::Reset() noexcept {
  lfsr_state_ = 0x6D2B79F5U;
  prev_glottal_ = 0.0F;
  prev_noise_ = 0.0F;
}

float ExcitationGenerator::NextWhiteNoise() noexcept {
  // Deterministic 32-bit xorshift LFSR mapped to [-1.0, 1.0]
  std::uint32_t x = lfsr_state_;
  x ^= x << 13U;
  x ^= x >> 17U;
  x ^= x << 5U;
  lfsr_state_ = (x == 0U) ? 0x6D2B79F5U : x;
  const float unit = static_cast<float>(lfsr_state_ & 0x00FFFFFFU) / 16777215.0F;
  return unit * 2.0F - 1.0F;
}

ExcitationFrame ExcitationGenerator::Step(float glottal_phase,
                                          float open_quotient,
                                          bool voiced,
                                          bool aspiration,
                                          bool frication) noexcept {
  ExcitationFrame frame{};
  const float white = NextWhiteNoise();

  if (voiced) {
    const float oq = std::clamp(open_quotient, 0.42F, 0.72F);
    const float tp = oq * 0.72F;  // Opening peak inside glottal cycle
    float g = 0.0F;
    if (glottal_phase < tp) {
      const float x = glottal_phase / std::max(tp, 0.05F);
      g = 0.5F * (1.0F - std::cos(3.14159265F * x));
    } else if (glottal_phase < oq) {
      const float x = (glottal_phase - tp) / std::max(oq - tp, 0.05F);
      g = std::cos(0.5F * 3.14159265F * x);
    } else {
      g = 0.0F;
    }

    // Differentiated glottal flow approximates glottal source + lip radiation
    const float deriv = (g - prev_glottal_) * 3.8F;
    prev_glottal_ = g;
    // Small modulated breathiness component synchronized with glottal opening
    frame.glottal_sample = deriv + 0.025F * white * g;
  } else {
    prev_glottal_ *= 0.85F;
    frame.glottal_sample = 0.0F;
  }

  if (aspiration) {
    // Slightly low-passed breath/aspiration noise
    const float shaped = 0.55F * white + 0.45F * prev_noise_;
    frame.aspiration_noise = shaped * 0.35F;
  }

  if (frication) {
    // High-emphasized turbulence noise for sibilants & stop bursts
    const float hp = white - 0.55F * prev_noise_;
    frame.frication_noise = hp * 0.45F;
  }

  prev_noise_ = white;
  return frame;
}

}  // namespace friday::tts
