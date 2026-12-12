#include "friday/tts/phoneme_duration.hpp"

#include <algorithm>

namespace friday::tts {

PhonemeDurationController::PhonemeDurationController(const stt::PhonemeInventory& inventory)
    : inventory_(inventory) {}

std::vector<TimedPhoneme> PhonemeDurationController::ComputeDurations(
    const std::vector<PhonemeTokenItem>& phonemes,
    float speaking_rate,
    float pause_scale,
    std::uint64_t utterance_seed) const {
  const float rate = std::clamp(speaking_rate, 0.65F, 1.5F);
  const float p_scale = std::clamp(pause_scale, 0.5F, 2.0F);
  std::vector<TimedPhoneme> out;
  out.reserve(phonemes.size());

  for (std::size_t i = 0; i < phonemes.size(); ++i) {
    const auto& p = phonemes[i];
    const auto& spec = inventory_.Get(p.phoneme_id);
    float dur = spec.default_duration_ms;
    const bool is_sil = (spec.kind == stt::PhonemeClass::Silence);

    if (is_sil) {
      if (p.sentence_final || p.question_boundary) {
        dur = 190.0F * p_scale;
      } else if (p.comma_pause) {
        dur = 115.0F * p_scale;
      } else if (i == 0U) {
        dur = 25.0F;
      } else {
        dur = 18.0F * p_scale;
      }
    } else {
      if (p.stressed) {
        dur *= 1.18F;
      }
      if (p.sentence_final || p.question_boundary) {
        dur *= 1.24F;  // Clause-final lengthening
      }
      if (spec.aspirated) {
        dur *= 1.12F;
      }
      // Subtle deterministic micro-timing variation (not identical robotic metronome)
      const int jitter_bucket = static_cast<int>((utterance_seed + i * 7U) % 5U) - 2;
      dur *= (1.0F + static_cast<float>(jitter_bucket) * 0.025F);
      dur /= rate;
      dur = std::clamp(dur, 28.0F, 260.0F);
    }

    out.push_back(TimedPhoneme{
        .phoneme_id = p.phoneme_id,
        .duration_ms = dur,
        .f0_multiplier = p.stressed ? 1.045F : 1.0F,
        .stressed = p.stressed,
        .silence_pause = is_sil,
        .sentence_final = p.sentence_final,
        .question_boundary = p.question_boundary,
    });
  }
  return out;
}

}  // namespace friday::tts
