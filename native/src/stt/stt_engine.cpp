#include "friday/stt/stt_engine.hpp"

#include <algorithm>

namespace friday::stt {

SttEngine::SttEngine()
    : acoustic_model_(inventory_),
      speech_decoder_(inventory_, acoustic_model_),
      frame_clean_scratch_(640U, 0.0F),
      frame_preemph_scratch_(640U, 0.0F),
      preroll_scratch_(3200U, 0) {
  utterance_samples_.reserve(kMaxUtteranceSamples);
  utterance_mfccs_.reserve(kMaxMfccFrames);
}

core::Status SttEngine::Initialize(language::LanguageUnderstandingPipeline* lang_pipeline) {
  std::lock_guard lock(mutex_);
  speech_decoder_.BuildLexiconFromDatabase(lang_pipeline);
  ResetSession();
  initialized_ = true;
  return core::Status::Ok();
}

void SttEngine::ResetSession() noexcept {
  preprocessor_.Reset();
  vad_.Reset();
  utterance_samples_.clear();
  utterance_mfccs_.clear();
  mfcc_sample_cursor_ = 0U;
  frames_since_partial_ = 0U;
}

void SttEngine::SetEndpointSilenceMs(std::uint32_t ms) noexcept {
  std::lock_guard lock(mutex_);
  vad_.SetSilenceThresholdMs(ms);
}

void SttEngine::ExtractPendingMfccsLocked() {
  while (mfcc_sample_cursor_ + MfccExtractor::kWindowSamples <= utterance_samples_.size() &&
         utterance_mfccs_.size() < kMaxMfccFrames) {
    const auto span = std::span<const float>(utterance_samples_.data() + mfcc_sample_cursor_,
                                             MfccExtractor::kWindowSamples);
    utterance_mfccs_.push_back(mfcc_.ExtractFrame(span));
    mfcc_sample_cursor_ += MfccExtractor::kHopSamples;
  }
}

RecognitionResult SttEngine::DecodeBufferedLocked(bool is_final) {
  ExtractPendingMfccsLocked();
  auto res = speech_decoder_.DecodeUtterance(utterance_mfccs_, is_final);
  res.speech_duration_ms = static_cast<std::uint32_t>((utterance_samples_.size() * 1000ULL) / 16000ULL);
  if (is_final) {
    ++utterances_recognized_;
  }
  return res;
}

SttFrameUpdate SttEngine::ProcessFrame(std::span<const std::int16_t> pcm_16khz) {
  std::lock_guard lock(mutex_);
  SttFrameUpdate update{};
  if (pcm_16khz.empty()) {
    return update;
  }

  ++frames_processed_;
  const std::size_t n = std::min(pcm_16khz.size(), frame_clean_scratch_.size());
  const auto sub_in = pcm_16khz.first(n);
  const auto clean_span = std::span<float>(frame_clean_scratch_.data(), n);
  const auto pre_span = std::span<float>(frame_preemph_scratch_.data(), n);

  (void)preprocessor_.ProcessFrame(sub_in, clean_span, pre_span);
  const VadEvent ev = vad_.ProcessFrame(clean_span, sub_in);
  update.vad_event = ev;

  if (ev == VadEvent::SpeechStart) {
    utterance_samples_.clear();
    utterance_mfccs_.clear();
    mfcc_sample_cursor_ = 0U;
    frames_since_partial_ = 0U;

    const std::size_t pr_n = vad_.DrainPreRoll(preroll_scratch_);
    for (std::size_t i = 0U; i < pr_n && utterance_samples_.size() < kMaxUtteranceSamples; ++i) {
      utterance_samples_.push_back(static_cast<float>(preroll_scratch_[i]) / 32768.0F);
    }
    for (std::size_t i = 0U; i < n && utterance_samples_.size() < kMaxUtteranceSamples; ++i) {
      utterance_samples_.push_back(clean_span[i]);
    }
    ExtractPendingMfccsLocked();
    return update;
  }

  if (ev == VadEvent::SpeechContinue) {
    for (std::size_t i = 0U; i < n && utterance_samples_.size() < kMaxUtteranceSamples; ++i) {
      utterance_samples_.push_back(clean_span[i]);
    }
    ExtractPendingMfccsLocked();
    ++frames_since_partial_;
    if (frames_since_partial_ >= 12U && utterance_mfccs_.size() >= 10U) {
      frames_since_partial_ = 0U;
      update.has_partial = true;
      update.result = DecodeBufferedLocked(false);
    }
    return update;
  }

  if (ev == VadEvent::SpeechEnd) {
    ExtractPendingMfccsLocked();
    if (utterance_mfccs_.size() >= 3U) {
      update.has_final = true;
      update.result = DecodeBufferedLocked(true);
    }
    utterance_samples_.clear();
    utterance_mfccs_.clear();
    mfcc_sample_cursor_ = 0U;
    frames_since_partial_ = 0U;
  }

  return update;
}

RecognitionResult SttEngine::FinalizeCurrentUtterance() {
  std::lock_guard lock(mutex_);
  auto res = DecodeBufferedLocked(true);
  utterance_samples_.clear();
  utterance_mfccs_.clear();
  mfcc_sample_cursor_ = 0U;
  frames_since_partial_ = 0U;
  vad_.Reset();
  return res;
}

SttEngineStats SttEngine::GetStats() const {
  std::lock_guard lock(mutex_);
  return SttEngineStats{
      .initialized = initialized_,
      .speech_active = vad_.GetStatus().speech_active,
      .corpus_trained = acoustic_model_.IsCorpusTrained(),
      .lexicon_entries = speech_decoder_.hmm_decoder().LexiconSize(),
      .buffered_samples = utterance_samples_.size(),
      .buffered_mfcc_frames = utterance_mfccs_.size(),
      .total_frames_processed = frames_processed_,
      .utterances_recognized = utterances_recognized_,
  };
}

}  // namespace friday::stt
