#include "friday/memory/memory_engine.hpp"

#include <algorithm>

namespace friday::memory {

MemoryEngine::MemoryEngine(rules::RuleEnforcer& enforcer, std::size_t max_turns_per_session)
    : enforcer_(enforcer), max_turns_per_session_(max_turns_per_session) {}

core::Status MemoryEngine::RecordTurn(const std::string& session_id,
                                      const std::string& user_utterance,
                                      const std::string& assistant_response,
                                      bool is_substantive) {
  if (session_id.empty()) {
    return core::Status::Error(core::ErrorCode::InvalidArgument, "Session ID cannot be empty");
  }

  // Enforce FRD-CORE-007 & FRD-MEMR-002: memory records never route into RulesManager.
  rules::EnforcementContext ctx{};
  ctx.stage = rules::kStageMemoryAccess;
  ctx.target_module = "MemoryEngine";
  ctx.is_memory_record = true;
  ctx.session_id = session_id;
  auto gate = enforcer_.Evaluate(ctx);
  if (!gate.ok()) {
    return gate.status;
  }
  if (!gate.value.allowed) {
    return core::Status::Error(core::ErrorCode::RuleViolation, gate.value.reason);
  }

  // FRD-MEMR-001: do not treat trivial non-substantive turns as permanent records.
  std::lock_guard lock(mutex_);
  auto& turns = sessions_[session_id];
  if (turns.size() >= max_turns_per_session_) {
    turns.erase(turns.begin());
  }
  turns.push_back(ConversationTurn{
      .turn_id = next_turn_id_++,
      .session_id = session_id,
      .user_utterance = user_utterance,
      .assistant_response = assistant_response,
      .marked_important = is_substantive,
  });
  return core::Status::Ok();
}

core::Result<std::vector<std::string>> MemoryEngine::GetBoundedContext(
    const std::string& session_id, std::size_t max_turns) const {
  std::lock_guard lock(mutex_);
  auto it = sessions_.find(session_id);
  if (it == sessions_.end()) {
    return core::Result<std::vector<std::string>>::Ok({});
  }
  const auto& turns = it->second;
  const std::size_t count = std::min(max_turns, turns.size());
  std::vector<std::string> out;
  out.reserve(count);
  for (std::size_t i = turns.size() - count; i < turns.size(); ++i) {
    out.push_back("U: " + turns[i].user_utterance + " | F: " + turns[i].assistant_response);
  }
  return core::Result<std::vector<std::string>>::Ok(std::move(out));
}

core::Status MemoryEngine::DeleteSession(const std::string& session_id, bool authorized) {
  if (!authorized) {
    return core::Status::Error(core::ErrorCode::PermissionDenied,
                               "Session deletion requires explicit authorization");
  }
  std::lock_guard lock(mutex_);
  sessions_.erase(session_id);
  return core::Status::Ok();
}

std::size_t MemoryEngine::TotalStoredTurns() const {
  std::lock_guard lock(mutex_);
  std::size_t total = 0;
  for (const auto& [_, turns] : sessions_) {
    total += turns.size();
  }
  return total;
}

}  // namespace friday::memory
