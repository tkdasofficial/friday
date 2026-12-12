#include "friday/tts/prosody_controller.hpp"

#include <algorithm>
#include <cmath>

namespace friday::tts {

std::vector<ProsodyPoint> ProsodyController::GenerateContour(
    const std::vector<TimedPhoneme>& sequence,
    const VoiceProfile& profile,
    std::string_view prosody_hint,
    std::uint64_t utterance_seed) const {
  std::vector<ProsodyPoint> contour;
  contour.reserve(sequence.size());
  if (sequence.empty()) {
    return contour;
  }

  float mode_base_shift = 0.0F;
  float mode_swing = 1.0F;
  if (prosody_hint == "calm_firm") {
    mode_base_shift = -8.0F;
    mode_swing = 0.75F;
  } else if (prosody_hint == "warm_gentle") {
    mode_base_shift = 4.0F;
    mode_swing = 0.92F;
  } else if (prosody_hint == "positive" || prosody_hint == "enthusiastic") {
    mode_base_shift = 9.0F;
    mode_swing = 1.18F;
  }

  bool is_question = false;
  for (const auto& p : sequence) {
    if (p.question_boundary) {
      is_question = true;
      break;
    }
  }

  // Slight per-utterance F0 anchor shift (+/- 4 Hz) so sessions stay natural
  const float seed_offset =
      static_cast<float>(static_cast<int>(utterance_seed % 9U) - 4);
  const float anchor_f0 = profile.base_f0_hz + mode_base_shift + seed_offset;
  const float swing = profile.pitch_range_hz * mode_swing;

  const std::size_t n = sequence.size();
  for (std::size_t i = 0; i < n; ++i) {
    const float pos = (n > 1U) ? (static_cast<float>(i) / static_cast<float>(n - 1U)) : 0.0F;

    // Declination baseline: subtle initial rise, gradual mid-utterance arch
    float delta_hz = (0.12F * std::sin(3.14159265F * pos) - 0.28F * pos) * swing;

    if (sequence[i].stressed) {
      delta_hz += 0.30F * swing;
    }

    // Sentence-final pitch movement: rise on yes/no question, crisp calm fall on declarative
    if (pos > 0.76F) {
      const float tail_t = (pos - 0.76F) / 0.24F;
      if (is_question) {
        delta_hz += 0.58F * swing * tail_t;
      } else {
        delta_hz -= 0.42F * swing * tail_t;
      }
    }

    const float f0 = std::clamp(anchor_f0 * sequence[i].f0_multiplier + delta_hz,
                                155.0F, 315.0F);
    float amp = sequence[i].stressed ? 1.08F : 0.96F;
    if (pos > 0.90F && !is_question) {
      amp *= 0.88F;
    }
    contour.push_back(ProsodyPoint{.f0_hz = f0, .amplitude_scale = amp});
  }
  return contour;
}

}  // namespace friday::tts
