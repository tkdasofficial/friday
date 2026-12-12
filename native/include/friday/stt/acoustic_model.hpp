#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "friday/core/status.hpp"
#include "friday/stt/mfcc_extractor.hpp"
#include "friday/stt/phoneme_inventory.hpp"

namespace friday::stt {

struct GaussianState {
  std::array<float, MfccExtractor::kNumCoeffs> mean{};
  std::array<float, MfccExtractor::kNumCoeffs> inv_var{};
  float log_norm_const{0.0F};

  void RecomputeNormConst() noexcept;
  [[nodiscard]] float LogLikelihood(const MfccExtractor::StaticVector& feat) const noexcept;
};

struct PhonemeHmm {
  static constexpr std::size_t kStates = 3U;
  std::uint16_t phoneme_id{0};
  std::array<GaussianState, kStates> states{};
  std::array<float, kStates> log_self_loop{-0.35F, -0.30F, -0.40F};
  std::array<float, kStates> log_advance{-1.20F, -1.35F, -1.10F};  // State 2 -> exit
};

struct LabeledUtteranceSample {
  std::vector<MfccExtractor::StaticVector> mfccs;
  std::vector<std::uint16_t> phoneme_sequence;
};

struct AcousticTrainingMetrics {
  std::uint32_t epochs_run{0};
  std::uint32_t utterances_used{0};
  double avg_log_likelihood_before{0.0};
  double avg_log_likelihood_after{0.0};
};

// Trainable 3-state Left-to-Right HMM + Diagonal Gaussian Acoustic Model owned by FRIDAY.
// Initializes from acoustic-articulatory formant-derived MFCC priors (zero random weights),
// supports supervised Viterbi-EM parameter training, and persists to .hbin files.
class AcousticModel {
 public:
  explicit AcousticModel(const PhonemeInventory& inventory);

  // Initializes each phoneme HMM's 3-state Gaussian means deterministically using
  // acoustic prototype synthesis + MFCC extraction (zero random parameters).
  void InitializeFromAcousticPriors();

  // Trains HMM means, diagonal variances, and self-loop/transition probabilities using
  // Viterbi forced-alignment EM across labeled MFCC utterances.
  [[nodiscard]] AcousticTrainingMetrics TrainViterbiEm(
      const std::vector<LabeledUtteranceSample>& samples,
      std::uint32_t epochs = 4U);

  [[nodiscard]] float LogEmission(std::uint16_t phoneme_id,
                                  std::size_t state_idx,
                                  const MfccExtractor::StaticVector& feat) const noexcept;

  [[nodiscard]] const PhonemeHmm& GetHmm(std::uint16_t phoneme_id) const noexcept;
  [[nodiscard]] std::size_t NumPhonemes() const noexcept { return hmms_.size(); }
  [[nodiscard]] bool IsCorpusTrained() const noexcept { return corpus_trained_; }
  [[nodiscard]] std::uint32_t TrainedUtteranceCount() const noexcept { return utterances_trained_; }

  [[nodiscard]] core::Status SaveToHbin(const std::filesystem::path& path) const;
  [[nodiscard]] core::Status LoadFromHbin(const std::filesystem::path& path);

 private:
  const PhonemeInventory& inventory_;
  std::vector<PhonemeHmm> hmms_;
  bool corpus_trained_{false};
  std::uint32_t utterances_trained_{0};
};

}  // namespace friday::stt
