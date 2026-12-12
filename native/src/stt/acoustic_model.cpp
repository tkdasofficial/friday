#include "friday/stt/acoustic_model.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <limits>
#include <numeric>

#include "friday/database/hbin_database_io.hpp"
#include "friday/hbin/hbin_format.hpp"
#include "friday/tts/excitation_generator.hpp"
#include "friday/tts/formant_synthesizer.hpp"
#include "friday/tts/pitch_generator.hpp"

namespace friday::stt {

namespace {
constexpr float kNegInf = -1e18F;
constexpr float kTwoPi = 6.28318530718F;
constexpr std::uint32_t kAcousticBlockType = 0x0501U;
}  // namespace

void GaussianState::RecomputeNormConst() noexcept {
  double sum_log_inv_var = 0.0;
  for (std::size_t d = 0U; d < MfccExtractor::kNumCoeffs; ++d) {
    const float iv = std::max(inv_var[d], 1e-4F);
    sum_log_inv_var += std::log(static_cast<double>(iv));
  }
  const double d_log_2pi =
      static_cast<double>(MfccExtractor::kNumCoeffs) * std::log(static_cast<double>(kTwoPi));
  log_norm_const = static_cast<float>(-0.5 * (d_log_2pi - sum_log_inv_var));
}

float GaussianState::LogLikelihood(const MfccExtractor::StaticVector& feat) const noexcept {
  double quad = 0.0;
  for (std::size_t d = 0U; d < MfccExtractor::kNumCoeffs; ++d) {
    const double diff = static_cast<double>(feat[d] - mean[d]);
    quad += diff * diff * static_cast<double>(inv_var[d]);
  }
  return log_norm_const - 0.5F * static_cast<float>(quad);
}

AcousticModel::AcousticModel(const PhonemeInventory& inventory)
    : inventory_(inventory) {
  InitializeFromAcousticPriors();
}

void AcousticModel::InitializeFromAcousticPriors() {
  const auto& specs = inventory_.All();
  hmms_.resize(specs.size());

  // Generate clean deterministic acoustic prototypes from each phoneme's physical
  // articulatory targets via our own formant synthesizer, then extract actual MFCC centroids.
  MfccExtractor mfcc;
  tts::PitchGenerator pitch;
  tts::ExcitationGenerator excite;
  tts::FormantSynthesizer synth(MfccExtractor::kSampleRateHz);

  constexpr std::size_t kProtoSamples = 1440U;  // 90 ms -> ~7 MFCC frames
  std::vector<float> proto(kProtoSamples, 0.0F);

  for (std::size_t i = 0U; i < specs.size(); ++i) {
    const auto& sp = specs[i];
    auto& hmm = hmms_[i];
    hmm.phoneme_id = sp.id;
    hmm.log_self_loop = {-0.38F, -0.28F, -0.42F};
    hmm.log_advance = {-1.15F, -1.40F, -1.08F};

    if (sp.kind == PhonemeClass::Silence) {
      std::fill(proto.begin(), proto.end(), 0.0F);
      for (std::size_t n = 0U; n < kProtoSamples; ++n) {
        proto[n] = (n % 2U == 0U ? 1e-4F : -1e-4F);
      }
      const auto seq = mfcc.ExtractSequence(proto);
      const auto cent = seq.empty() ? MfccExtractor::StaticVector{} : seq[0];
      for (std::size_t st = 0U; st < PhonemeHmm::kStates; ++st) {
        hmm.states[st].mean = cent;
        hmm.states[st].inv_var.fill(0.18F);
        hmm.states[st].RecomputeNormConst();
      }
      continue;
    }

    pitch.Reset();
    excite.Reset();
    synth.Reset();

    tts::KlattFrameParams fp{};
    fp.f0_hz = 212.0F;
    fp.f1_hz = sp.f1_hz;
    fp.f2_hz = sp.f2_hz;
    fp.f3_hz = sp.f3_hz;
    fp.f4_hz = sp.f4_hz;
    fp.bw1_hz = sp.bw1_hz;
    fp.bw2_hz = sp.bw2_hz;
    fp.bw3_hz = sp.bw3_hz;
    fp.fric_center_hz = sp.fric_center_hz;
    fp.fric_bw_hz = sp.fric_bw_hz;
    fp.av_gain = sp.av_gain;
    fp.af_gain = sp.af_gain;
    fp.ah_gain = sp.ah_gain;
    fp.an_gain = sp.an_gain;
    fp.voiced = sp.voiced;
    synth.ConfigureFrame(fp);

    for (std::size_t n = 0U; n < kProtoSamples; ++n) {
      const float phase = pitch.StepPhase(fp.f0_hz, MfccExtractor::kSampleRateHz);
      const auto ex = excite.Step(phase, fp.open_quotient, fp.voiced,
                                  fp.ah_gain > 0.01F, fp.af_gain > 0.01F || sp.stop_burst);
      proto[n] = synth.ProcessSample(ex.glottal_sample, ex.aspiration_noise, ex.frication_noise, fp);
    }

    const auto seq = mfcc.ExtractSequence(proto);
    const std::size_t nf = seq.size();
    for (std::size_t st = 0U; st < PhonemeHmm::kStates; ++st) {
      MfccExtractor::StaticVector mean{};
      if (nf > 0U) {
        const std::size_t f_idx = std::min<std::size_t>((st * nf) / PhonemeHmm::kStates, nf - 1U);
        mean = seq[f_idx];
      }
      hmm.states[st].mean = mean;
      // Calibrated variance tolerances across real speakers vs prototype formants
      hmm.states[st].inv_var.fill(0.085F);
      hmm.states[st].inv_var[0] = 0.045F;  // Energy coefficient tolerates loudness variance
      hmm.states[st].RecomputeNormConst();
    }
  }

  corpus_trained_ = false;
  utterances_trained_ = 0U;
}

float AcousticModel::LogEmission(std::uint16_t phoneme_id,
                                 std::size_t state_idx,
                                 const MfccExtractor::StaticVector& feat) const noexcept {
  if (phoneme_id >= hmms_.size() || state_idx >= PhonemeHmm::kStates) {
    return kNegInf;
  }
  return hmms_[phoneme_id].states[state_idx].LogLikelihood(feat);
}

const PhonemeHmm& AcousticModel::GetHmm(std::uint16_t phoneme_id) const noexcept {
  if (phoneme_id < hmms_.size()) {
    return hmms_[phoneme_id];
  }
  return hmms_[0];
}

AcousticTrainingMetrics AcousticModel::TrainViterbiEm(
    const std::vector<LabeledUtteranceSample>& samples,
    std::uint32_t epochs) {
  AcousticTrainingMetrics metrics{};
  metrics.epochs_run = epochs;
  metrics.utterances_used = static_cast<std::uint32_t>(samples.size());
  if (samples.empty() || epochs == 0U) {
    return metrics;
  }

  const std::size_t n_ph = hmms_.size();
  const std::size_t n_st = PhonemeHmm::kStates;

  for (std::uint32_t ep = 0U; ep < epochs; ++ep) {
    std::vector<std::array<MfccExtractor::StaticVector, PhonemeHmm::kStates>> sum_feat(n_ph);
    std::vector<std::array<MfccExtractor::StaticVector, PhonemeHmm::kStates>> sum_sq(n_ph);
    std::vector<std::array<std::uint64_t, PhonemeHmm::kStates>> count_st(n_ph);
    std::vector<std::array<std::uint64_t, PhonemeHmm::kStates>> self_trans(n_ph);
    std::vector<std::array<std::uint64_t, PhonemeHmm::kStates>> adv_trans(n_ph);

    double total_ll = 0.0;
    std::uint64_t total_frames = 0U;

    for (const auto& smp : samples) {
      if (smp.mfccs.empty() || smp.phoneme_sequence.empty()) {
        continue;
      }
      const std::size_t T = smp.mfccs.size();
      const std::size_t M = smp.phoneme_sequence.size();
      const std::size_t S = M * n_st;
      if (T < M) {
        continue;
      }

      std::vector<float> dp_prev(S, kNegInf);
      std::vector<float> dp_cur(S, kNegInf);
      std::vector<std::vector<std::uint32_t>> bp(T, std::vector<std::uint32_t>(S, 0U));

      const std::uint16_t p0 = smp.phoneme_sequence[0];
      dp_prev[0] = LogEmission(p0, 0U, smp.mfccs[0]);

      for (std::size_t t = 1U; t < T; ++t) {
        std::fill(dp_cur.begin(), dp_cur.end(), kNegInf);
        for (std::size_t s = 0U; s < S; ++s) {
          const std::size_t m_idx = s / n_st;
          const std::size_t st_idx = s % n_st;
          const std::uint16_t pid = smp.phoneme_sequence[m_idx];
          const float emit = LogEmission(pid, st_idx, smp.mfccs[t]);

          float best = dp_prev[s] + hmms_[pid].log_self_loop[st_idx];
          std::uint32_t best_prev = static_cast<std::uint32_t>(s);

          if (s > 0U) {
            const std::size_t prev_m = (s - 1U) / n_st;
            const std::size_t prev_st = (s - 1U) % n_st;
            const std::uint16_t prev_pid = smp.phoneme_sequence[prev_m];
            const float adv = dp_prev[s - 1U] + hmms_[prev_pid].log_advance[prev_st];
            if (adv > best) {
              best = adv;
              best_prev = static_cast<std::uint32_t>(s - 1U);
            }
          }
          dp_cur[s] = best + emit;
          bp[t][s] = best_prev;
        }
        dp_prev.swap(dp_cur);
      }

      const float utt_ll = dp_prev[S - 1U];
      if (utt_ll <= kNegInf * 0.5F) {
        continue;
      }
      total_ll += static_cast<double>(utt_ll);
      total_frames += T;

      // Backtrack alignment and accumulate sufficient statistics
      std::vector<std::uint32_t> path(T, 0U);
      path[T - 1U] = static_cast<std::uint32_t>(S - 1U);
      for (std::size_t t = T - 1U; t > 0U; --t) {
        path[t - 1U] = bp[t][path[t]];
      }

      for (std::size_t t = 0U; t < T; ++t) {
        const std::size_t s = path[t];
        const std::uint16_t pid = smp.phoneme_sequence[s / n_st];
        const std::size_t st = s % n_st;
        ++count_st[pid][st];
        for (std::size_t d = 0U; d < MfccExtractor::kNumCoeffs; ++d) {
          const float x = smp.mfccs[t][d];
          sum_feat[pid][st][d] += x;
          sum_sq[pid][st][d] += x * x;
        }
        if (t > 0U) {
          const std::size_t ps = path[t - 1U];
          const std::uint16_t ppid = smp.phoneme_sequence[ps / n_st];
          const std::size_t pst = ps % n_st;
          if (ps == s) {
            ++self_trans[pid][st];
          } else {
            ++adv_trans[ppid][pst];
          }
        }
      }
    }

    const double avg_ll =
        (total_frames > 0U) ? (total_ll / static_cast<double>(total_frames)) : 0.0;
    if (ep == 0U) {
      metrics.avg_log_likelihood_before = avg_ll;
    }

    // M-step with MAP smoothing toward prior means/variances so sparse phonemes stay stable
    for (std::size_t pid = 0U; pid < n_ph; ++pid) {
      for (std::size_t st = 0U; st < n_st; ++st) {
        const std::uint64_t cnt = count_st[pid][st];
        if (cnt > 0U) {
          const float n_f = static_cast<float>(cnt);
          const float prior_weight = 2.0F;
          for (std::size_t d = 0U; d < MfccExtractor::kNumCoeffs; ++d) {
            const float emp_mean = sum_feat[pid][st][d] / n_f;
            const float new_mean =
                (emp_mean * n_f + hmms_[pid].states[st].mean[d] * prior_weight) /
                (n_f + prior_weight);
            const float emp_var =
                std::max(0.25F, (sum_sq[pid][st][d] / n_f) - (emp_mean * emp_mean));
            const float prior_var = 1.0F / std::max(hmms_[pid].states[st].inv_var[d], 1e-3F);
            const float smooth_var =
                (emp_var * n_f + prior_var * prior_weight) / (n_f + prior_weight);
            hmms_[pid].states[st].mean[d] = new_mean;
            hmms_[pid].states[st].inv_var[d] = 1.0F / std::clamp(smooth_var, 0.25F, 64.0F);
          }
          hmms_[pid].states[st].RecomputeNormConst();

          const std::uint64_t sc = self_trans[pid][st];
          const std::uint64_t ac = adv_trans[pid][st];
          const double denom = static_cast<double>(sc + ac + 2ULL);
          hmms_[pid].log_self_loop[st] =
              static_cast<float>(std::log((static_cast<double>(sc) + 1.0) / denom));
          hmms_[pid].log_advance[st] =
              static_cast<float>(std::log((static_cast<double>(ac) + 1.0) / denom));
        }
      }
    }

    metrics.avg_log_likelihood_after = avg_ll;
  }

  // Final post-update evaluation pass so `after` reflects final updated weights
  double post_ll = 0.0;
  std::uint64_t post_frames = 0U;
  for (const auto& smp : samples) {
    if (smp.mfccs.empty() || smp.phoneme_sequence.empty()) continue;
    const std::size_t T = smp.mfccs.size();
    const std::size_t S = smp.phoneme_sequence.size() * n_st;
    if (T < smp.phoneme_sequence.size()) continue;
    std::vector<float> dp_prev(S, kNegInf), dp_cur(S, kNegInf);
    dp_prev[0] = LogEmission(smp.phoneme_sequence[0], 0U, smp.mfccs[0]);
    for (std::size_t t = 1U; t < T; ++t) {
      std::fill(dp_cur.begin(), dp_cur.end(), kNegInf);
      for (std::size_t s = 0U; s < S; ++s) {
        const std::uint16_t pid = smp.phoneme_sequence[s / n_st];
        const std::size_t st = s % n_st;
        float best = dp_prev[s] + hmms_[pid].log_self_loop[st];
        if (s > 0U) {
          const std::uint16_t ppid = smp.phoneme_sequence[(s - 1U) / n_st];
          const std::size_t pst = (s - 1U) % n_st;
          best = std::max(best, dp_prev[s - 1U] + hmms_[ppid].log_advance[pst]);
        }
        dp_cur[s] = best + LogEmission(pid, st, smp.mfccs[t]);
      }
      dp_prev.swap(dp_cur);
    }
    if (dp_prev[S - 1U] > kNegInf * 0.5F) {
      post_ll += static_cast<double>(dp_prev[S - 1U]);
      post_frames += T;
    }
  }
  if (post_frames > 0U) {
    metrics.avg_log_likelihood_after = post_ll / static_cast<double>(post_frames);
  }

  corpus_trained_ = true;
  utterances_trained_ += static_cast<std::uint32_t>(samples.size());
  return metrics;
}

core::Status AcousticModel::SaveToHbin(const std::filesystem::path& path) const {
  std::vector<std::vector<std::uint8_t>> blocks;
  blocks.reserve(hmms_.size());

  for (const auto& hmm : hmms_) {
    hbin::ByteWriter w;
    w.WriteU16(hmm.phoneme_id);
    w.WriteU8(corpus_trained_ ? 1U : 0U);
    w.WriteU32(utterances_trained_);
    for (std::size_t st = 0U; st < PhonemeHmm::kStates; ++st) {
      w.WriteU32(std::bit_cast<std::uint32_t>(hmm.log_self_loop[st]));
      w.WriteU32(std::bit_cast<std::uint32_t>(hmm.log_advance[st]));
      w.WriteU32(std::bit_cast<std::uint32_t>(hmm.states[st].log_norm_const));
      for (std::size_t d = 0U; d < MfccExtractor::kNumCoeffs; ++d) {
        w.WriteU32(std::bit_cast<std::uint32_t>(hmm.states[st].mean[d]));
        w.WriteU32(std::bit_cast<std::uint32_t>(hmm.states[st].inv_var[d]));
      }
    }
    auto blk_res = hbin::EncodeBlock(static_cast<hbin::BlockType>(kAcousticBlockType), w.buffer(), 0U);
    if (!blk_res.ok()) {
      return blk_res.status;
    }
    blocks.push_back(std::move(blk_res.value));
  }

  auto file_res = hbin::EncodeHbinFile(
      hbin::FileType::ConversationRecord,
      corpus_trained_ ? 1U : 0U,
      blocks);
  if (!file_res.ok()) {
    return file_res.status;
  }

  std::error_code ec;
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path(), ec);
  }
  const auto tmp = path.string() + ".tmp";
  {
    std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
      return core::Status::Error(core::ErrorCode::IoError, "Cannot open acoustic model HBIN temp file");
    }
    ofs.write(reinterpret_cast<const char*>(file_res.value.data()),
              static_cast<std::streamsize>(file_res.value.size()));
    ofs.flush();
    if (!ofs) {
      return core::Status::Error(core::ErrorCode::IoError, "Failed writing acoustic model HBIN");
    }
  }
  std::filesystem::rename(tmp, path, ec);
  if (ec) {
    return core::Status::Error(core::ErrorCode::IoError, "Failed atomic rename of acoustic HBIN");
  }
  return core::Status::Ok();
}

