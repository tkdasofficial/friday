#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace friday::stt {

enum class PhonemeClass : std::uint8_t {
  Silence = 0,
  Vowel = 1,
  Diphthong = 2,
  Stop = 3,
  Affricate = 4,
  Fricative = 5,
  Nasal = 6,
  Liquid = 7,
  Glide = 8,
};

struct PhonemeSpec {
  std::uint16_t id{0};
  std::string_view symbol;
  std::string_view ipa;
  PhonemeClass kind{PhonemeClass::Silence};
  bool voiced{false};
  bool aspirated{false};
  bool nasal{false};
  bool retroflex{false};
  bool dental{false};
  bool fricative_noise{false};
  bool stop_burst{false};
  float default_duration_ms{70.0F};
  // Female vocal tract baseline formants (Hz) & bandwidths (Hz) for Klatt synthesis
  float f1_hz{500.0F};
  float f2_hz{1650.0F};
  float f3_hz{2850.0F};
  float f4_hz{3850.0F};
  float bw1_hz{65.0F};
  float bw2_hz{95.0F};
  float bw3_hz{145.0F};
  float av_gain{0.0F};  // Voicing source gain [0..1]
  float af_gain{0.0F};  // Frication source gain [0..1]
  float ah_gain{0.0F};  // Aspiration source gain [0..1]
  float an_gain{0.0F};  // Nasal coupling gain [0..1]
  float fric_center_hz{3600.0F};
  float fric_bw_hz{900.0F};
};

// Unified English, Hindi, and Hinglish Phoneme Inventory owned by FRIDAY.
class PhonemeInventory {
 public:
  static constexpr std::uint16_t kSilenceId = 0;

  PhonemeInventory();

  [[nodiscard]] std::size_t Count() const noexcept { return specs_.size(); }
  [[nodiscard]] const PhonemeSpec& Get(std::uint16_t id) const noexcept;
  [[nodiscard]] std::optional<std::uint16_t> FindId(std::string_view symbol) const noexcept;
  [[nodiscard]] const std::vector<PhonemeSpec>& All() const noexcept { return specs_; }

 private:
  void BuildInventory();
  std::vector<PhonemeSpec> specs_;
};

}  // namespace friday::stt
