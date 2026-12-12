#include "friday/audio/audio_output_scheduler.hpp"

#include <algorithm>

namespace friday::audio {

AudioOutputScheduler::AudioOutputScheduler(std::size_t capacity_samples)
    : buffer_(std::max<std::size_t>(capacity_samples, 1280U), 0) {}

std::size_t AudioOutputScheduler::EnqueueChunk(std::span<const std::int16_t> pcm_chunk) noexcept {
  std::lock_guard lock(mutex_);
  if (interrupted_ || pcm_chunk.empty()) {
    return 0U;
  }
  const std::size_t cap = buffer_.size();
  const std::size_t space = cap - count_;
  const std::size_t to_write = std::min(space, pcm_chunk.size());
  for (std::size_t i = 0U; i < to_write; ++i) {
    buffer_[write_pos_] = pcm_chunk[i];
    write_pos_ = (write_pos_ + 1U) % cap;
  }
  count_ += to_write;
  total_queued_ += to_write;
  if (to_write > 0U) {
    stream_active_ = true;
  }
  return to_write;
}

std::ptrdiff_t AudioOutputScheduler::PullChunk(std::span<std::int16_t> out_chunk,
                                               bool* playback_active_out) noexcept {
  std::lock_guard lock(mutex_);
  if (interrupted_) {
    interrupted_ = false;
    if (playback_active_out) {
      *playback_active_out = false;
    }
    return -1;
  }
  if (out_chunk.empty() || count_ == 0U) {
    if (stream_active_ && !end_of_utterance_) {
      ++underruns_;
    }
    if (end_of_utterance_ && count_ == 0U) {
      stream_active_ = false;
      end_of_utterance_ = false;
    }
    if (playback_active_out) {
      *playback_active_out = stream_active_;
    }
    return 0;
  }

  const std::size_t cap = buffer_.size();
  const std::size_t to_read = std::min(out_chunk.size(), count_);
  for (std::size_t i = 0U; i < to_read; ++i) {
    out_chunk[i] = buffer_[read_pos_];
    read_pos_ = (read_pos_ + 1U) % cap;
  }
  count_ -= to_read;
  total_played_ += to_read;

  if (count_ == 0U && end_of_utterance_) {
    stream_active_ = false;
    end_of_utterance_ = false;
  }
  if (playback_active_out) {
    *playback_active_out = stream_active_ || to_read > 0U;
  }
  return static_cast<std::ptrdiff_t>(to_read);
}

void AudioOutputScheduler::MarkStreamStarted() noexcept {
  std::lock_guard lock(mutex_);
  interrupted_ = false;
  end_of_utterance_ = false;
  stream_active_ = true;
}

void AudioOutputScheduler::MarkEndOfUtterance() noexcept {
  std::lock_guard lock(mutex_);
  end_of_utterance_ = true;
  if (count_ == 0U) {
    stream_active_ = false;
    end_of_utterance_ = false;
  }
}

void AudioOutputScheduler::CancelAndFlush(bool due_to_barge_in) noexcept {
  std::lock_guard lock(mutex_);
  const bool was_active = stream_active_ || (count_ > 0U);
  read_pos_ = 0U;
  write_pos_ = 0U;
  count_ = 0U;
  stream_active_ = false;
  end_of_utterance_ = false;
  interrupted_ = due_to_barge_in || was_active;
}

void AudioOutputScheduler::ClearInterruptFlag() noexcept {
  std::lock_guard lock(mutex_);
  interrupted_ = false;
}

void AudioOutputScheduler::Reset() noexcept {
  std::lock_guard lock(mutex_);
  std::fill(buffer_.begin(), buffer_.end(), 0);
  read_pos_ = 0U;
  write_pos_ = 0U;
  count_ = 0U;
  stream_active_ = false;
  end_of_utterance_ = false;
  interrupted_ = false;
}

bool AudioOutputScheduler::HasQueuedSamples() const noexcept {
  std::lock_guard lock(mutex_);
  return count_ > 0U;
}

bool AudioOutputScheduler::IsStreamActive() const noexcept {
  std::lock_guard lock(mutex_);
  return stream_active_ || count_ > 0U;
}

bool AudioOutputScheduler::ConsumeInterruptFlag() noexcept {
  std::lock_guard lock(mutex_);
  const bool was = interrupted_;
  interrupted_ = false;
  return was;
}

std::size_t AudioOutputScheduler::AvailableSpace() const noexcept {
  std::lock_guard lock(mutex_);
  return buffer_.size() - count_;
}

OutputSchedulerStats AudioOutputScheduler::GetStats() const noexcept {
  std::lock_guard lock(mutex_);
  return OutputSchedulerStats{
      .playback_active = stream_active_,
      .interrupted = interrupted_,
      .buffered_samples = count_,
      .capacity_samples = buffer_.size(),
      .total_samples_queued = total_queued_,
      .total_samples_played = total_played_,
      .underrun_events = underruns_,
  };
}

}  // namespace friday::audio
