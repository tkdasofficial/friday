#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <vector>

namespace friday::audio {

// Fixed-capacity bounded PCM sample ring buffer.
// Performs zero dynamic allocations after construction.
class AudioRingBuffer {
 public:
  explicit AudioRingBuffer(std::size_t capacity_samples = 16000U * 8U);

  // Pushes PCM samples into the bounded ring buffer. Overwrites oldest samples if full
  // and increments overrun_samples_ so real-time audio callbacks never block or allocate.
  std::size_t Push(std::span<const std::int16_t> samples) noexcept;

  // Pops up to max_samples into caller-supplied buffer. Returns samples read.
  std::size_t Pop(std::span<std::int16_t> out_samples) noexcept;

  // Copies up to max_samples of the most recent audio without advancing read head.
  std::size_t PeekRecent(std::span<std::int16_t> out_samples) const noexcept;

  void Clear() noexcept;

  [[nodiscard]] std::size_t Size() const noexcept;
  [[nodiscard]] std::size_t Capacity() const noexcept { return buffer_.size(); }
  [[nodiscard]] std::uint64_t OverrunSamples() const noexcept;

 private:
  mutable std::mutex mutex_;
  std::vector<std::int16_t> buffer_;
  std::size_t read_pos_{0};
  std::size_t write_pos_{0};
  std::size_t count_{0};
  std::uint64_t overrun_samples_{0};
};

}  // namespace friday::audio
