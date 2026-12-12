#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <span>
#include <vector>

#include "friday/core/status.hpp"
#include "friday/language/language_pipeline.hpp"
#include "friday/stt/acoustic_model.hpp"
#include "friday/stt/audio_preprocessor.hpp"
#include "friday/stt/mfcc_extractor.hpp"
#include "friday/stt/phoneme_inventory.hpp"
#include "friday/stt/recognition_result.hpp"
#include "friday/stt/speech_decoder.hpp"
#include "friday/stt/voice_activity_detector.hpp"

namespace friday::stt {

struct SttFrameUpdate {
  VadEvent vad_event{VadEvent::Silence};
  bool has_partial{false};
  bool has_final{false};
  RecognitionResult result{};
};

struct SttEngineStats {
  bool initialized{false};
  bool speech_active{false};
  bool corpus_trained{false};
  std::size_t lexicon_entries{0};
  std::size_t buffered_samples{0};
  std::size_t buffered_mfcc_frames{0};
  std::uint64_t total_frames_processed{0};
  std::uint64_t utterances_recognized{0};
};

// Streaming Custom C++23 Speech-to-Text Engine owned by FRIDAY.
// Keeps bounded utterance audio/feature buffers (never unbounded session memory).
class SttEngine {
 public:
  static constexpr std::size_t kMaxUtteranceSamples = 16000U * 10U;  // 10s cap = 320 KB
  static constexpr std::size_t kMaxMfccFrames = 1000U;               // 10s @ 10ms hop = ~52 KB

  SttEngine();

  [[nodiscard]] core::Status Initialize(
      language::LanguageUnderstandingPipeline* lang_pipeline = nullptr);
  void ResetSession() noexcept;
  void SetEndpointSilenceMs(std::uint32_t ms) noexcept;

  // Streams a cleaned 16 kHz mono frame into preprocessing -> VAD -> MFCC -> partial/final decode.
  [[nodiscard]] SttFrameUpdate ProcessFrame(std::span<const std::int16_t> pcm_16khz);

  // Forces immediate endpoint finalization of any currently buffered speech.
  [[nodiscard]] RecognitionResult FinalizeCurrentUtterance();

  [[nodiscard]] SttEngineStats GetStats() const;
  [[nodiscard]] const PhonemeInventory& inventory() const noexcept { return inventory_; }
  [[nodiscard]] AcousticModel& acoustic_model() noexcept { return acoustic_model_; }
  [[nodiscard]] const AcousticModel& acoustic_model() const noexcept { return acoustic_model_; }
  [[nodiscard]] MfccExtractor& mfcc_extractor() noexcept { return mfcc_; }
  [[nodiscard]] const MfccExtractor& mfcc_extractor() const noexcept { return mfcc_; }
  [[nodiscard]] SpeechDecoder& speech_decoder() noexcept { return speech_decoder_; }

 private:
  void ExtractPendingMfccsLocked();
  [[nodiscard]] RecognitionResult DecodeBufferedLocked(bool is_final);

  mutable std::mutex mutex_;
  PhonemeInventory inventory_;
  AudioPreprocessor preprocessor_;
  VoiceActivityDetector vad_;
  MfccExtractor mfcc_;
  AcousticModel acoustic_model_;
  SpeechDecoder speech_decoder_;

  // Bounded reusable scratch & utterance buffers
  std::vector<float> frame_clean_scratch_;
  std::vector<float> frame_preemph_scratch_;
  std::vector<std::int16_t> preroll_scratch_;
  std::vector<float> utterance_samples_;
  std::size_t mfcc_sample_cursor_{0};
  std::vector<MfccExtractor::StaticVector> utterance_mfccs_;

  bool initialized_{false};
  std::uint64_t frames_processed_{0};
  std::uint64_t utterances_recognized_{0};
  std::uint32_t frames_since_partial_{0};
};

}  // namespace friday::stt
