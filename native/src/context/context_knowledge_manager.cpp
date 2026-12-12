#include "friday/database/domain_managers.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

#include "friday/database/hbin_database_io.hpp"

namespace friday::context {

namespace {

std::string LowerAscii(std::string_view sv) {
  std::string out(sv);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

}  // namespace

core::Result<std::vector<database::ContextKnowledgeRecord>>
ContextKnowledgeManager::GetAllContextRules() {
  std::vector<database::ContextKnowledgeRecord> out;
  const auto entries = db_.QueryDomain("CONTEXT");
  for (const auto& idx : entries) {
    auto blk = db_.LoadRecordBlock(idx.record_id);
    if (!blk.ok()) {
      return core::Result<std::vector<database::ContextKnowledgeRecord>>::Error(
          blk.status.code, blk.status.message);
    }
    auto dec = database::HbinDatabaseCodec::DecodeContextKnowledge(blk.value);
    if (!dec.ok()) {
      return core::Result<std::vector<database::ContextKnowledgeRecord>>::Error(
          dec.status.code, dec.status.message);
    }
    out.push_back(std::move(dec.value));
  }
  return core::Result<std::vector<database::ContextKnowledgeRecord>>::Ok(std::move(out));
}

core::Result<database::ContextKnowledgeRecord> ContextKnowledgeManager::ResolveReferenceHint(
    const std::string& prior_turn, const std::string& current_turn) {
  auto all = GetAllContextRules();
  if (!all.ok()) {
    return core::Result<database::ContextKnowledgeRecord>::Error(all.status.code,
                                                                all.status.message);
  }
  const std::string lower_prior = LowerAscii(prior_turn);
  const std::string lower_curr = LowerAscii(current_turn);

  int best_score = 0;
  std::size_t best_idx = 0;
  bool found = false;

  for (std::size_t i = 0; i < all.value.size(); ++i) {
    const auto& r = all.value[i];
    int score = 0;
    const std::string r_curr = LowerAscii(r.current_turn);
    const std::string r_prior = LowerAscii(r.prior_turn);
    if (!r_curr.empty() && lower_curr == r_curr) score += 50;
    else if (!r_curr.empty() && lower_curr.find(r_curr) != std::string::npos) score += 20;

    if (!r_prior.empty() && !lower_prior.empty()) {
      if (lower_prior == r_prior) score += 40;
      else if (lower_prior.find("फोन") != std::string::npos &&
               r_prior.find("फोन") != std::string::npos) {
        score += 25;
      } else if (lower_prior.find("phone") != std::string::npos &&
                 r_prior.find("phone") != std::string::npos) {
        score += 20;
      }
    }

    if (r.context_type == "ambiguity" &&
        (lower_curr.find("light") != std::string::npos ||
         lower_curr.find("कब") != std::string::npos ||
         lower_curr.find("tomorrow") != std::string::npos)) {
      score += 10;
    }
    if (r.context_type == "pronoun_resolution" &&
        (lower_curr.find("जो ") != std::string::npos ||
         lower_curr.find("that") != std::string::npos ||
         lower_curr.find("why") != std::string::npos ||
         lower_curr.find("क्यों") != std::string::npos)) {
      score += 15;
    }

    if (score > best_score) {
      best_score = score;
      best_idx = i;
      found = true;
    }
  }

  if (!found) {
    return core::Result<database::ContextKnowledgeRecord>::Error(
        core::ErrorCode::NotFound, "No matching context resolution rule");
  }
  return core::Result<database::ContextKnowledgeRecord>::Ok(all.value[best_idx]);
}

}  // namespace friday::context
