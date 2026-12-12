# FRIDAY Third-Party Notices & Originality Attribution

## 1. Custom C++23 Voice, Language & Storage Engines (Original Implementation)
All core intelligence, speech, and storage engines in `native/` are original C++23 implementations authored specifically for FRIDAY with zero third-party speech, LLM, or binary serialization libraries:

- **Custom STT Engine (`native/include/friday/stt/`, `native/src/stt/`):** Original DC-offset/noise-floor preprocessor, adaptive SNR+ZCR VAD with pre-roll ring, 512-point Radix-2 Cooley-Tukey FFT, 26-band HTK Mel filterbank, DCT-II 13-coeff MFCC + 39-dim deltas + CMVN, 51-phoneme EN/HI/Hinglish inventory, 3-state left-to-right diagonal-Gaussian HMM (`AcousticModel`) with supervised Viterbi-EM trainer & `.hbin` serializer, and time-synchronous Viterbi beam + open phoneme-loop `HmmDecoder`.
- **Custom TTS Engine (`native/include/friday/tts/`, `native/src/tts/`):** Original EN/Devanagari/Hinglish text normalizer, multilingual rule+lexicon G2P, phoneme duration controller, female prosody contour generator (`212 Hz` baseline F0), Rosenberg/LF-inspired glottal excitation + LFSR noise generator, 5-formant cascade + nasal pole/zero + frication bypass Klatt-style synthesizer, and streaming 5 ms coarticulated PCM16 chunk synthesizer.
- **Full-Duplex Audio & Voice Coordinator (`native/include/friday/audio/`, `native/include/friday/voice/`):** Original bounded PCM16 circular ring buffer, 64-tap NLMS acoustic echo controller + double-talk detector, bounded 2.0 s `AudioOutputScheduler` with `-1` barge-in flush signaling, `AudioSessionManager`, and 11-state `VoiceStateMachine`.
- **Heaven Binary Language (`.hbin`) & Governance (`native/src/hbin/`, `native/src/rules/`, `native/src/database/`):** Custom explicit-endianness binary storage format with CRC32 + SHA-256 verification and WAL recovery.

## 2. Prohibited Dependencies Explicitly Absent
- **No** Android `SpeechRecognizer`
- **No** Android `android.speech.tts.TextToSpeech`
- **No** Vosk, Whisper, Sherpa-ONNX, Kaldi, Piper, Coqui, eSpeak, TensorFlow Lite, ONNX Runtime, llama.cpp, or OpenAI/Gemini/cloud SDKs.

## 3. Android OS Shell Dependencies (Kotlin Platform Integration Only)
Standard AndroidX / Kotlin Jetpack libraries used exclusively for Android lifecycle, foreground service, notifications, Quick Settings Tile, Material 3 UI, and Preferences DataStore:
- AndroidX Core KTX, Activity Compose, Lifecycle ViewModel/Runtime Compose (`Apache-2.0`)
- Jetpack Compose UI & Material 3 (`Apache-2.0`)
- AndroidX DataStore Preferences (`Apache-2.0`)
- Kotlin Coroutines (`Apache-2.0`)
- Unit Testing: JUnit 4 (`EPL-1.0`), Robolectric (`MIT`), AndroidX Test (`Apache-2.0`)
