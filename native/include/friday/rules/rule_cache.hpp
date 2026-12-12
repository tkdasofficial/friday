#pragma once

#include <cstddef>
#include <cstdint>
#include <list>
#include <optional>
#include <string>
#include <unordered_map>

#include "friday/rules/rule_types.hpp"

namespace friday::rules {

// Bounded LRU cache so FRIDAY never loads all rule files into RAM simultaneously.
class BoundedRuleCache {
 public:
  explicit BoundedRuleCache(std::size_t capacity = 32) noexcept : capacity_(capacity) {}

  void SetCapacity(std::size_t new_capacity) {
    capacity_ = new_capacity;
    EvictIfNeeded();
  }

  [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }
  [[nodiscard]] std::size_t size() const noexcept { return map_.size(); }
  [[nodiscard]] std::uint64_t hits() const noexcept { return hits_; }
  [[nodiscard]] std::uint64_t misses() const noexcept { return misses_; }

  [[nodiscard]] std::optional<RuleRecord> Get(const std::string& rule_id) {
    auto it = map_.find(rule_id);
    if (it == map_.end()) {
      ++misses_;
      return std::nullopt;
    }
    ++hits_;
    lru_.splice(lru_.begin(), lru_, it->second);
    return it->second->second;
  }

  void Put(const RuleRecord& rule) {
    if (capacity_ == 0) {
      return;
    }
    auto it = map_.find(rule.rule_id);
    if (it != map_.end()) {
      it->second->second = rule;
      lru_.splice(lru_.begin(), lru_, it->second);
      return;
    }
    lru_.emplace_front(rule.rule_id, rule);
    map_[rule.rule_id] = lru_.begin();
    EvictIfNeeded();
  }

  void Invalidate(const std::string& rule_id) {
    auto it = map_.find(rule_id);
    if (it != map_.end()) {
      lru_.erase(it->second);
      map_.erase(it);
    }
  }

  void Clear() noexcept {
    lru_.clear();
    map_.clear();
  }

 private:
  void EvictIfNeeded() {
    while (map_.size() > capacity_ && !lru_.empty()) {
      const auto& last = lru_.back();
      map_.erase(last.first);
      lru_.pop_back();
    }
  }

  using Entry = std::pair<std::string, RuleRecord>;
  std::size_t capacity_;
  std::list<Entry> lru_;
  std::unordered_map<std::string, std::list<Entry>::iterator> map_;
  std::uint64_t hits_{0};
  std::uint64_t misses_{0};
};

}  // namespace friday::rules
