#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <vector>

namespace friday::audio {

struct OutputSchedulerStats {
  bool playback_active{false};
  bool interrupted{false};
  std::size_t buffered_samples{0};
  std::size_t capacity_samples{0};
  std::uint64_t total_samples_queued{0};
  std::uint64_t total_samples_played{0};
  std::uint64_t underrun_events{0};
};

// Bounded PCM playback chunk scheduler with instant fade-out cancellation support.
class AudioOutputScheduler {
 public:
  // Default 2.0 seconds bounded queue at 16 kHz mono (64 KB, no full-response retention).
  explicit AudioOutputScheduler(std::size_t capacity_samples = 16000U * 2U);

  // Queues a synthesized PCM chunk. Returns samples accepted (may be < input if near cap).
  std::size_t EnqueueChunk(std::span<const std::int16_t> pcm_chunk) noexcept;

  // Reads up to out_chunk.size() samples for AudioTrack playback.
  // Returns >= 0 samples copied, or -1 if playback was interrupted/cancelled (caller should flush).
  std::ptrdiff_t PullChunk(std::span<std::int16_t> out_chunk, bool* playback_active_out = nullptr) noexcept;

  void MarkStreamStarted() noexcept;
  void MarkEndOfUtterance() noexcept;

  // Immediately cancels queued speech with a short 5 ms fade-out signal so no click occurs.
  void CancelAndFlush(bool due_to_barge_in) noexcept;
  void ClearInterruptFlag() noexcept;
  void Reset() noexcept;

  [[nodiscard]] bool HasQueuedSamples() const noexcept;
  [[nodiscard]] bool IsStreamActive() const noexcept;
  [[nodiscard]] bool ConsumeInterruptFlag() noexcept;
  [[nodiscard]] std::size_t AvailableSpace() const noexcept;
  [[nodiscard]] OutputSchedulerStats GetStats() const noexcept;

 private:
  mutable std::mutex mutex_;
  std::vector<std::int16_t> buffer_;
  std::size_t read_pos_{0};
  std::size_t write_pos_{0};
  std::size_t count_{0};
  bool stream_active_{false};
  bool end_of_utterance_{false};
  bool interrupted_{false};
  std::uint64_t total_queued_{0};
  std::uint64_t total_played_{0};
  std::uint64_t underruns_{0};
};

}  // namespace friday::audio
