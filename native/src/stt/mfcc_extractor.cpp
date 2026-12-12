#include "friday/stt/mfcc_extractor.hpp"

#include <algorithm>
#include <cmath>

namespace friday::stt {

namespace {
constexpr float kPi = 3.14159265358979323846F;
}  // namespace

float MfccExtractor::HzToMel(float hz) noexcept {
  return 2595.0F * std::log10(1.0F + hz / 700.0F);
}

float MfccExtractor::MelToHz(float mel) noexcept {
  return 700.0F * (std::pow(10.0F, mel / 2595.0F) - 1.0F);
}

MfccExtractor::MfccExtractor() {
  // Precompute Hamming window
  for (std::size_t n = 0U; n < kWindowSamples; ++n) {
    hamming_window_[n] =
        0.54F - 0.46F * std::cos((2.0F * kPi * static_cast<float>(n)) /
                                 static_cast<float>(kWindowSamples - 1U));
  }

  // Precompute bit-reversal table & twiddle factors for Radix-2 512-point FFT
  constexpr std::size_t log2n = 9U;  // 2^9 = 512
  for (std::size_t i = 0U; i < kFftSize; ++i) {
    std::size_t rev = 0U;
    std::size_t x = i;
    for (std::size_t b = 0U; b < log2n; ++b) {
      rev = (rev << 1U) | (x & 1U);
      x >>= 1U;
    }
    bit_reverse_[i] = rev;
  }
  for (std::size_t k = 0U; k < kFftSize / 2U; ++k) {
    const float angle = -2.0F * kPi * static_cast<float>(k) / static_cast<float>(kFftSize);
    fft_twiddles_[k] = std::complex<float>(std::cos(angle), std::sin(angle));
  }

  // Precompute 26-band HTK Mel triangular filterbank spanning [80 Hz, 7600 Hz]
  const float low_mel = HzToMel(80.0F);
  const float high_mel = HzToMel(7600.0F);
  std::array<std::size_t, kNumMelFilters + 2U> bins{};
  for (std::size_t m = 0U; m < bins.size(); ++m) {
    const float mel =
        low_mel + (high_mel - low_mel) * static_cast<float>(m) /
                      static_cast<float>(kNumMelFilters + 1U);
    const float hz = MelToHz(mel);
    const auto bin = static_cast<std::size_t>(
        std::floor((static_cast<float>(kFftSize) + 1.0F) * hz / static_cast<float>(kSampleRateHz)));
    bins[m] = std::clamp<std::size_t>(bin, 0U, kFftSize / 2U);
  }

  for (auto& row : mel_bank_) {
    row.fill(0.0F);
  }
  for (std::size_t m = 1U; m <= kNumMelFilters; ++m) {
    const std::size_t left = bins[m - 1U];
    const std::size_t center = bins[m];
    const std::size_t right = bins[m + 1U];
    if (center > left) {
      for (std::size_t k = left; k < center; ++k) {
        mel_bank_[m - 1U][k] =
            static_cast<float>(k - left) / static_cast<float>(center - left);
      }
    }
    if (right > center) {
      for (std::size_t k = center; k <= right && k <= kFftSize / 2U; ++k) {
        mel_bank_[m - 1U][k] =
            static_cast<float>(right - k) / static_cast<float>(right - center);
      }
    }
  }

  // Orthonormal DCT-II matrix for 26 Mel bands -> 13 static MFCCs
  const float scale0 = std::sqrt(1.0F / static_cast<float>(kNumMelFilters));
  const float scalek = std::sqrt(2.0F / static_cast<float>(kNumMelFilters));
  for (std::size_t c = 0U; c < kNumCoeffs; ++c) {
    const float s = (c == 0U) ? scale0 : scalek;
    for (std::size_t m = 0U; m < kNumMelFilters; ++m) {
      dct_matrix_[c][m] =
          s * std::cos(kPi * static_cast<float>(c) *
                       (static_cast<float>(m) + 0.5F) / static_cast<float>(kNumMelFilters));
    }
  }
}

void MfccExtractor::ComputeMagnitudeSpectrum(std::span<const float> windowed_frame,
                                             std::span<float> mag_sq_out) const {
  std::array<std::complex<float>, kFftSize> buf{};
  for (std::size_t i = 0U; i < kFftSize; ++i) {
    const float sample = (i < windowed_frame.size()) ? windowed_frame[i] : 0.0F;
    buf[bit_reverse_[i]] = std::complex<float>(sample, 0.0F);
  }

  // Iterative Cooley-Tukey Radix-2 FFT
  for (std::size_t size = 2U; size <= kFftSize; size <<= 1U) {
    const std::size_t half = size >> 1U;
    const std::size_t step = kFftSize / size;
    for (std::size_t i = 0U; i < kFftSize; i += size) {
      for (std::size_t j = 0U; j < half; ++j) {
        const auto tw = fft_twiddles_[j * step] * buf[i + j + half];
        const auto u = buf[i + j];
        buf[i + j] = u + tw;
        buf[i + j + half] = u - tw;
      }
    }
  }

  const std::size_t bins = std::min<std::size_t>(mag_sq_out.size(), kFftSize / 2U + 1U);
  for (std::size_t k = 0U; k < bins; ++k) {
    const float re = buf[k].real();
    const float im = buf[k].imag();
    mag_sq_out[k] = (re * re + im * im) / static_cast<float>(kFftSize);
  }
}

MfccExtractor::StaticVector MfccExtractor::ExtractFrame(std::span<const float> frame) const {
  std::array<float, kWindowSamples> windowed{};
  const std::size_t n = std::min(frame.size(), kWindowSamples);
  float prev = 0.0F;
  for (std::size_t i = 0U; i < n; ++i) {
    const float s = frame[i];
    const float preemph = s - 0.97F * prev;
    prev = s;
    windowed[i] = preemph * hamming_window_[i];
  }

  std::array<float, kFftSize / 2U + 1U> pow_spec{};
  ComputeMagnitudeSpectrum(windowed, pow_spec);

  std::array<float, kNumMelFilters> log_mel{};
  for (std::size_t m = 0U; m < kNumMelFilters; ++m) {
    float energy = 1e-7F;
    for (std::size_t k = 0U; k <= kFftSize / 2U; ++k) {
      energy += pow_spec[k] * mel_bank_[m][k];
    }
    log_mel[m] = std::log(energy);
  }

  StaticVector mfcc{};
  for (std::size_t c = 0U; c < kNumCoeffs; ++c) {
    float acc = 0.0F;
    for (std::size_t m = 0U; m < kNumMelFilters; ++m) {
      acc += dct_matrix_[c][m] * log_mel[m];
    }
    // Gentle sinusoidal liftering for dynamic balance
    if (c > 0U) {
      acc *= 1.0F + 6.0F * std::sin(kPi * static_cast<float>(c) / 12.0F) * 0.1F;
    }
    mfcc[c] = acc;
  }
  return mfcc;
}

std::vector<MfccExtractor::StaticVector> MfccExtractor::ExtractSequence(
    std::span<const float> signal) const {
  std::vector<StaticVector> out;
  if (signal.empty()) {
    return out;
  }
  if (signal.size() <= kWindowSamples) {
    out.push_back(ExtractFrame(signal));
    return out;
  }
  const std::size_t num_frames = (signal.size() - kWindowSamples) / kHopSamples + 1U;
  out.reserve(num_frames);
  for (std::size_t pos = 0U; pos + kWindowSamples <= signal.size(); pos += kHopSamples) {
    out.push_back(ExtractFrame(signal.subspan(pos, kWindowSamples)));
  }
  return out;
}

std::vector<MfccExtractor::StaticVector> MfccExtractor::ExtractSequencePcm16(
    std::span<const std::int16_t> pcm) const {
  std::vector<float> f(pcm.size());
  for (std::size_t i = 0U; i < pcm.size(); ++i) {
    f[i] = static_cast<float>(pcm[i]) / 32768.0F;
  }
  return ExtractSequence(f);
}

std::vector<MfccExtractor::FullVector> MfccExtractor::ComputeDeltas(
    const std::vector<StaticVector>& statics) {
  const std::size_t t_count = statics.size();
  std::vector<FullVector> full(t_count);
  if (t_count == 0U) {
    return full;
  }

  auto get_clamped = [&](std::ptrdiff_t t, std::size_t c) -> float {
    const auto clamped =
        static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(t, 0, static_cast<std::ptrdiff_t>(t_count - 1U)));
    return statics[clamped][c];
  };

