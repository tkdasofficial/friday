#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "friday/core/status.hpp"
#include "friday/rules/rule_enforcer.hpp"

namespace friday::memory {

struct ConversationTurn {
  std::uint64_t turn_id{0};
  std::string session_id;
  std::string user_utterance;
  std::string assistant_response;
  bool marked_important{false};
};

// Bounded, session-isolated conversation memory engine.
// Strictly separated from RulesManager (FRD-CORE-007 / FRD-MEMR-002).
class MemoryEngine {
 public:
  explicit MemoryEngine(rules::RuleEnforcer& enforcer, std::size_t max_turns_per_session = 8);

  [[nodiscard]] core::Status RecordTurn(const std::string& session_id,
                                        const std::string& user_utterance,
                                        const std::string& assistant_response,
                                        bool is_substantive);

  [[nodiscard]] core::Result<std::vector<std::string>> GetBoundedContext(
      const std::string& session_id, std::size_t max_turns = 4) const;

  [[nodiscard]] core::Status DeleteSession(const std::string& session_id, bool authorized);

  [[nodiscard]] std::size_t TotalStoredTurns() const;

 private:
  rules::RuleEnforcer& enforcer_;
  std::size_t max_turns_per_session_;
  mutable std::mutex mutex_;
  std::unordered_map<std::string, std::vector<ConversationTurn>> sessions_;
  std::uint64_t next_turn_id_{1};
};

}  // namespace friday::memory
