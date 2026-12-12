#pragma once

#include <array>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace friday::stt {

// Custom C++23 MFCC Feature Extractor:
// Hamming window -> 512-pt Radix-2 Cooley-Tukey FFT -> 26-band Mel Filterbank -> Log -> DCT-II ->
// 13 static MFCCs (+ optional Delta, Delta-Delta, and Utterance CMVN).
class MfccExtractor {
 public:
  static constexpr std::uint32_t kSampleRateHz = 16000U;
  static constexpr std::size_t kWindowSamples = 400U;  // 25 ms @ 16 kHz
  static constexpr std::size_t kHopSamples = 160U;     // 10 ms @ 16 kHz
  static constexpr std::size_t kFftSize = 512U;
  static constexpr std::size_t kNumMelFilters = 26U;
  static constexpr std::size_t kNumCoeffs = 13U;

  using StaticVector = std::array<float, kNumCoeffs>;
  using FullVector = std::array<float, kNumCoeffs * 3U>;  // Static + Delta + Delta-Delta

  MfccExtractor();

  // Extracts 13 static MFCCs for a single frame (zero-pads or truncates to 400 samples).
  [[nodiscard]] StaticVector ExtractFrame(std::span<const float> frame) const;

  // Extracts sequence of static MFCC frames across a signal using 25 ms window / 10 ms hop.
  [[nodiscard]] std::vector<StaticVector> ExtractSequence(std::span<const float> signal) const;
  [[nodiscard]] std::vector<StaticVector> ExtractSequencePcm16(
      std::span<const std::int16_t> pcm) const;

  // Computes dynamic Delta + Delta-Delta (39-dim) from a static MFCC sequence.
  [[nodiscard]] static std::vector<FullVector> ComputeDeltas(
      const std::vector<StaticVector>& statics);

  // Applies per-utterance Cepstral Mean & Variance Normalization (CMVN).
  static void ApplyCmvn(std::vector<StaticVector>& features) noexcept;

  // Direct access to FFT for independent DSP unit testing.
  void ComputeMagnitudeSpectrum(std::span<const float> windowed_frame,
                                std::span<float> mag_sq_out) const;

 private:
  static float HzToMel(float hz) noexcept;
  static float MelToHz(float mel) noexcept;

  std::array<float, kWindowSamples> hamming_window_{};
  std::array<std::array<float, kFftSize / 2U + 1U>, kNumMelFilters> mel_bank_{};
  std::array<std::array<float, kNumMelFilters>, kNumCoeffs> dct_matrix_{};
  std::array<std::complex<float>, kFftSize / 2U> fft_twiddles_{};
  std::array<std::size_t, kFftSize> bit_reverse_{};
};

}  // namespace friday::stt
