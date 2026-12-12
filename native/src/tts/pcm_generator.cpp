#include "friday/tts/pcm_generator.hpp"

#include <algorithm>
#include <cmath>

namespace friday::tts {

std::int16_t PcmGenerator::FloatToPcm16(float sample, float loudness_gain) noexcept {
  const float scaled = std::clamp(sample * loudness_gain, -0.99F, 0.99F);
  const auto val = static_cast<std::int32_t>(std::lround(scaled * 32767.0F));
  return static_cast<std::int16_t>(std::clamp(val, -32768, 32767));
}

void PcmGenerator::ConvertSpan(std::span<const float> float_in,
                               std::span<std::int16_t> pcm_out,
                               float loudness_gain) noexcept {
  const std::size_t n = std::min(float_in.size(), pcm_out.size());
  for (std::size_t i = 0U; i < n; ++i) {
    pcm_out[i] = FloatToPcm16(float_in[i], loudness_gain);
  }
}

void PcmGenerator::ApplyFadeOut(std::span<std::int16_t> pcm) noexcept {
  if (pcm.empty()) {
    return;
  }
  const std::size_t n = pcm.size();
  for (std::size_t i = 0U; i < n; ++i) {
    const float t = 1.0F - (static_cast<float>(i + 1U) / static_cast<float>(n));
    pcm[i] = static_cast<std::int16_t>(std::lround(static_cast<float>(pcm[i]) * t));
  }
}

}  // namespace friday::tts
