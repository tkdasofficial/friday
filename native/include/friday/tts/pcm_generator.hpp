#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace friday::tts {

// Converts normalized floating-point audio [-1, 1] into clamped signed PCM16 samples
// with soft saturation protection and clean fade-in/fade-out envelopes.
class PcmGenerator {
 public:
  static std::int16_t FloatToPcm16(float sample, float loudness_gain) noexcept;
  static void ConvertSpan(std::span<const float> float_in,
                          std::span<std::int16_t> pcm_out,
                          float loudness_gain) noexcept;
  static void ApplyFadeOut(std::span<std::int16_t> pcm) noexcept;
};

}  // namespace friday::tts