  for (std::size_t t = 0U; t < t_count; ++t) {
    for (std::size_t c = 0U; c < kNumCoeffs; ++c) {
      full[t][c] = statics[t][c];
      const auto ti = static_cast<std::ptrdiff_t>(t);
      const float d = (2.0F * (get_clamped(ti + 2, c) - get_clamped(ti - 2, c)) +
                       1.0F * (get_clamped(ti + 1, c) - get_clamped(ti - 1, c))) /
                      10.0F;
      full[t][kNumCoeffs + c] = d;
    }
  }
  for (std::size_t t = 0U; t < t_count; ++t) {
    const auto ti = static_cast<std::ptrdiff_t>(t);
    auto d_clamped = [&](std::ptrdiff_t idx, std::size_t c) -> float {
      const auto clamped = static_cast<std::size_t>(
          std::clamp<std::ptrdiff_t>(idx, 0, static_cast<std::ptrdiff_t>(t_count - 1U)));
      return full[clamped][kNumCoeffs + c];
    };
    for (std::size_t c = 0U; c < kNumCoeffs; ++c) {
      const float dd = (2.0F * (d_clamped(ti + 2, c) - d_clamped(ti - 2, c)) +
                        1.0F * (d_clamped(ti + 1, c) - d_clamped(ti - 1, c))) /
                       10.0F;
      full[t][kNumCoeffs * 2U + c] = dd;
    }
  }
  return full;
}

void MfccExtractor::ApplyCmvn(std::vector<StaticVector>& features) noexcept {
  if (features.size() < 2U) {
    return;
  }
  StaticVector mean{};
  StaticVector var{};
  const float inv_n = 1.0F / static_cast<float>(features.size());
  for (const auto& f : features) {
    for (std::size_t c = 0U; c < kNumCoeffs; ++c) {
      mean[c] += f[c];
    }
  }
  for (std::size_t c = 0U; c < kNumCoeffs; ++c) {
    mean[c] *= inv_n;
  }
  for (const auto& f : features) {
    for (std::size_t c = 0U; c < kNumCoeffs; ++c) {
      const float diff = f[c] - mean[c];
      var[c] += diff * diff;
    }
  }
  for (std::size_t c = 0U; c < kNumCoeffs; ++c) {
    const float inv_std = 1.0F / std::sqrt(std::max(var[c] * inv_n, 0.25F));
    for (auto& f : features) {
      f[c] = (f[c] - mean[c]) * inv_std;
    }
  }
}

}  // namespace friday::stt
