#include "friday/tts/pitch_generator.hpp"

#include <algorithm>
#include <cmath>

namespace friday::tts {

void PitchGenerator::Reset() noexcept {
  phase_ = 0.0;
}

float PitchGenerator::StepPhase(float f0_hz, std::uint32_t sample_rate_hz) noexcept {
  const float safe_f0 = std::clamp(f0_hz, 70.0F, 420.0F);
  const float sr = static_cast<float>(std::max<std::uint32_t>(sample_rate_hz, 8000U));
  const double cur = phase_;
  phase_ += static_cast<double>(safe_f0) / static_cast<double>(sr);
  if (phase_ >= 1.0) {
    phase_ -= std::floor(phase_);
  }
  return static_cast<float>(cur);
}

}  // namespace friday::tts
