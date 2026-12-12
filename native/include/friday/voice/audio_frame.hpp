#pragma once

#include <cstdint>

namespace friday::voice {

struct TimestampedAudioFrame {
  std::uint64_t timestamp_ns{0};
  std::uint32_t sequence_number{0};
  std::uint32_t sample_rate_hz{16000U};
  std::uint16_t channels{1U};
  std::uint16_t sample_count{0};
};

}  // namespace friday::voice
