#pragma once

#include <cstdint>
#include <vector>

#include "friday/stt/phoneme_inventory.hpp"
#include "friday/tts/grapheme_to_phoneme.hpp"

namespace friday::tts {

struct TimedPhoneme {
  std::uint16_t phoneme_id{0};
  float duration_ms{70.0F};
  float f0_multiplier{1.0F};
  bool stressed{false};
  bool silence_pause{false};
  bool sentence_final{false};
  bool question_boundary{false};
};

// Controls phoneme durations, aspiration lengthening, stress timing, and pause placement.
class PhonemeDurationController {
 public:
  explicit PhonemeDurationController(const stt::PhonemeInventory& inventory);

  [[nodiscard]] std::vector<TimedPhoneme> ComputeDurations(
      const std::vector<PhonemeTokenItem>& phonemes,
      float speaking_rate = 1.0F,
      float pause_scale = 1.0F,
      std::uint64_t utterance_seed = 0U) const;

 private:
  const stt::PhonemeInventory& inventory_;
};

}  // namespace friday::tts
