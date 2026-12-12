#include "friday/audio/audio_ring_buffer.hpp"

#include <algorithm>

namespace friday::audio {

AudioRingBuffer::AudioRingBuffer(std::size_t capacity_samples)
    : buffer_(std::max<std::size_t>(capacity_samples, 320U), 0) {}

std::size_t AudioRingBuffer::Push(std::span<const std::int16_t> samples) noexcept {
  std::lock_guard lock(mutex_);
  const std::size_t cap = buffer_.size();
  if (cap == 0U || samples.empty()) {
    return 0U;
  }

  // If incoming span exceeds total ring capacity, retain the newest `cap` samples.
  std::size_t offset = 0U;
  if (samples.size() > cap) {
    offset = samples.size() - cap;
    overrun_samples_ += offset;
  }

  for (std::size_t i = offset; i < samples.size(); ++i) {
    buffer_[write_pos_] = samples[i];
    write_pos_ = (write_pos_ + 1U) % cap;
    if (count_ < cap) {
      ++count_;
    } else {
      read_pos_ = (read_pos_ + 1U) % cap;
      ++overrun_samples_;
    }
  }
  return samples.size() - offset;
}

std::size_t AudioRingBuffer::Pop(std::span<std::int16_t> out_samples) noexcept {
  std::lock_guard lock(mutex_);
  const std::size_t to_read = std::min(out_samples.size(), count_);
  const std::size_t cap = buffer_.size();
  for (std::size_t i = 0U; i < to_read; ++i) {
    out_samples[i] = buffer_[read_pos_];
    read_pos_ = (read_pos_ + 1U) % cap;
  }
  count_ -= to_read;
  return to_read;
}

std::size_t AudioRingBuffer::PeekRecent(std::span<std::int16_t> out_samples) const noexcept {
  std::lock_guard lock(mutex_);
  const std::size_t to_copy = std::min(out_samples.size(), count_);
  if (to_copy == 0U) {
    return 0U;
  }
  const std::size_t cap = buffer_.size();
  const std::size_t skip = count_ - to_copy;
  std::size_t pos = (read_pos_ + skip) % cap;
  for (std::size_t i = 0U; i < to_copy; ++i) {
    out_samples[i] = buffer_[pos];
    pos = (pos + 1U) % cap;
  }
  return to_copy;
}

void AudioRingBuffer::Clear() noexcept {
  std::lock_guard lock(mutex_);
  read_pos_ = 0U;
  write_pos_ = 0U;
  count_ = 0U;
  std::fill(buffer_.begin(), buffer_.end(), 0);
}

std::size_t AudioRingBuffer::Size() const noexcept {
  std::lock_guard lock(mutex_);
  return count_;
}

std::uint64_t AudioRingBuffer::OverrunSamples() const noexcept {
  std::lock_guard lock(mutex_);
  return overrun_samples_;
}

}  // namespace friday::audio