core::Status AcousticModel::LoadFromHbin(const std::filesystem::path& path) {
  auto blocks_res = database::HbinDatabaseReader::ReadAllBlocks(path);
  if (!blocks_res.ok()) {
    return blocks_res.status;
  }
  if (blocks_res.value.size() != hmms_.size()) {
    return core::Status::Error(core::ErrorCode::ModelIncompatible,
                               "Acoustic HBIN phoneme count mismatch");
  }

  std::vector<PhonemeHmm> loaded(hmms_.size());
  bool any_corpus = false;
  std::uint32_t utt_cnt = 0U;

  for (std::size_t i = 0U; i < blocks_res.value.size(); ++i) {
    const auto& raw_blk = blocks_res.value[i];
    if (raw_blk.size() < hbin::kBlockHeaderSize) {
      return core::Status::Error(core::ErrorCode::StorageCorruption, "Truncated acoustic HBLK");
    }
    auto hdr = hbin::ParseBlockHeader(std::span<const std::uint8_t>(raw_blk).first(hbin::kBlockHeaderSize));
    if (!hdr.ok()) {
      return hdr.status;
    }
    hbin::ByteReader r(std::span<const std::uint8_t>(raw_blk).subspan(hbin::kBlockHeaderSize));
    PhonemeHmm hmm{};
    std::uint8_t c_flag = 0U;
    std::uint32_t u_cnt = 0U;
    if (!r.ReadU16(hmm.phoneme_id) || !r.ReadU8(c_flag) || !r.ReadU32(u_cnt)) {
      return core::Status::Error(core::ErrorCode::StorageCorruption, "Malformed acoustic HBLK header");
    }
    any_corpus = (c_flag != 0U);
    utt_cnt = u_cnt;
    for (std::size_t st = 0U; st < PhonemeHmm::kStates; ++st) {
      std::uint32_t u_sl = 0U, u_av = 0U, u_ln = 0U;
      if (!r.ReadU32(u_sl) || !r.ReadU32(u_av) || !r.ReadU32(u_ln)) {
        return core::Status::Error(core::ErrorCode::StorageCorruption, "Truncated HMM state");
      }
      hmm.log_self_loop[st] = std::bit_cast<float>(u_sl);
      hmm.log_advance[st] = std::bit_cast<float>(u_av);
      hmm.states[st].log_norm_const = std::bit_cast<float>(u_ln);
      for (std::size_t d = 0U; d < MfccExtractor::kNumCoeffs; ++d) {
        std::uint32_t um = 0U, uiv = 0U;
        if (!r.ReadU32(um) || !r.ReadU32(uiv)) {
          return core::Status::Error(core::ErrorCode::StorageCorruption, "Truncated Gaussian param");
        }
        hmm.states[st].mean[d] = std::bit_cast<float>(um);
        hmm.states[st].inv_var[d] = std::bit_cast<float>(uiv);
      }
    }
    loaded[i] = hmm;
  }

  hmms_ = std::move(loaded);
  corpus_trained_ = any_corpus;
  utterances_trained_ = utt_cnt;
  return core::Status::Ok();
}

}  // namespace friday::stt
