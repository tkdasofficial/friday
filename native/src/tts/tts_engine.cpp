#include "friday/tts/tts_engine.hpp"

#include <algorithm>
#include <cmath>

namespace friday::tts {

namespace {

float Lerp(float a, float b, float t) noexcept {
  return a + (b - a) * std::clamp(t, 0.0F, 1.0F);
}

}  // namespace

TtsEngine::TtsEngine()
    : g2p_(inventory_),
      duration_ctrl_(inventory_),
      formant_synth_(kSampleRateHz) {}

TtsEngine::TtsEngine(const VoiceProfile& profile)
    : profile_(profile),
      g2p_(inventory_),
      duration_ctrl_(inventory_),
      formant_synth_(kSampleRateHz) {}

void TtsEngine::SetVoiceProfile(const VoiceProfile& profile) {
  std::lock_guard lock(mutex_);
  profile_ = profile;
}

VoiceProfile TtsEngine::GetVoiceProfile() const {
  std::lock_guard lock(mutex_);
  return profile_;
}

core::Status TtsEngine::BeginUtterance(std::string_view text,
                                       language::LanguageCode lang,
                                       std::string_view prosody_hint) {
  std::lock_guard lock(mutex_);
  if (text.empty()) {
    return core::Status::Error(core::ErrorCode::InvalidArgument,
                               "Cannot synthesize empty utterance");
  }

  const std::string normalized = normalizer_.NormalizeForSpeech(text, lang);
  const auto phonemes = g2p_.Convert(normalized, lang);
  ++utterance_counter_;
  active_phonemes_ = duration_ctrl_.ComputeDurations(
      phonemes, profile_.speaking_rate, profile_.pause_scale, utterance_counter_);
  active_prosody_ = prosody_ctrl_.GenerateContour(
      active_phonemes_, profile_, prosody_hint, utterance_counter_);

  pitch_gen_.Reset();
  excitation_gen_.Reset();
  formant_synth_.Reset();
  phoneme_idx_ = 0U;
  sample_in_phoneme_ = 0U;
  phoneme_total_samples_ =
      active_phonemes_.empty()
          ? 0U
          : std::max<std::size_t>(
                1U, static_cast<std::size_t>(std::lround(
                        active_phonemes_[0].duration_ms * (kSampleRateHz / 1000.0F))));
  samples_synthesized_ = 0U;
  cancelled_ = false;
  active_ = !active_phonemes_.empty();
  return core::Status::Ok();
}

KlattFrameParams TtsEngine::BuildFrameParams(const TimedPhoneme& cur,
                                             const TimedPhoneme* next,
                                             float progress,
                                             float f0_hz,
                                             float amp_scale) const noexcept {
  const auto& sc = inventory_.Get(cur.phoneme_id);
  const float scale_f = profile_.formant_scale;
  const float scale_bw = profile_.bandwidth_scale;
  const bool is_sil = cur.silence_pause || (sc.kind == stt::PhonemeClass::Silence);

  KlattFrameParams p{};
  p.f0_hz = f0_hz;
  p.open_quotient = profile_.open_quotient;
  p.voiced = !is_sil && sc.voiced;

  if (is_sil) {
    p.f1_hz = 500.0F * scale_f;
    p.f2_hz = 1650.0F * scale_f;
    p.f3_hz = 2850.0F;
    p.f4_hz = 3850.0F;
    p.f5_hz = 4550.0F;
    p.bw1_hz = 100.0F;
    p.bw2_hz = 140.0F;
    p.bw3_hz = 200.0F;
    return p;
  }

  // Coarticulate in last 25% of phoneme toward next non-silence target
  float blend = 0.0F;
  const stt::PhonemeSpec* sn = &sc;
  if (next && !next->silence_pause && progress > 0.75F) {
    sn = &inventory_.Get(next->phoneme_id);
    if (sn->kind != stt::PhonemeClass::Silence) {
      blend = (progress - 0.75F) / 0.25F * 0.45F;
    }
  }

  // Note: PhonemeInventory baseline formants already reflect female tract geometry,
  // apply subtle user-profile scale relative to baseline 1.16F.
  const float rel_f = scale_f / 1.16F;
  p.f1_hz = Lerp(sc.f1_hz, sn->f1_hz, blend) * rel_f;
  p.f2_hz = Lerp(sc.f2_hz, sn->f2_hz, blend) * rel_f;
  p.f3_hz = Lerp(sc.f3_hz, sn->f3_hz, blend) * rel_f;
  p.f4_hz = Lerp(sc.f4_hz, sn->f4_hz, blend) * rel_f;
  p.f5_hz = 4550.0F * rel_f;

  // Diphthong internal formant glide (/AI/, /AU/, /OY/)
  if (sc.symbol == "AI") {
    p.f1_hz = Lerp(790.0F, 360.0F, progress) * rel_f;
    p.f2_hz = Lerp(1360.0F, 2450.0F, progress) * rel_f;
  } else if (sc.symbol == "AU") {
    p.f1_hz = Lerp(760.0F, 410.0F, progress) * rel_f;
    p.f2_hz = Lerp(1340.0F, 920.0F, progress) * rel_f;
  } else if (sc.symbol == "OY") {
    p.f1_hz = Lerp(590.0F, 350.0F, progress) * rel_f;
    p.f2_hz = Lerp(980.0F, 2400.0F, progress) * rel_f;
  }

  p.bw1_hz = sc.bw1_hz * scale_bw;
  p.bw2_hz = sc.bw2_hz * scale_bw;
  p.bw3_hz = sc.bw3_hz * scale_bw;
  p.bw4_hz = 220.0F * scale_bw;
  p.bw5_hz = 320.0F * scale_bw;
  p.fn_hz = 310.0F * rel_f;
  p.bwn_hz = 95.0F * scale_bw;
  p.fric_center_hz = sc.fric_center_hz;
  p.fric_bw_hz = sc.fric_bw_hz;

  // Smooth amplitude envelope (prevent clicks at segment onset/offset)
  float env = 1.0F;
  if (progress < 0.08F) {
    env = progress / 0.08F;
  } else if (progress > 0.92F) {
    env = (1.0F - progress) / 0.08F;
  }

  // Stops have a silent closure in [0..0.48], crisp burst in [0.48..0.68], and aspiration tail
  if (sc.stop_burst) {
    if (progress < 0.45F) {
      p.av_gain = sc.voiced ? sc.av_gain * 0.25F * amp_scale : 0.0F;
      p.af_gain = 0.0F;
      p.ah_gain = 0.0F;
      p.stop_burst_gain = 0.0F;
    } else if (progress < 0.68F) {
      p.av_gain = sc.voiced ? sc.av_gain * 0.65F * amp_scale : 0.0F;
      p.af_gain = sc.af_gain * amp_scale;
      p.ah_gain = sc.ah_gain * 0.65F * amp_scale;
      p.stop_burst_gain = 0.55F * amp_scale;
    } else {
      p.av_gain = sc.voiced ? sc.av_gain * amp_scale : 0.0F;
      p.af_gain = sc.af_gain * 0.35F * amp_scale;
      p.ah_gain = sc.aspirated ? sc.ah_gain * 1.15F * amp_scale : sc.ah_gain * 0.5F * amp_scale;
      p.stop_burst_gain = 0.0F;
    }
  } else {
    p.av_gain = sc.av_gain * env * amp_scale;
    p.af_gain = sc.af_gain * env * amp_scale * profile_.spectral_brightness;
    p.ah_gain = sc.ah_gain * env * amp_scale;
    p.an_gain = sc.an_gain;
  }

  return p;
}

std::size_t TtsEngine::SynthesizeNextChunk(std::span<std::int16_t> out_pcm,
                                           bool* finished_out) {
  std::lock_guard lock(mutex_);
  if (finished_out) {
    *finished_out = false;
  }
  if (!active_ || cancelled_ || out_pcm.empty()) {
    if (finished_out) {
      *finished_out = !active_ || cancelled_;
    }
    return 0U;
  }

  std::size_t written = 0U;
  while (written < out_pcm.size() && phoneme_idx_ < active_phonemes_.size()) {
    const auto& cur = active_phonemes_[phoneme_idx_];
    const TimedPhoneme* next =
        (phoneme_idx_ + 1U < active_phonemes_.size()) ? &active_phonemes_[phoneme_idx_ + 1U]
                                                      : nullptr;
    const auto& prosody = active_prosody_[phoneme_idx_];

    const std::size_t remaining_in_phoneme = phoneme_total_samples_ - sample_in_phoneme_;
    const std::size_t step_samples =
        std::min({kSubFrameSamples, out_pcm.size() - written, remaining_in_phoneme});

    const float progress =
        static_cast<float>(sample_in_phoneme_) / static_cast<float>(phoneme_total_samples_);
    const auto params = BuildFrameParams(cur, next, progress, prosody.f0_hz, prosody.amplitude_scale);
    formant_synth_.ConfigureFrame(params);

    const bool has_aspiration = params.ah_gain > 0.01F;
    const bool has_frication = (params.af_gain + params.stop_burst_gain) > 0.01F;

    for (std::size_t i = 0U; i < step_samples; ++i) {
      const float phase = pitch_gen_.StepPhase(params.f0_hz, kSampleRateHz);
      const auto ex = excitation_gen_.Step(phase, params.open_quotient, params.voiced,
                                           has_aspiration, has_frication);
      const float sample = formant_synth_.ProcessSample(
          ex.glottal_sample, ex.aspiration_noise, ex.frication_noise, params);
      out_pcm[written + i] = PcmGenerator::FloatToPcm16(sample, profile_.loudness_gain);
    }

    written += step_samples;
    sample_in_phoneme_ += step_samples;
    samples_synthesized_ += step_samples;

    if (sample_in_phoneme_ >= phoneme_total_samples_) {
      ++phoneme_idx_;
      sample_in_phoneme_ = 0U;
      if (phoneme_idx_ < active_phonemes_.size()) {
        phoneme_total_samples_ = std::max<std::size_t>(
            1U, static_cast<std::size_t>(std::lround(
                    active_phonemes_[phoneme_idx_].duration_ms * (kSampleRateHz / 1000.0F))));
      }
    }
  }

  const bool finished = (phoneme_idx_ >= active_phonemes_.size());
  if (finished) {
    active_ = false;
  }
  if (finished_out) {
    *finished_out = finished;
  }
  return written;
}

void TtsEngine::Cancel() noexcept {
  std::lock_guard lock(mutex_);
  cancelled_ = true;
  active_ = false;
  active_phonemes_.clear();
  active_prosody_.clear();
  phoneme_idx_ = 0U;
  sample_in_phoneme_ = 0U;
}

void TtsEngine::Reset() noexcept {
  std::lock_guard lock(mutex_);
  cancelled_ = false;
  active_ = false;
  active_phonemes_.clear();
  active_prosody_.clear();
  phoneme_idx_ = 0U;
  sample_in_phoneme_ = 0U;
  phoneme_total_samples_ = 0U;
  pitch_gen_.Reset();
  excitation_gen_.Reset();
  formant_synth_.Reset();
}

bool TtsEngine::IsActive() const noexcept {
  std::lock_guard lock(mutex_);
  return active_;
}

TtsStreamStatus TtsEngine::GetStatus() const noexcept {
  std::lock_guard lock(mutex_);
  return TtsStreamStatus{
      .active = active_,
      .cancelled = cancelled_,
      .current_phoneme_index = phoneme_idx_,
      .total_phonemes = active_phonemes_.size(),
      .samples_synthesized = samples_synthesized_,
  };
}

}  // namespace friday::tts
