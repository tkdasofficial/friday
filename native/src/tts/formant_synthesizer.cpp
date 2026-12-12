#include "friday/tts/formant_synthesizer.hpp"

#include <algorithm>
#include <cmath>

namespace friday::tts {

namespace {
constexpr float kPi = 3.14159265358979323846F;
}  // namespace

void SecondOrderResonator::Reset() noexcept {
  z1 = 0.0F;
  z2 = 0.0F;
}

void SecondOrderResonator::ConfigureBandpass(float center_hz,
                                             float bandwidth_hz,
                                             float sample_rate_hz) noexcept {
  const float nyquist = sample_rate_hz * 0.48F;
  const float fc = std::clamp(center_hz, 80.0F, nyquist);
  const float bw = std::clamp(bandwidth_hz, 35.0F, 2400.0F);
  const float r = std::exp(-kPi * bw / sample_rate_hz);
  b = -(r * r);
  a = 2.0F * r * std::cos(2.0F * kPi * fc / sample_rate_hz);
  c = 1.0F - a - b;
}

void SecondOrderResonator::ConfigureAntiresonator(float center_hz,
                                                  float bandwidth_hz,
                                                  float sample_rate_hz) noexcept {
  ConfigureBandpass(center_hz, bandwidth_hz, sample_rate_hz);
  const float inv_c = (std::abs(c) > 1e-4F) ? (1.0F / c) : 1.0F;
  const float ap = a;
  const float bp = b;
  a = -ap * inv_c;
  b = -bp * inv_c;
  c = inv_c;
}

float SecondOrderResonator::ProcessBandpass(float input) noexcept {
  const float y = c * input + a * z1 + b * z2;
  z2 = z1;
  z1 = y;
  return y;
}

float SecondOrderResonator::ProcessAntiresonator(float input) noexcept {
  const float y = c * input + a * z1 + b * z2;
  z2 = z1;
  z1 = input;
  return y;
}

FormantSynthesizer::FormantSynthesizer(std::uint32_t sample_rate_hz)
    : sample_rate_hz_(std::max<std::uint32_t>(sample_rate_hz, 8000U)) {
  Reset();
}

void FormantSynthesizer::Reset() noexcept {
  res_f1_.Reset();
  res_f2_.Reset();
  res_f3_.Reset();
  res_f4_.Reset();
  res_f5_.Reset();
  res_nasal_pole_.Reset();
  res_nasal_zero_.Reset();
  res_frication_.Reset();
  dc_prev_in_ = 0.0F;
  dc_prev_out_ = 0.0F;
}

void FormantSynthesizer::ConfigureFrame(const KlattFrameParams& params) noexcept {
  const float sr = static_cast<float>(sample_rate_hz_);
  res_f1_.ConfigureBandpass(params.f1_hz, params.bw1_hz, sr);
  res_f2_.ConfigureBandpass(params.f2_hz, params.bw2_hz, sr);
  res_f3_.ConfigureBandpass(params.f3_hz, params.bw3_hz, sr);
  res_f4_.ConfigureBandpass(params.f4_hz, params.bw4_hz, sr);
  res_f5_.ConfigureBandpass(params.f5_hz, params.bw5_hz, sr);
  res_nasal_pole_.ConfigureBandpass(params.fn_hz, params.bwn_hz, sr);
  res_nasal_zero_.ConfigureAntiresonator(params.fn_hz * 1.45F, params.bwn_hz * 1.35F, sr);
  res_frication_.ConfigureBandpass(params.fric_center_hz, params.fric_bw_hz, sr);
}

float FormantSynthesizer::ProcessSample(float glottal,
                                        float aspiration,
                                        float frication,
                                        const KlattFrameParams& params) noexcept {
  const float cascade_in =
      glottal * params.av_gain + aspiration * params.ah_gain;

  // Cascade formant tract: F5 -> F4 -> F3 -> F2 -> F1 (with optional nasal branch)
  float tract = res_f5_.ProcessBandpass(cascade_in);
  tract = res_f4_.ProcessBandpass(tract);
  tract = res_f3_.ProcessBandpass(tract);
  tract = res_f2_.ProcessBandpass(tract);
  tract = res_f1_.ProcessBandpass(tract);

  if (params.an_gain > 0.01F) {
    const float nasal_zero = res_nasal_zero_.ProcessAntiresonator(tract);
    const float nasal_pole = res_nasal_pole_.ProcessBandpass(cascade_in);
    const float mix = std::clamp(params.an_gain, 0.0F, 0.9F);
    tract = (1.0F - 0.45F * mix) * nasal_zero + 0.55F * mix * nasal_pole;
  }

  // Parallel frication/burst path for unvoiced consonants & aspirate stops
  const float fric_out = res_frication_.ProcessBandpass(frication * (params.af_gain + params.stop_burst_gain));

  // Combine cascade vocal tract + parallel frication with slight metallic-robotic upper harmonic shine
  const float combined = tract * 0.48F + fric_out * 0.65F;

  // First-order DC blocker
  const float hp = combined - dc_prev_in_ + 0.992F * dc_prev_out_;
  dc_prev_in_ = combined;
  dc_prev_out_ = hp;

  return std::tanh(hp * 1.15F);
}

}  // namespace friday::tts
