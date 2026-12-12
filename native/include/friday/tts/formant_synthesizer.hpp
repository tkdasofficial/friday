#pragma once

#include <array>
#include <cstdint>

namespace friday::tts {

struct SecondOrderResonator {
  float a{0.0F};
  float b{0.0F};
  float c{0.0F};
  float z1{0.0F};
  float z2{0.0F};

  void ConfigureBandpass(float center_hz, float bandwidth_hz, float sample_rate_hz) noexcept;
  void ConfigureAntiresonator(float center_hz, float bandwidth_hz, float sample_rate_hz) noexcept;
  float ProcessBandpass(float input) noexcept;
  float ProcessAntiresonator(float input) noexcept;
  void Reset() noexcept;
};

struct KlattFrameParams {
  float f0_hz{212.0F};
  float f1_hz{500.0F};
  float f2_hz{1650.0F};
  float f3_hz{2850.0F};
  float f4_hz{3850.0F};
  float f5_hz{4550.0F};
  float bw1_hz{65.0F};
  float bw2_hz{95.0F};
  float bw3_hz{145.0F};
  float bw4_hz{220.0F};
  float bw5_hz{320.0F};
  float fn_hz{310.0F};
  float bwn_hz{95.0F};
  float fric_center_hz{3600.0F};
  float fric_bw_hz{900.0F};
  float av_gain{0.0F};
  float af_gain{0.0F};
  float ah_gain{0.0F};
  float an_gain{0.0F};
  float stop_burst_gain{0.0F};
  float open_quotient{0.56F};
  bool voiced{false};
};

// Original Klatt-style Cascade/Parallel Formant Resonator Bank for 16 kHz female robotic voice.
class FormantSynthesizer {
 public:
  explicit FormantSynthesizer(std::uint32_t sample_rate_hz = 16000U);

  void Reset() noexcept;
  void ConfigureFrame(const KlattFrameParams& params) noexcept;

  // Steps the formant vocal tract filter bank by one sample and returns normalized [-1, 1] output.
  float ProcessSample(float glottal, float aspiration, float frication,
                      const KlattFrameParams& params) noexcept;

 private:
  std::uint32_t sample_rate_hz_{16000U};
  // Cascade vocal-tract resonators F1..F5 + nasal pole/zero
  SecondOrderResonator res_f1_;
  SecondOrderResonator res_f2_;
  SecondOrderResonator res_f3_;
  SecondOrderResonator res_f4_;
  SecondOrderResonator res_f5_;
  SecondOrderResonator res_nasal_pole_;
  SecondOrderResonator res_nasal_zero_;
  // Parallel frication resonator & post-emphasis DC blocker
  SecondOrderResonator res_frication_;
  float dc_prev_in_{0.0F};
  float dc_prev_out_{0.0F};
};

}  // namespace friday::tts
