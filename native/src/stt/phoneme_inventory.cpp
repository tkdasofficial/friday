#include "friday/stt/phoneme_inventory.hpp"

namespace friday::stt {

PhonemeInventory::PhonemeInventory() {
  BuildInventory();
}

void PhonemeInventory::BuildInventory() {
  specs_.clear();
  auto add = [&](std::string_view sym, std::string_view ipa, PhonemeClass cls,
                 bool voiced, bool asp, bool nasal, bool retro, bool dental,
                 bool fric, bool stop, float dur,
                 float f1, float f2, float f3, float f4,
                 float bw1, float bw2, float bw3,
                 float av, float af, float ah, float an,
                 float fc = 3600.0F, float fbw = 900.0F) {
    PhonemeSpec s{};
    s.id = static_cast<std::uint16_t>(specs_.size());
    s.symbol = sym;
    s.ipa = ipa;
    s.kind = cls;
    s.voiced = voiced;
    s.aspirated = asp;
    s.nasal = nasal;
    s.retroflex = retro;
    s.dental = dental;
    s.fricative_noise = fric;
    s.stop_burst = stop;
    s.default_duration_ms = dur;
    s.f1_hz = f1;
    s.f2_hz = f2;
    s.f3_hz = f3;
    s.f4_hz = f4;
    s.bw1_hz = bw1;
    s.bw2_hz = bw2;
    s.bw3_hz = bw3;
    s.av_gain = av;
    s.af_gain = af;
    s.ah_gain = ah;
    s.an_gain = an;
    s.fric_center_hz = fc;
    s.fric_bw_hz = fbw;
    specs_.push_back(s);
  };

  // Silence & boundary pauses
  add("SIL", "SIL", PhonemeClass::Silence, false, false, false, false, false, false, false, 60.0F,
      500.0F, 1650.0F, 2850.0F, 3850.0F, 80.0F, 110.0F, 160.0F, 0.0F, 0.0F, 0.0F, 0.0F);
  add("PAU", "PAU", PhonemeClass::Silence, false, false, false, false, false, false, false, 160.0F,
      500.0F, 1650.0F, 2850.0F, 3850.0F, 80.0F, 110.0F, 160.0F, 0.0F, 0.0F, 0.0F, 0.0F);

  // Vowels & diphthongs (synthetic female-like formant baseline)
  add("II", "iː", PhonemeClass::Vowel, true, false, false, false, false, false, false, 105.0F,
      315.0F, 2650.0F, 3380.0F, 4100.0F, 55.0F, 85.0F, 140.0F, 0.92F, 0.0F, 0.03F, 0.0F);
  add("IH", "ɪ", PhonemeClass::Vowel, true, false, false, false, false, false, false, 78.0F,
      425.0F, 2240.0F, 3040.0F, 3950.0F, 60.0F, 90.0F, 145.0F, 0.90F, 0.0F, 0.03F, 0.0F);
  add("EE", "eː", PhonemeClass::Vowel, true, false, false, false, false, false, false, 105.0F,
      440.0F, 2360.0F, 3100.0F, 3980.0F, 60.0F, 90.0F, 145.0F, 0.92F, 0.0F, 0.03F, 0.0F);
  add("EH", "ɛ", PhonemeClass::Vowel, true, false, false, false, false, false, false, 85.0F,
      610.0F, 2060.0F, 2940.0F, 3900.0F, 65.0F, 95.0F, 150.0F, 0.90F, 0.0F, 0.03F, 0.0F);
  add("AE", "æ", PhonemeClass::Vowel, true, false, false, false, false, false, false, 95.0F,
      760.0F, 1880.0F, 2860.0F, 3880.0F, 70.0F, 100.0F, 155.0F, 0.92F, 0.0F, 0.03F, 0.0F);
  add("AA", "ɑː", PhonemeClass::Vowel, true, false, false, false, false, false, false, 115.0F,
      835.0F, 1340.0F, 2800.0F, 3850.0F, 75.0F, 95.0F, 150.0F, 0.95F, 0.0F, 0.03F, 0.0F);
  add("AH", "ə", PhonemeClass::Vowel, true, false, false, false, false, false, false, 72.0F,
      595.0F, 1490.0F, 2790.0F, 3840.0F, 65.0F, 95.0F, 150.0F, 0.88F, 0.0F, 0.04F, 0.0F);
  add("AW", "ɔː", PhonemeClass::Vowel, true, false, false, false, false, false, false, 105.0F,
      625.0F, 1020.0F, 2720.0F, 3800.0F, 70.0F, 90.0F, 150.0F, 0.92F, 0.0F, 0.03F, 0.0F);
  add("OO", "oː", PhonemeClass::Vowel, true, false, false, false, false, false, false, 105.0F,
      470.0F, 960.0F, 2680.0F, 3780.0F, 65.0F, 88.0F, 145.0F, 0.92F, 0.0F, 0.03F, 0.0F);
  add("UH", "ʊ", PhonemeClass::Vowel, true, false, false, false, false, false, false, 78.0F,
      445.0F, 1160.0F, 2650.0F, 3760.0F, 65.0F, 90.0F, 145.0F, 0.88F, 0.0F, 0.03F, 0.0F);
  add("UU", "uː", PhonemeClass::Vowel, true, false, false, false, false, false, false, 105.0F,
      340.0F, 980.0F, 2610.0F, 3740.0F, 60.0F, 85.0F, 140.0F, 0.90F, 0.0F, 0.03F, 0.0F);
  add("AI", "aɪ", PhonemeClass::Diphthong, true, false, false, false, false, false, false, 125.0F,
      790.0F, 1620.0F, 2900.0F, 3890.0F, 70.0F, 95.0F, 150.0F, 0.92F, 0.0F, 0.03F, 0.0F);
  add("AU", "aʊ", PhonemeClass::Diphthong, true, false, false, false, false, false, false, 125.0F,
      740.0F, 1220.0F, 2750.0F, 3820.0F, 70.0F, 95.0F, 150.0F, 0.92F, 0.0F, 0.03F, 0.0F);
  add("OY", "ɔɪ", PhonemeClass::Diphthong, true, false, false, false, false, false, false, 120.0F,
      540.0F, 1280.0F, 2860.0F, 3860.0F, 70.0F, 95.0F, 150.0F, 0.90F, 0.0F, 0.03F, 0.0F);

  // Nasals
  add("M", "m", PhonemeClass::Nasal, true, false, true, false, false, false, false, 72.0F,
      300.0F, 1180.0F, 2550.0F, 3720.0F, 65.0F, 100.0F, 160.0F, 0.72F, 0.0F, 0.02F, 0.75F);
  add("N", "n", PhonemeClass::Nasal, true, false, true, false, true, false, false, 68.0F,
      310.0F, 1620.0F, 2820.0F, 3820.0F, 65.0F, 105.0F, 165.0F, 0.72F, 0.0F, 0.02F, 0.78F);
  add("NR", "ɳ", PhonemeClass::Nasal, true, false, true, true, false, false, false, 72.0F,
      330.0F, 1480.0F, 2320.0F, 3760.0F, 68.0F, 110.0F, 165.0F, 0.72F, 0.0F, 0.02F, 0.78F);
  add("NG", "ŋ", PhonemeClass::Nasal, true, false, true, false, false, false, false, 75.0F,
      315.0F, 1980.0F, 2650.0F, 3780.0F, 70.0F, 110.0F, 170.0F, 0.70F, 0.0F, 0.02F, 0.76F);

  // Liquids & Glides
  add("L", "l", PhonemeClass::Liquid, true, false, false, false, true, false, false, 68.0F,
      370.0F, 1340.0F, 2920.0F, 3880.0F, 65.0F, 100.0F, 155.0F, 0.80F, 0.0F, 0.02F, 0.0F);
  add("R", "r", PhonemeClass::Liquid, true, false, false, true, false, false, false, 65.0F,
      390.0F, 1420.0F, 1950.0F, 3680.0F, 68.0F, 105.0F, 145.0F, 0.80F, 0.0F, 0.02F, 0.0F);
  add("Y", "j", PhonemeClass::Glide, true, false, false, false, false, false, false, 62.0F,
      320.0F, 2480.0F, 3260.0F, 4020.0F, 60.0F, 95.0F, 150.0F, 0.82F, 0.0F, 0.02F, 0.0F);
  add("W", "w", PhonemeClass::Glide, true, false, false, false, false, false, false, 62.0F,
      350.0F, 880.0F, 2550.0F, 3720.0F, 60.0F, 90.0F, 150.0F, 0.82F, 0.0F, 0.02F, 0.0F);

  // Fricatives
  add("F", "f", PhonemeClass::Fricative, false, false, false, false, false, true, false, 82.0F,
      410.0F, 1380.0F, 2650.0F, 3800.0F, 90.0F, 140.0F, 210.0F, 0.0F, 0.38F, 0.14F, 0.0F, 4200.0F, 1400.0F);
  add("V", "ʋ", PhonemeClass::Fricative, true, false, false, false, false, true, false, 70.0F,
      380.0F, 1240.0F, 2620.0F, 3780.0F, 80.0F, 120.0F, 180.0F, 0.62F, 0.22F, 0.04F, 0.0F, 3400.0F, 1200.0F);
  add("TH_EN", "θ", PhonemeClass::Fricative, false, false, false, false, true, true, false, 80.0F,
      440.0F, 1560.0F, 2750.0F, 3840.0F, 95.0F, 145.0F, 220.0F, 0.0F, 0.34F, 0.15F, 0.0F, 4400.0F, 1500.0F);
  add("DH_EN", "ð", PhonemeClass::Fricative, true, false, false, false, true, true, false, 66.0F,
      390.0F, 1520.0F, 2720.0F, 3820.0F, 80.0F, 120.0F, 190.0F, 0.60F, 0.20F, 0.04F, 0.0F, 3800.0F, 1300.0F);
  add("S", "s", PhonemeClass::Fricative, false, false, false, false, false, true, false, 92.0F,
      420.0F, 1680.0F, 2860.0F, 3920.0F, 100.0F, 150.0F, 220.0F, 0.0F, 0.62F, 0.10F, 0.0F, 5200.0F, 1100.0F);
  add("SH", "ʃ", PhonemeClass::Fricative, false, false, false, false, false, true, false, 94.0F,
      430.0F, 1980.0F, 2760.0F, 3860.0F, 95.0F, 140.0F, 210.0F, 0.0F, 0.60F, 0.12F, 0.0F, 3150.0F, 950.0F);
  add("Z", "z", PhonemeClass::Fricative, true, false, false, false, false, true, false, 78.0F,
      360.0F, 1660.0F, 2840.0F, 3900.0F, 85.0F, 130.0F, 200.0F, 0.56F, 0.42F, 0.04F, 0.0F, 4900.0F, 1100.0F);
  add("H", "h", PhonemeClass::Fricative, false, true, false, false, false, true, false, 72.0F,
      580.0F, 1540.0F, 2790.0F, 3840.0F, 110.0F, 150.0F, 220.0F, 0.0F, 0.14F, 0.52F, 0.0F, 2200.0F, 1400.0F);

  // Stops (Labial, Dental, Retroflex, Velar — Unaspirated & Aspirated)
  add("P", "p", PhonemeClass::Stop, false, false, false, false, false, false, true, 64.0F,
      340.0F, 1150.0F, 2550.0F, 3720.0F, 85.0F, 130.0F, 190.0F, 0.0F, 0.36F, 0.16F, 0.0F, 2100.0F, 1100.0F);
  add("PH", "pʰ", PhonemeClass::Stop, false, true, false, false, false, false, true, 82.0F,
      350.0F, 1180.0F, 2580.0F, 3740.0F, 90.0F, 135.0F, 195.0F, 0.0F, 0.40F, 0.44F, 0.0F, 2200.0F, 1200.0F);
  add("B", "b", PhonemeClass::Stop, true, false, false, false, false, false, true, 62.0F,
      290.0F, 1120.0F, 2520.0F, 3700.0F, 75.0F, 115.0F, 175.0F, 0.58F, 0.16F, 0.04F, 0.0F, 1900.0F, 1000.0F);
  add("BH", "bʱ", PhonemeClass::Stop, true, true, false, false, false, false, true, 84.0F,
      310.0F, 1150.0F, 2540.0F, 3720.0F, 80.0F, 120.0F, 180.0F, 0.56F, 0.18F, 0.38F, 0.0F, 1950.0F, 1100.0F);

  // Dental (Hindi त, थ, द, ध)
  add("T_D", "t̪", PhonemeClass::Stop, false, false, false, false, true, false, true, 64.0F,
      350.0F, 1650.0F, 2850.0F, 3860.0F, 85.0F, 130.0F, 195.0F, 0.0F, 0.40F, 0.16F, 0.0F, 3600.0F, 1100.0F);
  add("TH_D", "t̪ʰ", PhonemeClass::Stop, false, true, false, false, true, false, true, 84.0F,
      360.0F, 1680.0F, 2880.0F, 3880.0F, 90.0F, 135.0F, 200.0F, 0.0F, 0.44F, 0.44F, 0.0F, 3650.0F, 1200.0F);
  add("D_D", "d̪", PhonemeClass::Stop, true, false, false, false, true, false, true, 62.0F,
      310.0F, 1620.0F, 2820.0F, 3840.0F, 75.0F, 115.0F, 175.0F, 0.58F, 0.18F, 0.04F, 0.0F, 3400.0F, 1000.0F);
  add("DH_D", "d̪ʱ", PhonemeClass::Stop, true, true, false, false, true, false, true, 84.0F,
      320.0F, 1640.0F, 2840.0F, 3850.0F, 80.0F, 120.0F, 180.0F, 0.56F, 0.20F, 0.38F, 0.0F, 3450.0F, 1100.0F);

  // Retroflex (Hindi ट, ठ, ड, ढ & English alveolar approximations)
  add("T_R", "ʈ", PhonemeClass::Stop, false, false, false, true, false, false, true, 64.0F,
      360.0F, 1520.0F, 2320.0F, 3780.0F, 85.0F, 130.0F, 195.0F, 0.0F, 0.42F, 0.18F, 0.0F, 3000.0F, 1050.0F);
  add("TH_R", "ʈʰ", PhonemeClass::Stop, false, true, false, true, false, false, true, 84.0F,
      370.0F, 1540.0F, 2350.0F, 3800.0F, 90.0F, 135.0F, 200.0F, 0.0F, 0.44F, 0.44F, 0.0F, 3050.0F, 1150.0F);
  add("D_R", "ɖ", PhonemeClass::Stop, true, false, false, true, false, false, true, 62.0F,
      320.0F, 1480.0F, 2280.0F, 3760.0F, 75.0F, 115.0F, 175.0F, 0.58F, 0.20F, 0.04F, 0.0F, 2850.0F, 1000.0F);
  add("DH_R", "ɖʱ", PhonemeClass::Stop, true, true, false, true, false, false, true, 84.0F,
      330.0F, 1500.0F, 2300.0F, 3770.0F, 80.0F, 120.0F, 180.0F, 0.56F, 0.20F, 0.38F, 0.0F, 2900.0F, 1100.0F);

  // Velar (क, ख, ग, घ)
  add("K", "k", PhonemeClass::Stop, false, false, false, false, false, false, true, 68.0F,
      340.0F, 1880.0F, 2650.0F, 3780.0F, 85.0F, 130.0F, 195.0F, 0.0F, 0.40F, 0.22F, 0.0F, 2400.0F, 1000.0F);
  add("KH", "kʰ", PhonemeClass::Stop, false, true, false, false, false, false, true, 88.0F,
      350.0F, 1900.0F, 2680.0F, 3800.0F, 90.0F, 135.0F, 200.0F, 0.0F, 0.44F, 0.46F, 0.0F, 2450.0F, 1100.0F);
  add("G", "ɡ", PhonemeClass::Stop, true, false, false, false, false, false, true, 64.0F,
      300.0F, 1820.0F, 2600.0F, 3760.0F, 75.0F, 115.0F, 175.0F, 0.58F, 0.18F, 0.04F, 0.0F, 2250.0F, 950.0F);
  add("GH", "ɡʱ", PhonemeClass::Stop, true, true, false, false, false, false, true, 86.0F,
      310.0F, 1840.0F, 2620.0F, 3770.0F, 80.0F, 120.0F, 180.0F, 0.56F, 0.18F, 0.38F, 0.0F, 2300.0F, 1050.0F);

  // Affricates (च, छ, ज, झ)
  add("CH", "tʃ", PhonemeClass::Affricate, false, false, false, false, false, true, true, 84.0F,
      380.0F, 2050.0F, 2820.0F, 3880.0F, 90.0F, 135.0F, 200.0F, 0.0F, 0.54F, 0.16F, 0.0F, 3300.0F, 950.0F);
  add("CHH", "tʃʰ", PhonemeClass::Affricate, false, true, false, false, false, true, true, 96.0F,
      390.0F, 2070.0F, 2840.0F, 3900.0F, 95.0F, 140.0F, 205.0F, 0.0F, 0.54F, 0.40F, 0.0F, 3350.0F, 1050.0F);
  add("JH", "dʒ", PhonemeClass::Affricate, true, false, false, false, false, true, true, 78.0F,
      340.0F, 1980.0F, 2780.0F, 3840.0F, 80.0F, 120.0F, 180.0F, 0.54F, 0.36F, 0.04F, 0.0F, 3150.0F, 950.0F);
  add("JHH", "dʒʱ", PhonemeClass::Affricate, true, true, false, false, false, true, true, 94.0F,
      350.0F, 2000.0F, 2800.0F, 3850.0F, 85.0F, 125.0F, 185.0F, 0.52F, 0.36F, 0.34F, 0.0F, 3200.0F, 1050.0F);
}

const PhonemeSpec& PhonemeInventory::Get(std::uint16_t id) const noexcept {
  if (id < specs_.size()) {
    return specs_[id];
  }
  return specs_[kSilenceId];
}

std::optional<std::uint16_t> PhonemeInventory::FindId(std::string_view symbol) const noexcept {
  for (const auto& s : specs_) {
    if (s.symbol == symbol) {
      return s.id;
    }
  }
  return std::nullopt;
}

}  // namespace friday::stt
