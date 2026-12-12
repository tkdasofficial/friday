#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace friday::core {

enum class ErrorCode : std::uint32_t {
  Ok = 0,
  PermissionDenied = 1,
  AudioUnavailable = 2,
  ModelMissing = 3,
  ModelIncompatible = 4,
  OutOfMemory = 5,
  ServiceRestricted = 6,
  DecodeFailure = 7,
  StorageCorruption = 8,
  IntegrityFailed = 9,
  SchemaIncompatible = 10,
  RuleViolation = 11,
  DuplicateRuleId = 12,
  NotFound = 13,
  InvalidArgument = 14,
  IoError = 15,
};

struct Status {
  ErrorCode code{ErrorCode::Ok};
  std::string message{};

  [[nodiscard]] constexpr bool ok() const noexcept {
    return code == ErrorCode::Ok;
  }

  [[nodiscard]] static constexpr Status Ok() noexcept {
    return Status{ErrorCode::Ok, {}};
  }

  [[nodiscard]] static Status Error(ErrorCode c, std::string msg) {
    return Status{c, std::move(msg)};
  }
};

template <typename T>
struct Result {
  Status status{};
  T value{};

  [[nodiscard]] constexpr bool ok() const noexcept { return status.ok(); }

  [[nodiscard]] static Result<T> Ok(T val) {
    return Result<T>{Status::Ok(), std::move(val)};
  }

  [[nodiscard]] static Result<T> Error(ErrorCode code, std::string msg) {
    return Result<T>{Status::Error(code, std::move(msg)), T{}};
  }
};

enum class AssistantState : std::uint8_t {
  Disabled = 0,
  PermissionRequired = 1,
  Starting = 2,
  Listening = 3,
  Processing = 4,
  Speaking = 5,
  PausedRestricted = 6,
  Error = 7,
};

[[nodiscard]] constexpr std::string_view ToString(AssistantState state) noexcept {
  switch (state) {
    case AssistantState::Disabled:
      return "DISABLED";
    case AssistantState::PermissionRequired:
      return "PERMISSION_REQUIRED";
    case AssistantState::Starting:
      return "STARTING";
    case AssistantState::Listening:
      return "LISTENING";
    case AssistantState::Processing:
      return "PROCESSING";
    case AssistantState::Speaking:
      return "SPEAKING";
    case AssistantState::PausedRestricted:
      return "PAUSED_RESTRICTED";
    case AssistantState::Error:
      return "ERROR";
  }
  return "UNKNOWN";
}

[[nodiscard]] constexpr std::string_view ToString(ErrorCode code) noexcept {
  switch (code) {
    case ErrorCode::Ok:
      return "OK";
    case ErrorCode::PermissionDenied:
      return "PERMISSION_DENIED";
    case ErrorCode::AudioUnavailable:
      return "AUDIO_UNAVAILABLE";
    case ErrorCode::ModelMissing:
      return "MODEL_MISSING";
    case ErrorCode::ModelIncompatible:
      return "MODEL_INCOMPATIBLE";
    case ErrorCode::OutOfMemory:
      return "OUT_OF_MEMORY";
    case ErrorCode::ServiceRestricted:
      return "SERVICE_RESTRICTED";
    case ErrorCode::DecodeFailure:
      return "DECODE_FAILURE";
    case ErrorCode::StorageCorruption:
      return "STORAGE_CORRUPTION";
    case ErrorCode::IntegrityFailed:
      return "INTEGRITY_FAILED";
    case ErrorCode::SchemaIncompatible:
      return "SCHEMA_INCOMPATIBLE";
    case ErrorCode::RuleViolation:
      return "RULE_VIOLATION";
    case ErrorCode::DuplicateRuleId:
      return "DUPLICATE_RULE_ID";
    case ErrorCode::NotFound:
      return "NOT_FOUND";
    case ErrorCode::InvalidArgument:
      return "INVALID_ARGUMENT";
    case ErrorCode::IoError:
      return "IO_ERROR";
  }
  return "UNKNOWN_ERROR";
}

}  // namespace friday::core
