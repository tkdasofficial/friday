#include <jni.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "friday/core/runtime_coordinator.hpp"

namespace {

std::mutex g_lifecycle_mutex;
std::shared_ptr<friday::core::RuntimeCoordinator> g_coordinator;

std::shared_ptr<friday::core::RuntimeCoordinator> AcquireCoordinator() {
  std::lock_guard lock(g_lifecycle_mutex);
  return g_coordinator;
}

std::string JStringToStd(JNIEnv* env, jstring jstr) {
  if (!jstr) return {};
  const char* chars = env->GetStringUTFChars(jstr, nullptr);
  if (!chars) return {};
  std::string out(chars);
  env->ReleaseStringUTFChars(jstr, chars);
  return out;
}

std::string EscapeJsonString(std::string_view in) {
  std::string out;
  out.reserve(in.size());
  for (unsigned char c : in) {
    if (c == '"' || c == '\\') out.push_back('\\');
    if (c == '\n') out += "\\n";
    else out.push_back(static_cast<char>(c));
  }
  return out;
}

}  // namespace

extern "C" {

JNIEXPORT jint JNICALL Java_com_friday_nativebridge_FridayNativeBridge_nativeCreate(
    JNIEnv* env, jobject /*thiz*/, jstring rulesRootPath, jstring dbRootPath) {
  std::lock_guard lock(g_lifecycle_mutex);
  const std::string rules_path = JStringToStd(env, rulesRootPath);
  const std::string db_path = JStringToStd(env, dbRootPath);
  const std::filesystem::path config_path =
      std::filesystem::path(rules_path).parent_path() / "config" / "friday.hbin";
  auto coord = std::make_shared<friday::core::RuntimeCoordinator>();
  const auto st = coord->Initialize(rules_path, db_path, config_path);
  g_coordinator = std::move(coord);
  return static_cast<jint>(st.code);
}

JNIEXPORT jint JNICALL Java_com_friday_nativebridge_FridayNativeBridge_nativeLoadConfigHbin(
    JNIEnv* env, jobject /*thiz*/, jstring configHbinPath) {
  auto coord = AcquireCoordinator();
  if (!coord) return static_cast<jint>(friday::core::ErrorCode::ServiceRestricted);
  return static_cast<jint>(coord->ReloadConfig(JStringToStd(env, configHbinPath)).code);
}

JNIEXPORT jint JNICALL Java_com_friday_nativebridge_FridayNativeBridge_nativeUpdateConfigFromJsonl(
    JNIEnv* env, jobject /*thiz*/, jstring jsonlPath, jstring targetHbinPath) {
  auto coord = AcquireCoordinator();
  if (!coord) return static_cast<jint>(friday::core::ErrorCode::ServiceRestricted);
  return static_cast<jint>(
      coord->SafeUpdateConfigFromJsonl(JStringToStd(env, jsonlPath),
                                       JStringToStd(env, targetHbinPath))
          .code);
}

JNIEXPORT jint JNICALL Java_com_friday_nativebridge_FridayNativeBridge_nativeStart(
    JNIEnv* /*env*/, jobject /*thiz*/, jboolean micPermissionGranted, jboolean fgsEligible) {
  auto coord = AcquireCoordinator();
  if (!coord) return static_cast<jint>(friday::core::ErrorCode::ServiceRestricted);
  return static_cast<jint>(
      coord->Start(micPermissionGranted == JNI_TRUE, fgsEligible == JNI_TRUE).code);
}

JNIEXPORT jint JNICALL Java_com_friday_nativebridge_FridayNativeBridge_nativeStop(
    JNIEnv* /*env*/, jobject /*thiz*/) {
  auto coord = AcquireCoordinator();
  if (!coord) return static_cast<jint>(friday::core::ErrorCode::Ok);
  return static_cast<jint>(coord->Stop().code);
}

JNIEXPORT jint JNICALL Java_com_friday_nativebridge_FridayNativeBridge_nativePushAudioFrame(
    JNIEnv* env,
    jobject /*thiz*/,
    jshortArray pcmSamples,
    jint length,
    jlong timestampNs,
    jint sequenceNumber,
    jint sampleRateHz) {
  auto coord = AcquireCoordinator();
  if (!coord || !pcmSamples || length <= 0 || length > 16000) {
    return static_cast<jint>(friday::core::ErrorCode::InvalidArgument);
  }
  // Fixed stack buffer for standard <= 100 ms frames (avoids heap allocations on audio thread)
  if (length <= 1600) {
    std::int16_t stack_buf[1600];
    env->GetShortArrayRegion(pcmSamples, 0, length, stack_buf);
    friday::audio::AudioFrameMetadata meta{
        .timestamp_ns = static_cast<std::uint64_t>(timestampNs),
        .sequence_number = static_cast<std::uint32_t>(sequenceNumber),
        .sample_rate_hz = static_cast<std::uint32_t>(sampleRateHz),
        .channels = 1U,
    };
    return static_cast<jint>(
        coord->PushAudioFrame(std::span<const std::int16_t>(stack_buf, static_cast<std::size_t>(length)), meta).code);
  }

  std::vector<std::int16_t> buf(static_cast<std::size_t>(length));
  env->GetShortArrayRegion(pcmSamples, 0, length, buf.data());
  friday::audio::AudioFrameMetadata meta{
      .timestamp_ns = static_cast<std::uint64_t>(timestampNs),
      .sequence_number = static_cast<std::uint32_t>(sequenceNumber),
      .sample_rate_hz = static_cast<std::uint32_t>(sampleRateHz),
      .channels = 1U,
  };
  return static_cast<jint>(coord->PushAudioFrame(buf, meta).code);
}

JNIEXPORT jint JNICALL Java_com_friday_nativebridge_FridayNativeBridge_nativePullTtsAudioChunk(
    JNIEnv* env, jobject /*thiz*/, jshortArray outBuffer, jint maxSamples) {
  auto coord = AcquireCoordinator();
  if (!coord || !outBuffer || maxSamples <= 0 || maxSamples > 4096) {
    return 0;
  }
  std::int16_t stack_buf[4096];
  bool playing = false;
  const std::ptrdiff_t pulled = coord->PullPlaybackChunk(
      std::span<std::int16_t>(stack_buf, static_cast<std::size_t>(maxSamples)), &playing);
  if (pulled < 0) {
    return -1;  // Interruption / barge-in signal: AudioTrack must pause & flush immediately
  }
  if (pulled > 0) {
    env->SetShortArrayRegion(outBuffer, 0, static_cast<jsize>(pulled), stack_buf);
  }
  return static_cast<jint>(pulled);
}

JNIEXPORT void JNICALL Java_com_friday_nativebridge_FridayNativeBridge_nativeNotifyAudioFocusChanged(
    JNIEnv* /*env*/, jobject /*thiz*/, jint focusChange) {
  auto coord = AcquireCoordinator();
  if (coord) {
    coord->NotifyAudioFocusChanged(static_cast<int>(focusChange));
  }
}

JNIEXPORT void JNICALL Java_com_friday_nativebridge_FridayNativeBridge_nativeNotifyAudioDeviceError(
    JNIEnv* env, jobject /*thiz*/, jstring reason) {
  auto coord = AcquireCoordinator();
  if (coord) {
    coord->ReportAudioDeviceError(JStringToStd(env, reason));
  }
}

JNIEXPORT void JNICALL Java_com_friday_nativebridge_FridayNativeBridge_nativeMarkAudioDeviceRecovered(
    JNIEnv* /*env*/, jobject /*thiz*/) {
  auto coord = AcquireCoordinator();
  if (coord) {
    coord->MarkAudioDeviceRecovered();
  }
}

JNIEXPORT jint JNICALL Java_com_friday_nativebridge_FridayNativeBridge_nativeCancelSpeech(
    JNIEnv* /*env*/, jobject /*thiz*/) {
  auto coord = AcquireCoordinator();
  if (!coord) return static_cast<jint>(friday::core::ErrorCode::ServiceRestricted);
  return static_cast<jint>(coord->CancelSpeech().code);
}

JNIEXPORT jstring JNICALL Java_com_friday_nativebridge_FridayNativeBridge_nativeGetSnapshotJson(
    JNIEnv* env, jobject /*thiz*/) {
  auto coord = AcquireCoordinator();
  if (!coord) {
    return env->NewStringUTF(
        "{\"state\":\"DISABLED\",\"voiceState\":\"IDLE\",\"rulesReady\":false,"
        "\"integrityVerified\":false,\"totalRules\":0,\"cachedRules\":0,\"rulesetVersion\":\"0.0.0\","
        "\"dbReady\":false,\"dbIntegrityVerified\":false,\"dbIndexedRecords\":0,"
        "\"dbCacheEntries\":0,\"dbCacheCapacity\":0,\"dbRamBytes\":0,\"dbVersion\":\"0.0.0\","
        "\"lastErrorCode\":\"NOT_INITIALIZED\",\"framesProcessed\":0,\"ttsActive\":false}");
  }
  const auto s = coord->GetSnapshot();
  std::string json = "{";
  json += "\"state\":\"" + std::string(friday::core::ToString(s.state)) + "\",";
  json += "\"voiceState\":\"" + std::string(friday::voice::ToString(s.voice_state)) + "\",";
  json += "\"rulesReady\":" + std::string(s.rules_ready ? "true" : "false") + ",";
  json += "\"integrityVerified\":" + std::string(s.integrity_verified ? "true" : "false") + ",";
  json += "\"totalRules\":" + std::to_string(s.total_rules) + ",";
  json += "\"cachedRules\":" + std::to_string(s.cached_rules) + ",";
  json += "\"rulesetVersion\":\"" + s.ruleset_version + "\",";
  json += "\"dbReady\":" + std::string(s.db_ready ? "true" : "false") + ",";
  json += "\"dbIntegrityVerified\":" + std::string(s.db_integrity_verified ? "true" : "false") + ",";
  json += "\"dbIndexedRecords\":" + std::to_string(s.db_indexed_records) + ",";
  json += "\"dbCacheEntries\":" + std::to_string(s.db_cache_entries) + ",";
  json += "\"dbCacheCapacity\":" + std::to_string(s.db_cache_capacity) + ",";
  json += "\"dbRamBytes\":" + std::to_string(s.db_ram_bytes) + ",";
  json += "\"dbVersion\":\"" + s.db_version + "\",";
  json += "\"lastErrorCode\":\"" + s.last_error_code + "\",";
  json += "\"framesProcessed\":" + std::to_string(s.frames_processed) + ",";
  json += "\"vadActive\":" + std::string(s.vad_speech_active ? "true" : "false") + ",";
  json += "\"ttsActive\":" + std::string(s.tts_active ? "true" : "false") + ",";
  json += "\"configLoaded\":" + std::string(s.config_loaded ? "true" : "false") + ",";
  json += "\"configUsingDefaults\":" + std::string(s.config_using_defaults ? "true" : "false") + ",";
  json += "\"configVersion\":\"" + EscapeJsonString(s.config_version) + "\"";
  json += "}";
  return env->NewStringUTF(json.c_str());
}

JNIEXPORT jstring JNICALL Java_com_friday_nativebridge_FridayNativeBridge_nativeGetRulesSummaryJson(
    JNIEnv* env, jobject /*thiz*/, jstring categoryFilter) {
  auto coord = AcquireCoordinator();
  if (!coord) {
    return env->NewStringUTF("[]");
  }
  const std::string cat = JStringToStd(env, categoryFilter);
  auto& rm = coord->rules_manager();
  const auto manifest = rm.GetManifest();
  std::string json = "[";
  bool first = true;
  if (!cat.empty()) {
    auto res = rm.GetRulesByCategory(cat);
    if (res.ok()) {
      for (const auto& r : res.value) {
        if (!first) json += ",";
        first = false;
        json += "{\"id\":\"" + r.rule_id + "\",\"category\":\"" + r.category +
                "\",\"name\":\"" + EscapeJsonString(r.rule_name) + "\",\"priority\":" +
                std::to_string(r.priority) + ",\"enabled\":" +
                (r.enabled ? "true" : "false") + "}";
      }
    }
  } else {
    for (const auto& m : manifest) {
      if (!first) json += ",";
      first = false;
      json += "{\"path\":\"" + m.relative_path + "\",\"category\":\"" + m.category +
              "\",\"ruleCount\":" + std::to_string(m.rule_count) +
              ",\"maxPriority\":" + std::to_string(m.max_priority) + "}";
    }
  }
  json += "]";
  return env->NewStringUTF(json.c_str());
}

JNIEXPORT jstring JNICALL
Java_com_friday_nativebridge_FridayNativeBridge_nativeInspectKnowledgeJson(
    JNIEnv* env, jobject /*thiz*/, jstring mode, jstring query) {
  auto coord = AcquireCoordinator();
  if (!coord) {
    return env->NewStringUTF("{\"error\":\"NOT_INITIALIZED\"}");
  }
  const std::string out =
      coord->InspectKnowledgeJson(JStringToStd(env, mode), JStringToStd(env, query));
  return env->NewStringUTF(out.c_str());
}

JNIEXPORT jstring JNICALL Java_com_friday_nativebridge_FridayNativeBridge_nativeEvaluateVoiceTurn(
    JNIEnv* env, jobject /*thiz*/, jstring utterance, jfloat confidence) {
  auto coord = AcquireCoordinator();
  if (!coord) {
    return env->NewStringUTF("{\"error\":\"NOT_INITIALIZED\"}");
  }
  const std::string text = JStringToStd(env, utterance);
  const auto res = coord->ProcessUtterance(text, "android_session", confidence, false);
  if (!res.ok()) {
    const std::string err = "{\"error\":\"" + std::string(friday::core::ToString(res.status.code)) + "\"}";
    return env->NewStringUTF(err.c_str());
  }
  const std::string json =
      "{\"response\":\"" + EscapeJsonString(res.value.response_text) +
      "\",\"language\":\"" + friday::language::LanguageEngine::LanguageTag(res.value.response_language) +
      "\",\"refused\":" + (res.value.refused ? "true" : "false") +
      ",\"ruleId\":\"" + res.value.enforcement_rule_id + "\"}";
  return env->NewStringUTF(json.c_str());
}

JNIEXPORT void JNICALL Java_com_friday_nativebridge_FridayNativeBridge_nativeDestroy(
    JNIEnv* /*env*/, jobject /*thiz*/) {
  std::lock_guard lock(g_lifecycle_mutex);
  if (g_coordinator) {
    (void)g_coordinator->Stop();
    g_coordinator.reset();
  }
}

}  // extern "C"
