#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <numeric>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "friday/audio/audio_output_scheduler.hpp"
#include "friday/audio/audio_ring_buffer.hpp"
#include "friday/audio/audio_session_manager.hpp"
#include "friday/audio/echo_controller.hpp"
#include "friday/core/runtime_coordinator.hpp"
#include "friday/stt/acoustic_model.hpp"
#include "friday/stt/audio_preprocessor.hpp"
#include "friday/stt/hmm_decoder.hpp"
#include "friday/stt/mfcc_extractor.hpp"
#include "friday/stt/phoneme_inventory.hpp"
#include "friday/stt/speech_decoder.hpp"
#include "friday/stt/stt_engine.hpp"
#include "friday/stt/voice_activity_detector.hpp"
#include "friday/tts/excitation_generator.hpp"
#include "friday/tts/formant_synthesizer.hpp"
#include "friday/tts/grapheme_to_phoneme.hpp"
#include "friday/tts/phoneme_duration.hpp"
#include "friday/tts/pitch_generator.hpp"
#include "friday/tts/prosody_controller.hpp"
#include "friday/tts/text_normalizer.hpp"
#include "friday/tts/tts_engine.hpp"
#include "friday/voice/voice_coordinator.hpp"
#include "friday/voice/voice_state_machine.hpp"

namespace {

int g_passed = 0;

void Expect(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "[FAIL] " << msg << "\n";
    std::exit(1);
  }
}

void Pass(int num, const std::string& name) {
  ++g_passed;
  std::cout << "[PASS #" << num << "] " << name << "\n";
}

std::filesystem::path CopyDirToTemp(const std::filesystem::path& src, const std::string& tag) {
  std::error_code ec;
  auto base = std::filesystem::temp_directory_path(ec);
  if (ec || base.empty()) {
    base = std::filesystem::path("/tmp");
  }
  const auto dst = base / ("friday_voice_test_" + tag);
  std::filesystem::remove_all(dst, ec);
  std::filesystem::copy(src, dst, std::filesystem::copy_options::recursive);
  return dst;
}

std::vector<std::int16_t> SynthesizeWholeUtterance(friday::tts::TtsEngine& tts,
                                                   std::string_view text,
                                                   friday::language::LanguageCode lang,
                                                   std::string_view prosody = "warm_neutral") {
  Expect(tts.BeginUtterance(text, lang, prosody).ok(), "TTS BeginUtterance failed");
  std::vector<std::int16_t> full;
  std::vector<std::int16_t> chunk(640U, 0);
  for (int guard = 0; guard < 400; ++guard) {
    bool finished = false;
    const std::size_t n = tts.SynthesizeNextChunk(chunk, &finished);
    full.insert(full.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(n));
    if (finished || n == 0U) {
      break;
    }
  }
  return full;
}

double ComputeRmsInt16(std::span<const std::int16_t> pcm) {
  if (pcm.empty()) return 0.0;
  double sum_sq = 0.0;
  for (std::int16_t s : pcm) {
    const double v = static_cast<double>(s) / 32768.0;
    sum_sq += v * v;
  }
  return std::sqrt(sum_sq / static_cast<double>(pcm.size()));
}

double ComputeZcrInt16(std::span<const std::int16_t> pcm) {
  if (pcm.size() < 2U) return 0.0;
  std::size_t cross = 0;
  for (std::size_t i = 1; i < pcm.size(); ++i) {
    if ((pcm[i - 1U] >= 0 && pcm[i] < 0) || (pcm[i - 1U] < 0 && pcm[i] >= 0)) {
      ++cross;
    }
  }
  return static_cast<double>(cross) / static_cast<double>(pcm.size() - 1U);
}

std::vector<std::int16_t> GenerateSinePcm(float freq_hz, float amp, std::size_t samples,
                                          std::uint32_t sr = 16000U, std::int16_t dc_bias = 0) {
  std::vector<std::int16_t> out(samples, 0);
  constexpr float kTwoPi = 6.28318530718F;
  for (std::size_t i = 0; i < samples; ++i) {
    const float t = static_cast<float>(i) / static_cast<float>(sr);
    const float s = amp * 32767.0F * std::sin(kTwoPi * freq_hz * t) + static_cast<float>(dc_bias);
    out[i] = static_cast<std::int16_t>(std::clamp(s, -32768.0F, 32767.0F));
  }
  return out;
}

}  // namespace

