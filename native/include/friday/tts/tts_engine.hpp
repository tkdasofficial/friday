#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "friday/core/status.hpp"
#include "friday/language/language_engine.hpp"
#include "friday/stt/phoneme_inventory.hpp"
#include "friday/tts/excitation_generator.hpp"
#include "friday/tts/formant_synthesizer.hpp"
#include "friday/tts/grapheme_to_phoneme.hpp"
#include "friday/tts/pcm_generator.hpp"
#include "friday/tts/phoneme_duration.hpp"
#include "friday/tts/pitch_generator.hpp"
#include "friday/tts/prosody_controller.hpp"
#include "friday/tts/text_normalizer.hpp"

namespace friday::tts {

struct TtsStreamStatus {
  bool active{false};
  bool cancelled{false};
  std::size_t current_phoneme_index{0};
  std::size_t total_phonemes{0};
  std::uint64_t samples_synthesized{0};
};

// Streaming Klatt-Style Formant TTS Engine owned entirely by FRIDAY in C++23.
// Produces 16 kHz mono PCM16 chunks incrementally on demand without storing full waveforms in RAM.
class TtsEngine {
 public:
  static constexpr std::uint32_t kSampleRateHz = 16000U;
  static constexpr std::size_t kSubFrameSamples = 80U;  // 5 ms coarticulation update step

  TtsEngine();
  explicit TtsEngine(const VoiceProfile& profile);

  void SetVoiceProfile(const VoiceProfile& profile);
  [[nodiscard]] VoiceProfile GetVoiceProfile() const;

  // Starts streaming synthesis of an internally generated response string.
  [[nodiscard]] core::Status BeginUtterance(std::string_view text,
                                            language::LanguageCode lang,
                                            std::string_view prosody_hint = "warm_neutral");

  // Synthesizes the next chunk into `out_pcm` (e.g., 640 samples = 40 ms).
  // Sets `finished_out` when the entire utterance has been streamed.
  [[nodiscard]] std::size_t SynthesizeNextChunk(std::span<std::int16_t> out_pcm,
                                                bool* finished_out = nullptr);

  // Immediately stops synthesis (used on user barge-in or assistant disable).
  void Cancel() noexcept;
  void Reset() noexcept;

  [[nodiscard]] bool IsActive() const noexcept;
  [[nodiscard]] TtsStreamStatus GetStatus() const noexcept;
  [[nodiscard]] const stt::PhonemeInventory& inventory() const noexcept { return inventory_; }
  [[nodiscard]] const GraphemeToPhoneme& g2p() const noexcept { return g2p_; }

 private:
  [[nodiscard]] KlattFrameParams BuildFrameParams(const TimedPhoneme& cur,
                                                    const TimedPhoneme* next,
                                                    float progress,
                                                    float f0_hz,
                                                    float amp_scale) const noexcept;

  mutable std::mutex mutex_;
  VoiceProfile profile_{};
  stt::PhonemeInventory inventory_;
  TextNormalizer normalizer_;
  GraphemeToPhoneme g2p_;
  PhonemeDurationController duration_ctrl_;
  ProsodyController prosody_ctrl_;
  PitchGenerator pitch_gen_;
  ExcitationGenerator excitation_gen_;
  FormantSynthesizer formant_synth_;

  std::vector<TimedPhoneme> active_phonemes_;
  std::vector<ProsodyPoint> active_prosody_;
  std::size_t phoneme_idx_{0};
  std::size_t sample_in_phoneme_{0};
  std::size_t phoneme_total_samples_{0};
  std::uint64_t utterance_counter_{0};
  std::uint64_t samples_synthesized_{0};
  bool active_{false};
  bool cancelled_{false};
};

}  // namespace friday::tts