int main(int argc, char** argv) {
  const std::filesystem::path repo_root =
      (argc > 1) ? std::filesystem::path(argv[1]) : std::filesystem::path("..");
  const std::filesystem::path rules_src = repo_root / "RULES";
  const std::filesystem::path db_src = repo_root / "DATABASE" / "CONVERSATIONAL";

  if (!std::filesystem::exists(rules_src) || !std::filesystem::exists(db_src)) {
    std::cerr << "Could not find RULES or DATABASE/CONVERSATIONAL under " << repo_root << "\n";
    return 1;
  }

  // 1. Bounded AudioRingBuffer overrun & PeekRecent
  {
    friday::audio::AudioRingBuffer ring(640U);
    Expect(ring.Capacity() == 640U, "Ring capacity mismatch");
    std::vector<std::int16_t> a(320U, 111);
    std::vector<std::int16_t> b(480U, 222);
    Expect(ring.Push(a) == 320U, "Push a failed");
    Expect(ring.Push(b) == 480U, "Push b failed");
    Expect(ring.Size() == 640U, "Ring size must remain bounded at capacity");
    Expect(ring.OverrunSamples() == 160U, "Overrun count mismatch");

    std::vector<std::int16_t> peeked(100U, 0);
    Expect(ring.PeekRecent(peeked) == 100U, "PeekRecent failed");
    Expect(peeked[99] == 222, "Newest sample mismatch");
    Expect(ring.Size() == 640U, "PeekRecent modified size");

    std::vector<std::int16_t> popped(640U, 0);
    Expect(ring.Pop(popped) == 640U, "Pop failed");
    Expect(ring.Size() == 0U, "Ring should be empty after pop");
    Pass(1, "Bounded AudioRingBuffer push/pop/peek/overrun");
  }

  // 2. AudioSessionManager format validation, focus & error recovery
  {
    friday::audio::AudioSessionManager mgr;
    Expect(mgr.ValidateCaptureFormat(16000U, 1U).ok(), "16kHz mono should pass");
    Expect(!mgr.ValidateCaptureFormat(44100U, 1U).ok(), "44.1kHz should fail");
    Expect(!mgr.ValidateCaptureFormat(16000U, 2U).ok(), "Stereo should fail");

    mgr.SetFocusState(friday::audio::AudioFocusState::LossTransientCanDuck);
    Expect(mgr.IsPlaybackAllowedByFocus(), "Ducking should allow playback");
    Expect(mgr.PlaybackGainScale() < 0.5F, "Ducking gain scale should attenuate");

    mgr.SetFocusState(friday::audio::AudioFocusState::Loss);
    Expect(!mgr.IsCaptureAllowedByFocus() && !mgr.IsPlaybackAllowedByFocus(),
           "Focus loss must block capture/playback");

    mgr.ReportDeviceError("AudioRecord disconnected");
    Expect(!mgr.GetStats().capture_route_healthy, "Device error should mark unhealthy");
    mgr.MarkRecovered();
    Expect(mgr.GetStats().capture_route_healthy, "Recovery should restore healthy state");
    Pass(2, "AudioSessionManager validation, focus ducking, and error recovery");
  }

  // 3. EchoController NLMS suppression & double-talk detection
  {
    friday::audio::EchoController echo;
    const auto ref_signal = GenerateSinePcm(440.0F, 0.35F, 320U * 12U);
    float last_erle = 0.0F;
    bool saw_echo_dominated = false;

    for (std::size_t off = 0; off + 320U <= ref_signal.size(); off += 320U) {
      std::span<const std::int16_t> ref_frame(ref_signal.data() + off, 320U);
      echo.PushPlaybackReference(ref_frame, true);

      // Simulate attenuated delayed acoustic speaker echo picked up by mic (2-sample delay)
      std::vector<std::int16_t> mic_echo(320U, 0);
      for (std::size_t i = 2; i < 320U; ++i) {
        mic_echo[i] = static_cast<std::int16_t>(ref_frame[i - 2U] * 0.45F);
      }
      std::vector<std::int16_t> cleaned(320U, 0);
      const auto res = echo.ProcessMicFrame(mic_echo, cleaned);
      last_erle = res.erle_db;
      if (res.echo_dominated) saw_echo_dominated = true;
    }
    Expect(last_erle > 1.0F && saw_echo_dominated, "NLMS echo controller should attenuate echo");

    // Now test strong near-end user speech during playback -> double-talk
    std::vector<std::int16_t> ref_quiet = GenerateSinePcm(300.0F, 0.12F, 320U);
    std::vector<std::int16_t> near_end_loud = GenerateSinePcm(195.0F, 0.60F, 320U);
    echo.PushPlaybackReference(ref_quiet, true);
    std::vector<std::int16_t> cleaned_dt(320U, 0);
    const auto dt_res = echo.ProcessMicFrame(near_end_loud, cleaned_dt);
    Expect(dt_res.double_talk_detected, "Double-talk must be detected when user speaks over quiet playback");
    Pass(3, "EchoController NLMS cancellation and double-talk detection");
  }

  // 4. AudioPreprocessor DC removal, clipping detection, and noise floor
  {
    friday::stt::AudioPreprocessor prep(320U);
    std::vector<float> clean(320U, 0.0F);
    std::vector<float> preemph(320U, 0.0F);

    // Feed DC-biased quiet frames first so noise floor adapts
    const auto biased_quiet = GenerateSinePcm(220.0F, 0.002F, 320U, 16000U, 3200);
    for (int i = 0; i < 10; ++i) {
      prep.ProcessFrame(biased_quiet, clean, preemph);
    }
    const double mean_clean =
        std::accumulate(clean.begin(), clean.end(), 0.0) / static_cast<double>(clean.size());
    Expect(std::abs(mean_clean) < 0.03, "DC removal failed to remove +3200 bias");

    std::vector<std::int16_t> clipped(320U, 32767);
    prep.ProcessFrame(clipped, clean, preemph);
    Expect(prep.GetMetrics().clipping_detected, "Clipping detection failed");
    Pass(4, "AudioPreprocessor DC removal, noise floor, and clipping detection");
  }

  // 5. VoiceActivityDetector speech onset, pre-roll, configurable endpoint (800 ms), cap
  {
    friday::stt::VadConfig cfg{};
    cfg.silence_threshold_ms = 800U;
    cfg.pre_roll_ms = 180U;
    friday::stt::VoiceActivityDetector vad(cfg);

    const auto silence_pcm = GenerateSinePcm(100.0F, 0.001F, 320U);
    const auto speech_pcm = GenerateSinePcm(240.0F, 0.25F, 320U);
    std::vector<float> silence_f(320U, 0.0005F);
    std::vector<float> speech_f(320U, 0.0F);
    for (std::size_t i = 0; i < 320U; ++i) {
      speech_f[i] = static_cast<float>(speech_pcm[i]) / 32768.0F;
    }

    for (int i = 0; i < 12; ++i) {
      Expect(vad.ProcessFrame(silence_f, silence_pcm) == friday::stt::VadEvent::Silence,
             "Expected initial silence");
    }

    bool started = false;
    for (int i = 0; i < 6; ++i) {
      if (vad.ProcessFrame(speech_f, speech_pcm) == friday::stt::VadEvent::SpeechStart) {
        started = true;
      }
    }
    Expect(started, "VAD failed to trigger SpeechStart");

    std::vector<std::int16_t> preroll(16000U, 0);
    const std::size_t pr_n = vad.DrainPreRoll(preroll);
    Expect(pr_n >= 320U, "VAD pre-roll buffer should preserve initial onset frames");

    bool ended = false;
    for (int i = 0; i < 50; ++i) {  // 50 * 20 ms = 1000 ms > 800 ms threshold
      if (vad.ProcessFrame(silence_f, silence_pcm) == friday::stt::VadEvent::SpeechEnd) {
        ended = true;
        break;
      }
    }
    Expect(ended, "VAD failed to trigger SpeechEnd after 800 ms silence");
    Pass(5, "VoiceActivityDetector adaptive SNR, pre-roll, and 800 ms endpoint");
  }

  // 6. MfccExtractor Radix-2 FFT peak bin, 13 MFCCs, 39-dim Deltas, CMVN
  {
    friday::stt::MfccExtractor mfcc;
    const auto tone_1khz = GenerateSinePcm(1000.0F, 0.5F, 400U);
    std::vector<float> win(400U, 0.0F);
    for (std::size_t i = 0; i < 400U; ++i) {
      win[i] = static_cast<float>(tone_1khz[i]) / 32768.0F;
    }
    std::vector<float> mag_sq(friday::stt::MfccExtractor::kFftSize / 2U + 1U, 0.0F);
    mfcc.ComputeMagnitudeSpectrum(win, mag_sq);
    const auto max_it = std::max_element(mag_sq.begin(), mag_sq.end());
    const std::size_t peak_bin = static_cast<std::size_t>(std::distance(mag_sq.begin(), max_it));
    // Expected bin for 1000 Hz @ 16 kHz / 512 FFT = 32
    Expect(peak_bin >= 30U && peak_bin <= 34U, "FFT peak bin accuracy out of range");

    const auto seq_pcm = GenerateSinePcm(650.0F, 0.4F, 4000U);
    auto mfccs = mfcc.ExtractSequencePcm16(seq_pcm);
    Expect(mfccs.size() >= 15U, "Expected >= 15 MFCC frames");
    const auto deltas = friday::stt::MfccExtractor::ComputeDeltas(mfccs);
    Expect(deltas.size() == mfccs.size(), "Delta sequence length mismatch");
    friday::stt::MfccExtractor::ApplyCmvn(mfccs);
    double sum_c1 = 0.0;
    for (const auto& v : mfccs) sum_c1 += v[1];
    Expect(std::abs(sum_c1 / static_cast<double>(mfccs.size())) < 1e-3, "CMVN mean not centered");
    Pass(6, "MfccExtractor Radix-2 FFT peak, Mel DCT, 39-dim deltas, and CMVN");
  }

  // 7. PhonemeInventory multilingual EN/HI coverage & female formant targets
  {
    friday::stt::PhonemeInventory inv;
    Expect(inv.Count() >= 48U, "Expected comprehensive EN/HI phoneme inventory");
    const auto aa = inv.FindId("AA");
    const auto ii = inv.FindId("II");
    const auto td = inv.FindId("T_D");
    const auto tr = inv.FindId("T_R");
    const auto kh = inv.FindId("KH");
    Expect(aa && ii && td && tr && kh, "Missing core English/Hindi phonemes");
    Expect(inv.Get(*td).dental && !inv.Get(*td).retroflex, "Dental phoneme flag incorrect");
    Expect(inv.Get(*tr).retroflex, "Retroflex phoneme flag incorrect");
    Expect(inv.Get(*kh).aspirated, "Aspirate phoneme flag incorrect");
    Expect(inv.Get(*ii).f2_hz > inv.Get(*aa).f2_hz + 600.0F, "Vowel F2 separation incorrect");
    Pass(7, "PhonemeInventory EN/HI/Hinglish phonemes and female formants");
  }

  // 8. AcousticModel deterministic priors, Viterbi-EM training & HBIN persistence
  {
    friday::stt::PhonemeInventory inv;
    friday::stt::AcousticModel model(inv);
    model.InitializeFromAcousticPriors();
    Expect(!model.IsCorpusTrained(), "Fresh prior model should report untrained");

    friday::tts::TtsEngine tts;
    const auto pcm_hello = SynthesizeWholeUtterance(tts, "hello", friday::language::LanguageCode::English);
    friday::stt::MfccExtractor mfcc;
    const auto feat_hello = mfcc.ExtractSequencePcm16(pcm_hello);
    Expect(feat_hello.size() >= 15U, "Expected sufficient frames from synthesized hello");

    std::vector<std::uint16_t> seq_hello;
    for (const char* sym : {"H", "EH", "L", "OO"}) {
      seq_hello.push_back(*inv.FindId(sym));
    }
    const auto metrics = model.TrainViterbiEm({{feat_hello, seq_hello}}, 3U);
    Expect(metrics.epochs_run == 3U && metrics.utterances_used == 1U, "Training metrics mismatch");
    Expect(metrics.avg_log_likelihood_after >= metrics.avg_log_likelihood_before,
           "Viterbi-EM training did not improve log-likelihood");
    Expect(model.IsCorpusTrained(), "Model should mark corpus_trained after Viterbi-EM");

    std::error_code tmp_ec;
    auto tmp_dir = std::filesystem::temp_directory_path(tmp_ec);
    if (tmp_ec || tmp_dir.empty()) {
      tmp_dir = std::filesystem::path("/tmp");
    }
    const auto hbin_path = tmp_dir / "friday_acoustic_test.hbin";
    Expect(model.SaveToHbin(hbin_path).ok(), "SaveToHbin failed");

    friday::stt::AcousticModel reloaded(inv);
    Expect(reloaded.LoadFromHbin(hbin_path).ok(), "LoadFromHbin failed");
    Expect(reloaded.IsCorpusTrained() && reloaded.NumPhonemes() == model.NumPhonemes(),
           "Reloaded HBIN acoustic model mismatch");
    std::error_code ec;
    std::filesystem::remove(hbin_path, ec);
    Pass(8, "AcousticModel priors, Viterbi-EM training, and HBIN roundtrip");
  }

  // 9. HmmDecoder Viterbi forced alignment & open phoneme-loop fallback
  {
    friday::stt::PhonemeInventory inv;
    friday::stt::AcousticModel model(inv);
    model.InitializeFromAcousticPriors();
    friday::stt::HmmDecoder decoder(inv, model);

    friday::tts::TtsEngine tts;
    const auto pcm_namaste = SynthesizeWholeUtterance(tts, "namaste", friday::language::LanguageCode::Hinglish);
    friday::stt::MfccExtractor mfcc;
    const auto feats = mfcc.ExtractSequencePcm16(pcm_namaste);
    std::vector<std::uint16_t> namaste_phones;
    for (const char* s : {"N", "AA", "M", "AH", "S", "T_D", "EE"}) {
      namaste_phones.push_back(*inv.FindId(s));
    }
    float total_ll = 0.0F;
    const auto aligned = decoder.ForcedAlign(feats, namaste_phones, &total_ll);
    Expect(aligned.size() == namaste_phones.size(), "Forced alignment length mismatch");
    Expect(aligned.front().start_frame == 0U && aligned.back().end_frame == feats.size() - 1U,
           "Forced alignment frame boundaries incorrect");

    const auto oov_loop = decoder.DecodePhonemeLoop(feats);
    Expect(!oov_loop.empty(), "Open phoneme-loop decoder should produce alignments");
    Pass(9, "HmmDecoder Viterbi forced alignment and open phoneme-loop OOV decode");
  }

  // 10. Streaming SttEngine end-to-end recognition on English & Hinglish audio
  {
    friday::stt::SttEngine stt;
    Expect(stt.Initialize(nullptr).ok(), "SttEngine initialize failed");
    Expect(stt.speech_decoder().hmm_decoder().LexiconSize() >= 25U,
           "Expected populated multilingual core lexicon");

    friday::tts::TtsEngine tts;
    const auto spoken = SynthesizeWholeUtterance(tts, "namaste", friday::language::LanguageCode::Hinglish);
    // Prepend 160 ms silence, feed spoken PCM, then append 900 ms silence to trigger endpoint
    std::vector<std::int16_t> stream(160U * 16U, 0);
    stream.insert(stream.end(), spoken.begin(), spoken.end());
    stream.insert(stream.end(), 16000U, 0);

    bool saw_start = false;
    bool saw_partial = false;
    bool saw_final = false;
    friday::stt::RecognitionResult final_res{};

    for (std::size_t off = 0; off + 320U <= stream.size(); off += 320U) {
      const auto up = stt.ProcessFrame(std::span<const std::int16_t>(stream.data() + off, 320U));
      if (up.vad_event == friday::stt::VadEvent::SpeechStart) saw_start = true;
      if (up.has_partial) saw_partial = true;
      if (up.has_final) {
        saw_final = true;
        final_res = up.result;
        break;
      }
    }
    Expect(saw_start && saw_final, "SttEngine failed to detect speech start and endpoint final");
    Expect(saw_partial, "SttEngine should emit intermediate partial hypotheses");
    Expect(!final_res.transcript.empty() && final_res.confidence > 0.0F,
           "SttEngine final recognition result must be non-empty with valid confidence");
    Expect(stt.GetStats().buffered_samples == 0U, "SttEngine must flush utterance buffer after final");
    Pass(10, "SttEngine streaming 20ms frame recognition, partial hypotheses, and bounded flush");
  }

  // 11. TTS TextNormalizer (EN & Devanagari digits, abbreviations, punctuation)
  {
    friday::tts::TextNormalizer norm;
    const auto en = norm.NormalizeForSpeech("Dr. Sharma has 25 books.", friday::language::LanguageCode::English);
    Expect(en.find("Doctor") != std::string::npos, "Abbreviation Dr. not expanded");
    Expect(en.find("twenty five") != std::string::npos, "English number 25 not expanded");

    const auto hi = norm.NormalizeForSpeech("मेरे पास १२ किताबें हैं।", friday::language::LanguageCode::Hindi);
    Expect(hi.find("12") == std::string::npos && !hi.empty(), "Devanagari numeral normalization failed");
    Expect(hi.back() == '.', "Devanagari danda should normalize to sentence boundary");
    Pass(11, "TextNormalizer EN/HI digits, abbreviations, and Devanagari danda");
  }

  // 12. TTS GraphemeToPhoneme (English, Hindi Devanagari, and Hinglish)
  {
    friday::stt::PhonemeInventory inv;
    friday::tts::GraphemeToPhoneme g2p(inv);

    const auto en_p = g2p.Convert("Hello, how are you?", friday::language::LanguageCode::English);
    const auto hi_p = g2p.Convert("नमस्ते, आप कैसे हैं?", friday::language::LanguageCode::Hindi);
    const auto hg_p = g2p.Convert("Namaste FRIDAY, kya haal hai?", friday::language::LanguageCode::Hinglish);

    Expect(en_p.size() >= 10U && en_p.back().question_boundary, "EN G2P question flag missing");
    Expect(hi_p.size() >= 10U && hi_p.back().question_boundary, "Devanagari G2P failed");
    Expect(hg_p.size() >= 12U, "Hinglish G2P failed");

    bool has_dental = false;
    for (const auto& t : hi_p) {
      if (t.symbol == "T_D") has_dental = true;
    }
    Expect(has_dental, "Hindi 'नमस्ते' G2P should emit dental /T_D/");
    Pass(12, "GraphemeToPhoneme English, Hindi Devanagari, and Hinglish conversion");
  }

  // 13. TTS Duration, Prosody, & Pitch (Female F0 ~212 Hz, question rise vs statement fall)
  {
    friday::stt::PhonemeInventory inv;
    friday::tts::GraphemeToPhoneme g2p(inv);
    friday::tts::PhonemeDurationController dur(inv);
    friday::tts::ProsodyController prosody;
    friday::tts::PitchGenerator pitch;

    const auto stmt_toks = g2p.Convert("I am ready.", friday::language::LanguageCode::English);
    const auto q_toks = g2p.Convert("Are you ready?", friday::language::LanguageCode::English);

    const auto stmt_timed = dur.ComputeDurations(stmt_toks, 1.0F, 1U);
    const auto q_timed = dur.ComputeDurations(q_toks, 1.0F, 2U);

    const friday::tts::VoiceProfile female{};
    Expect(female.base_f0_hz >= 195.0F && female.base_f0_hz <= 235.0F,
           "Female base F0 must be in natural female vocal range");
    const auto stmt_p = prosody.GenerateContour(stmt_timed, female, "calm_firm", 1U);
    const auto q_p = prosody.GenerateContour(q_timed, female, "warm_gentle", 2U);

    Expect(q_p.back().f0_hz > stmt_p.back().f0_hz + 25.0F,
           "Question prosody must rise at terminal boundary relative to statement fall");
    Expect(pitch.StepPhase(female.base_f0_hz, 16000U) >= 0.0F, "PitchGenerator phase invalid");
    Pass(13, "TTS Female Pitch, Duration lengthening, and Statement vs Question Prosody");
  }

  // 14. FormantSynthesizer stability & acoustic vowel/fricative differentiation
  {
    friday::stt::PhonemeInventory inv;
    friday::tts::ExcitationGenerator exc;
    friday::tts::FormantSynthesizer synth_a(16000U);
    friday::tts::FormantSynthesizer synth_i(16000U);
    friday::tts::FormantSynthesizer synth_s(16000U);
    friday::tts::PitchGenerator pitch;

    auto render_phone = [&](const char* sym, friday::tts::FormantSynthesizer& synth) {
      const auto& sp = inv.Get(*inv.FindId(sym));
      friday::tts::KlattFrameParams fp{};
      fp.f0_hz = 212.0F;
      fp.f1_hz = sp.f1_hz * 1.12F;
      fp.f2_hz = sp.f2_hz * 1.12F;
      fp.f3_hz = sp.f3_hz * 1.12F;
      fp.bw1_hz = sp.bw1_hz;
      fp.bw2_hz = sp.bw2_hz;
      fp.bw3_hz = sp.bw3_hz;
      fp.av_gain = sp.av_gain;
      fp.af_gain = sp.af_gain;
      fp.ah_gain = sp.ah_gain;
      fp.fric_center_hz = sp.fric_center_hz;
      fp.fric_bw_hz = sp.fric_bw_hz;
      fp.voiced = sp.voiced;
      synth.ConfigureFrame(fp);
      std::vector<std::int16_t> pcm(1600U, 0);
      for (std::size_t i = 0; i < pcm.size(); ++i) {
        const float ph = pitch.StepPhase(fp.f0_hz, 16000U);
        const auto s = exc.Step(ph, fp.open_quotient, fp.voiced, fp.ah_gain > 0.0F, fp.af_gain > 0.0F);
        const float y = synth.ProcessSample(s.glottal_sample, s.aspiration_noise, s.frication_noise, fp);
        Expect(std::isfinite(y), "FormantSynthesizer emitted non-finite sample");
        pcm[i] = static_cast<std::int16_t>(std::clamp(y * 14000.0F, -32767.0F, 32767.0F));
      }
      return pcm;
    };

    const auto pcm_aa = render_phone("AA", synth_a);
    const auto pcm_iy = render_phone("II", synth_i);
    const auto pcm_s = render_phone("S", synth_s);
    Expect(ComputeRmsInt16(pcm_aa) > 0.02, "Vowel /aa/ RMS too low");
    Expect(ComputeRmsInt16(pcm_iy) > 0.02, "Vowel /iy/ RMS too low");
    Expect(ComputeZcrInt16(pcm_s) > ComputeZcrInt16(pcm_aa) * 2.0,
           "Fricative /s/ ZCR should exceed voiced vowel /aa/");
    Pass(14, "FormantSynthesizer 5-resonator stability and vowel/fricative spectral differentiation");
  }

  // 15. Streaming TtsEngine multilingual synthesis & immediate cancellation
  {
    friday::tts::TtsEngine tts;
    const auto pcm_en = SynthesizeWholeUtterance(
        tts, "Hello, I am ready to help you.", friday::language::LanguageCode::English, "warm_gentle");
    const auto pcm_hi = SynthesizeWholeUtterance(
        tts, "नमस्ते, मैं आपकी मदद करने के लिए तैयार हूँ।", friday::language::LanguageCode::Hindi);
    const auto pcm_hg = SynthesizeWholeUtterance(
        tts, "Namaste, main bilkul theek hoon.", friday::language::LanguageCode::Hinglish);

    Expect(pcm_en.size() > 8000U && ComputeRmsInt16(pcm_en) > 0.015, "EN TTS audio invalid");
    Expect(pcm_hi.size() > 8000U && ComputeRmsInt16(pcm_hi) > 0.015, "HI TTS audio invalid");
    Expect(pcm_hg.size() > 8000U && ComputeRmsInt16(pcm_hg) > 0.015, "HG TTS audio invalid");

    // Verify immediate cancellation stops chunk output
    Expect(tts.BeginUtterance("This is a long sentence for barge-in testing.", friday::language::LanguageCode::English).ok(),
           "BeginUtterance failed");
    std::vector<std::int16_t> ch(640U, 0);
    bool fin = false;
    Expect(tts.SynthesizeNextChunk(ch, &fin) > 0U && !fin, "First chunk expected");
    tts.Cancel();
    Expect(!tts.IsActive(), "TTS should immediately deactivate on Cancel()");
    Expect(tts.SynthesizeNextChunk(ch, &fin) == 0U && fin, "No chunks should emit after Cancel()");
    Pass(15, "Streaming TtsEngine EN/HI/Hinglish synthesis and instant cancellation");
  }

  // 16. VoiceStateMachine 11-state transitions & invalid transition guards
  {
    friday::voice::VoiceStateMachine sm;
    using VS = friday::voice::VoiceState;
    Expect(sm.state() == VS::Idle, "Initial state must be IDLE");
    Expect(!sm.TransitionTo(VS::Speaking).ok(), "Invalid jump IDLE->SPEAKING must be rejected");
    Expect(sm.TransitionTo(VS::Listening).ok(), "IDLE->LISTENING failed");
    Expect(sm.TransitionTo(VS::SpeechDetected).ok(), "LISTENING->SPEECH_DETECTED failed");
    Expect(sm.TransitionTo(VS::Recognizing).ok(), "SPEECH_DETECTED->RECOGNIZING failed");
    Expect(sm.TransitionTo(VS::Understanding).ok(), "RECOGNIZING->UNDERSTANDING failed");
    Expect(sm.TransitionTo(VS::GeneratingResponse).ok(), "UNDERSTANDING->GENERATING_RESPONSE failed");
    Expect(sm.TransitionTo(VS::Synthesizing).ok(), "GENERATING_RESPONSE->SYNTHESIZING failed");
    Expect(sm.TransitionTo(VS::Speaking).ok(), "SYNTHESIZING->SPEAKING failed");
    Expect(sm.TransitionTo(VS::Interrupted).ok(), "SPEAKING->INTERRUPTED failed");
    Expect(sm.TransitionTo(VS::SpeechDetected).ok(), "INTERRUPTED->SPEECH_DETECTED failed");
    Expect(sm.TransitionTo(VS::Recovering).ok(), "SPEECH_DETECTED->RECOVERING failed");
    Expect(sm.TransitionTo(VS::Error).ok(), "RECOVERING->ERROR failed");
    Expect(sm.TransitionTo(VS::Idle).ok(), "ERROR->IDLE failed");
    Pass(16, "VoiceStateMachine 11-state guard matrix");
  }

  // 17. AudioOutputScheduler bounded queue & -1 flush interrupt signal
  {
    friday::audio::AudioOutputScheduler out(3200U);
    out.MarkStreamStarted();
    std::vector<std::int16_t> tone = GenerateSinePcm(300.0F, 0.3F, 1280U);
    Expect(out.EnqueueChunk(tone) == 1280U, "EnqueueChunk failed");
    std::vector<std::int16_t> pull(640U, 0);
    bool active = false;
    Expect(out.PullChunk(pull, &active) == 640 && active, "First PullChunk mismatch");

    out.CancelAndFlush(true);
    Expect(out.PullChunk(pull, &active) == -1 && !active,
           "PullChunk must return -1 immediately after CancelAndFlush");
    Expect(out.PullChunk(pull, &active) == 0, "Subsequent PullChunk should return 0 once flushed");
    Pass(17, "AudioOutputScheduler bounded queue and -1 interrupt flush signal");
  }

  // 18. Full RuntimeCoordinator + VoiceCoordinator offline conversation, barge-in & recovery
  {
    const auto rules_copy = CopyDirToTemp(rules_src, "rules");
    const auto db_copy = CopyDirToTemp(db_src, "db");

    friday::core::RuntimeCoordinator coord;
    Expect(coord.Initialize(rules_copy, db_copy).ok(), "RuntimeCoordinator initialize failed");
    Expect(coord.Start(true, true).ok(), "RuntimeCoordinator Start failed");

    // Verify full turn via synthesized input speech -> STT -> Language Pipeline -> LLM -> TTS playback
    friday::tts::TtsEngine user_sim;
    const auto user_pcm = SynthesizeWholeUtterance(
        user_sim, "hello", friday::language::LanguageCode::English);
    std::vector<std::int16_t> turn_stream(1600U, 0);
    turn_stream.insert(turn_stream.end(), user_pcm.begin(), user_pcm.end());
    turn_stream.insert(turn_stream.end(), 16000U, 0);  // 1.0 s trailing silence

    std::uint32_t seq = 0;
    for (std::size_t off = 0; off + 320U <= turn_stream.size(); off += 320U) {
      friday::audio::AudioFrameMetadata meta{
          .timestamp_ns = static_cast<std::uint64_t>(seq) * 20000000ULL,
          .sequence_number = seq++,
          .sample_rate_hz = 16000U,
          .channels = 1U,
      };
      Expect(coord.PushAudioFrame(
                 std::span<const std::int16_t>(turn_stream.data() + off, 320U), meta).ok(),
             "PushAudioFrame failed");
    }

    // Wait up to 800 ms for background VoiceCoordinator worker thread to complete turn & start TTS
    std::vector<std::int16_t> playback_buf(640U, 0);
    std::size_t pulled_samples = 0;
    for (int wait = 0; wait < 80; ++wait) {
      bool playing = false;
      const std::ptrdiff_t n = coord.PullPlaybackChunk(playback_buf, &playing);
      if (n > 0) {
        pulled_samples += static_cast<std::size_t>(n);
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    Expect(pulled_samples > 0U, "Full voice pipeline failed to produce spoken TTS response");
    Expect(coord.GetSnapshot().responses_spoken >= 1U, "responses_spoken counter not incremented");

    // Barge-in while speaking (simulate user voice interruption)
    Expect(coord.CancelSpeech().ok(), "CancelSpeech failed");
    bool still_playing = true;
    const std::ptrdiff_t interrupt_code = coord.PullPlaybackChunk(playback_buf, &still_playing);
    Expect(interrupt_code == -1 && !still_playing, "CancelSpeech must flush AudioTrack via -1");

    // Audio focus loss -> Recovering -> Gain -> Listening
    coord.NotifyAudioFocusChanged(-2);  // AUDIOFOCUS_LOSS_TRANSIENT
    Expect(coord.GetSnapshot().voice_state == friday::voice::VoiceState::Recovering,
           "Focus loss must transition voice_state to RECOVERING");
    coord.NotifyAudioFocusChanged(1);   // AUDIOFOCUS_GAIN
    Expect(coord.GetSnapshot().voice_state == friday::voice::VoiceState::Listening,
           "Focus gain must recover voice_state back to LISTENING");

    Expect(coord.Stop().ok(), "RuntimeCoordinator Stop failed");
    Expect(coord.GetSnapshot().voice_state == friday::voice::VoiceState::Idle,
           "Stop must return voice_state to IDLE");

    std::error_code ec;
    std::filesystem::remove_all(rules_copy, ec);
    std::filesystem::remove_all(db_copy, ec);
    Pass(18, "Full RuntimeCoordinator + VoiceCoordinator offline turn, barge-in, and focus recovery");
  }

  std::cout << "ALL " << g_passed << " VOICE ENGINE TESTS PASSED\n";
  return 0;
}
