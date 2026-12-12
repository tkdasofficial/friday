#include "friday/stt/hmm_decoder.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <unordered_map>

namespace friday::stt {

namespace {
constexpr float kNegInf = -1e18F;
}  // namespace

HmmDecoder::HmmDecoder(const PhonemeInventory& inventory, const AcousticModel& acoustic_model)
    : inventory_(inventory), model_(acoustic_model) {
  RebuildTrie();
}

void HmmDecoder::SetLexicon(std::vector<LexiconEntry> entries) {
  lexicon_ = std::move(entries);
  RebuildTrie();
}

void HmmDecoder::AddLexiconEntry(LexiconEntry entry) {
  if (!entry.word.empty() && !entry.phonemes.empty()) {
    lexicon_.push_back(std::move(entry));
    RebuildTrie();
  }
}

void HmmDecoder::RebuildTrie() {
  trie_.clear();
  trie_.push_back(TrieNode{});  // Root node 0
  for (std::size_t w = 0U; w < lexicon_.size(); ++w) {
    const auto& entry = lexicon_[w];
    if (entry.phonemes.empty()) continue;
    std::uint32_t cur = 0U;
    for (std::uint16_t pid : entry.phonemes) {
      std::uint32_t next_node = 0U;
      for (const auto& [cpid, cnode] : trie_[cur].children) {
        if (cpid == pid) {
          next_node = cnode;
          break;
        }
      }
      if (next_node == 0U) {
        next_node = static_cast<std::uint32_t>(trie_.size());
        trie_[cur].children.emplace_back(pid, next_node);
        TrieNode node{};
        node.phoneme_id = pid;
        trie_.push_back(std::move(node));
      }
      cur = next_node;
    }
    if (trie_[cur].terminal_word_idx < 0 || entry.lm_log_prior > trie_[cur].best_lm_prior) {
      trie_[cur].terminal_word_idx = static_cast<std::int32_t>(w);
      trie_[cur].best_lm_prior = entry.lm_log_prior;
    }
  }
}

std::vector<PhonemeAlignment> HmmDecoder::ForcedAlign(
    const std::vector<MfccExtractor::StaticVector>& mfccs,
    const std::vector<std::uint16_t>& phoneme_seq,
    float* total_log_likelihood_out) const {
  std::vector<PhonemeAlignment> aligned;
  if (mfccs.empty() || phoneme_seq.empty()) {
    if (total_log_likelihood_out) *total_log_likelihood_out = kNegInf;
    return aligned;
  }

  const std::size_t T = mfccs.size();
  const std::size_t M = phoneme_seq.size();
  const std::size_t S = M * PhonemeHmm::kStates;

  if (T < M) {
    if (total_log_likelihood_out) *total_log_likelihood_out = kNegInf;
    return aligned;
  }

  std::vector<float> dp_prev(S, kNegInf);
  std::vector<float> dp_cur(S, kNegInf);
  std::vector<std::vector<std::uint32_t>> bp(T, std::vector<std::uint32_t>(S, 0U));

  dp_prev[0] = model_.LogEmission(phoneme_seq[0], 0U, mfccs[0]);
  for (std::size_t t = 1U; t < T; ++t) {
    std::fill(dp_cur.begin(), dp_cur.end(), kNegInf);
    for (std::size_t s = 0U; s < S; ++s) {
      const std::uint16_t pid = phoneme_seq[s / PhonemeHmm::kStates];
      const std::size_t st = s % PhonemeHmm::kStates;
      const auto& hmm = model_.GetHmm(pid);

      float best = dp_prev[s] + hmm.log_self_loop[st];
      std::uint32_t best_prev = static_cast<std::uint32_t>(s);
      if (s > 0U) {
        const std::uint16_t ppid = phoneme_seq[(s - 1U) / PhonemeHmm::kStates];
        const std::size_t pst = (s - 1U) % PhonemeHmm::kStates;
        const float adv = dp_prev[s - 1U] + model_.GetHmm(ppid).log_advance[pst];
        if (adv > best) {
          best = adv;
          best_prev = static_cast<std::uint32_t>(s - 1U);
        }
      }
      dp_cur[s] = best + model_.LogEmission(pid, st, mfccs[t]);
      bp[t][s] = best_prev;
    }
    dp_prev.swap(dp_cur);
  }

  if (total_log_likelihood_out) {
    *total_log_likelihood_out = dp_prev[S - 1U];
  }

  std::vector<std::uint32_t> path(T, 0U);
  path[T - 1U] = static_cast<std::uint32_t>(S - 1U);
  for (std::size_t t = T - 1U; t > 0U; --t) {
    path[t - 1U] = bp[t][path[t]];
  }

  std::size_t span_start = 0U;
  std::size_t cur_m = path[0] / PhonemeHmm::kStates;
  double span_ll = 0.0;
  for (std::size_t t = 0U; t < T; ++t) {
    const std::size_t m = path[t] / PhonemeHmm::kStates;
    const std::size_t st = path[t] % PhonemeHmm::kStates;
    const float ll = model_.LogEmission(phoneme_seq[m], st, mfccs[t]);
    if (m != cur_m) {
      const auto pid = phoneme_seq[cur_m];
      aligned.push_back(PhonemeAlignment{
          .phoneme_id = pid,
          .symbol = std::string(inventory_.Get(pid).symbol),
          .start_frame = static_cast<std::uint32_t>(span_start),
          .end_frame = static_cast<std::uint32_t>(t - 1U),
          .avg_log_likelihood = static_cast<float>(span_ll / static_cast<double>(t - span_start)),
      });
      cur_m = m;
      span_start = t;
      span_ll = 0.0;
    }
    span_ll += static_cast<double>(ll);
  }
  const auto last_pid = phoneme_seq[cur_m];
  aligned.push_back(PhonemeAlignment{
      .phoneme_id = last_pid,
      .symbol = std::string(inventory_.Get(last_pid).symbol),
      .start_frame = static_cast<std::uint32_t>(span_start),
      .end_frame = static_cast<std::uint32_t>(T - 1U),
      .avg_log_likelihood = static_cast<float>(span_ll / static_cast<double>(T - span_start)),
  });
  return aligned;
}

float HmmDecoder::ScoreLexiconWord(const std::vector<MfccExtractor::StaticVector>& mfccs,
                                   const LexiconEntry& entry) const {
  float ll = kNegInf;
  (void)ForcedAlign(mfccs, entry.phonemes, &ll);
  return ll + entry.lm_log_prior;
}

std::vector<PhonemeAlignment> HmmDecoder::DecodePhonemeLoop(
    const std::vector<MfccExtractor::StaticVector>& mfccs,
    float* total_score_out) const {
  std::vector<PhonemeAlignment> out;
  const std::size_t T = mfccs.size();
  const std::size_t P = inventory_.Count();
  if (T == 0U || P == 0U) {
    if (total_score_out) *total_score_out = kNegInf;
    return out;
  }

  // Open phoneme-loop Viterbi across all P phoneme 3-state HMMs
  const std::size_t S = P * PhonemeHmm::kStates;
  std::vector<float> dp_prev(S, kNegInf);
  std::vector<float> dp_cur(S, kNegInf);
  std::vector<std::vector<std::uint32_t>> bp(T, std::vector<std::uint32_t>(S, 0U));

  for (std::size_t p = 0U; p < P; ++p) {
    const std::size_t s0 = p * PhonemeHmm::kStates;
    dp_prev[s0] = model_.LogEmission(static_cast<std::uint16_t>(p), 0U, mfccs[0]);
  }

  constexpr float kPhonemeLoopPenalty = -6.0F;
  for (std::size_t t = 1U; t < T; ++t) {
    // Best exiting score at frame t-1 from any phoneme's final state (state 2)
    float best_exit = kNegInf;
    std::uint32_t best_exit_state = 0U;
    for (std::size_t p = 0U; p < P; ++p) {
      const std::size_t s_end = p * PhonemeHmm::kStates + (PhonemeHmm::kStates - 1U);
      const float exit_cand = dp_prev[s_end] + model_.GetHmm(static_cast<std::uint16_t>(p)).log_advance[2];
      if (exit_cand > best_exit) {
        best_exit = exit_cand;
        best_exit_state = static_cast<std::uint32_t>(s_end);
      }
    }

    for (std::size_t p = 0U; p < P; ++p) {
      const auto pid = static_cast<std::uint16_t>(p);
      const auto& hmm = model_.GetHmm(pid);
      for (std::size_t st = 0U; st < PhonemeHmm::kStates; ++st) {
        const std::size_t s = p * PhonemeHmm::kStates + st;
        float best = dp_prev[s] + hmm.log_self_loop[st];
        std::uint32_t prev = static_cast<std::uint32_t>(s);

        if (st == 0U) {
          const float trans_in = best_exit + kPhonemeLoopPenalty;
          if (trans_in > best) {
            best = trans_in;
            prev = best_exit_state;
          }
        } else {
          const float adv = dp_prev[s - 1U] + hmm.log_advance[st - 1U];
          if (adv > best) {
            best = adv;
            prev = static_cast<std::uint32_t>(s - 1U);
          }
        }
        dp_cur[s] = best + model_.LogEmission(pid, st, mfccs[t]);
        bp[t][s] = prev;
      }
    }
    dp_prev.swap(dp_cur);
  }

  float best_final = kNegInf;
  std::uint32_t best_s = 0U;
  for (std::size_t s = 0U; s < S; ++s) {
    if (dp_prev[s] > best_final) {
      best_final = dp_prev[s];
      best_s = static_cast<std::uint32_t>(s);
    }
  }
  if (total_score_out) {
    *total_score_out = best_final;
  }

  std::vector<std::uint32_t> path(T, 0U);
  path[T - 1U] = best_s;
  for (std::size_t t = T - 1U; t > 0U; --t) {
    path[t - 1U] = bp[t][path[t]];
  }

  std::size_t start = 0U;
  std::uint16_t cur_p = static_cast<std::uint16_t>(path[0] / PhonemeHmm::kStates);
  for (std::size_t t = 1U; t < T; ++t) {
    const auto p = static_cast<std::uint16_t>(path[t] / PhonemeHmm::kStates);
    if (p != cur_p) {
      if (cur_p != PhonemeInventory::kSilenceId) {
        out.push_back(PhonemeAlignment{
            .phoneme_id = cur_p,
            .symbol = std::string(inventory_.Get(cur_p).symbol),
            .start_frame = static_cast<std::uint32_t>(start),
            .end_frame = static_cast<std::uint32_t>(t - 1U),
            .avg_log_likelihood = best_final / static_cast<float>(T),
        });
      }
      cur_p = p;
      start = t;
    }
  }
  if (cur_p != PhonemeInventory::kSilenceId) {
    out.push_back(PhonemeAlignment{
        .phoneme_id = cur_p,
        .symbol = std::string(inventory_.Get(cur_p).symbol),
        .start_frame = static_cast<std::uint32_t>(start),
        .end_frame = static_cast<std::uint32_t>(T - 1U),
        .avg_log_likelihood = best_final / static_cast<float>(T),
    });
  }
  return out;
}

RecognitionResult HmmDecoder::Decode(const std::vector<MfccExtractor::StaticVector>& mfccs,
                                     const HmmDecodeConfig& cfg) const {
  RecognitionResult res{};
  res.frame_count = static_cast<std::uint32_t>(mfccs.size());
  res.speech_duration_ms = static_cast<std::uint32_t>(mfccs.size() * 10U);
  res.used_corpus_trained_model = model_.IsCorpusTrained();

  if (mfccs.empty()) {
    return res;
  }

  const std::size_t T = mfccs.size();
  const std::size_t P = inventory_.Count();

  // Precompute frame emission cache [T x P x 3] once so beam search & word scoring are O(1)/state
  std::vector<float> emit_cache(T * P * PhonemeHmm::kStates, kNegInf);
  for (std::size_t t = 0U; t < T; ++t) {
    for (std::size_t p = 0U; p < P; ++p) {
      for (std::size_t st = 0U; st < PhonemeHmm::kStates; ++st) {
        emit_cache[(t * P + p) * PhonemeHmm::kStates + st] =
            model_.LogEmission(static_cast<std::uint16_t>(p), st, mfccs[t]);
      }
    }
  }
  auto emit_at = [&](std::size_t t, std::uint16_t pid, std::size_t st) -> float {
    return emit_cache[(t * P + pid) * PhonemeHmm::kStates + st];
  };

  if (!lexicon_.empty() && trie_.size() > 1U) {
    // Time-synchronous phonetic prefix-trie Viterbi beam search across multi-word sequences.
    // State `best_at_end[t]` stores the best accumulated score reaching a word boundary at frame t.
    struct WordBackptr {
      float score{kNegInf};
      std::ptrdiff_t prev_end_frame{-1};
      std::size_t word_idx{0};
    };
    std::vector<WordBackptr> best_at_end(T + 1U);
    best_at_end[0].score = 0.0F;

    const std::size_t num_states = trie_.size() * PhonemeHmm::kStates;
    const std::size_t max_beam = std::max<std::size_t>(cfg.beam_width * 24U, 512U);

    std::vector<float> cur_score(num_states, kNegInf);
    std::vector<std::uint32_t> cur_start(num_states, 0U);
    std::vector<std::uint32_t> cur_active;
    cur_active.reserve(max_beam + 64U);

    std::vector<float> next_score(num_states, kNegInf);
    std::vector<std::uint32_t> next_start(num_states, 0U);
    std::vector<std::uint32_t> next_active;
    next_active.reserve(max_beam + 64U);

    auto relax_cur = [&](std::uint32_t sid, float sc, std::uint32_t start_f) {
      if (cur_score[sid] <= kNegInf * 0.5F) {
        cur_active.push_back(sid);
        cur_score[sid] = sc;
        cur_start[sid] = start_f;
      } else if (sc > cur_score[sid]) {
        cur_score[sid] = sc;
        cur_start[sid] = start_f;
      }
    };

    auto relax_next = [&](std::uint32_t sid, float sc, std::uint32_t start_f) {
      if (next_score[sid] <= kNegInf * 0.5F) {
        next_active.push_back(sid);
        next_score[sid] = sc;
        next_start[sid] = start_f;
      } else if (sc > next_score[sid]) {
        next_score[sid] = sc;
        next_start[sid] = start_f;
      }
    };

    for (std::size_t t = 0U; t < T; ++t) {
      // 1. Transitions out of word-boundary at frame t: silence skip & word starts
      if (best_at_end[t].score > kNegInf * 0.5F) {
        const float wb_sc = best_at_end[t].score;
        const float sil_step = wb_sc + emit_at(t, PhonemeInventory::kSilenceId, 1U) - 0.5F;
        if (sil_step > best_at_end[t + 1U].score) {
          best_at_end[t + 1U].score = sil_step;
          best_at_end[t + 1U].prev_end_frame = static_cast<std::ptrdiff_t>(t);
          best_at_end[t + 1U].word_idx = std::numeric_limits<std::size_t>::max();
        }
        const auto t_u32 = static_cast<std::uint32_t>(t);
        for (const auto& [cpid, cnode] : trie_[0].children) {
          relax_cur(cnode * static_cast<std::uint32_t>(PhonemeHmm::kStates),
                    wb_sc + emit_at(t, cpid, 0U), t_u32);
        }
      }

      // 2. Check terminal word exits at frame t into best_at_end[t + 1]
      for (const std::uint32_t sid : cur_active) {
        const std::uint32_t u = sid / static_cast<std::uint32_t>(PhonemeHmm::kStates);
        const std::uint32_t st = sid % static_cast<std::uint32_t>(PhonemeHmm::kStates);
        if (st == PhonemeHmm::kStates - 1U && trie_[u].terminal_word_idx >= 0) {
          const auto w_idx = static_cast<std::size_t>(trie_[u].terminal_word_idx);
          const float finish =
              cur_score[sid] + cfg.word_insertion_penalty + lexicon_[w_idx].lm_log_prior;
          if (finish > best_at_end[t + 1U].score) {
            best_at_end[t + 1U].score = finish;
            best_at_end[t + 1U].prev_end_frame = static_cast<std::ptrdiff_t>(cur_start[sid]);
            best_at_end[t + 1U].word_idx = w_idx;
          }
        }
      }

      // 3. Beam-prune active trie states & expand to frame t + 1
      if (t + 1U < T) {
        if (cur_active.size() > max_beam) {
          std::nth_element(cur_active.begin(),
                           cur_active.begin() + static_cast<std::ptrdiff_t>(max_beam),
                           cur_active.end(),
                           [&](std::uint32_t a, std::uint32_t b) {
                             return cur_score[a] > cur_score[b];
                           });
          for (std::size_t i = max_beam; i < cur_active.size(); ++i) {
            cur_score[cur_active[i]] = kNegInf;
          }
          cur_active.resize(max_beam);
        }

        for (const std::uint32_t sid : cur_active) {
          const float sc = cur_score[sid];
          const std::uint32_t start_f = cur_start[sid];
          cur_score[sid] = kNegInf;

          // Respect bounded single-word frame limit (120 frames)
          if (t + 1U - start_f >= 120U) {
            continue;
          }

          const std::uint32_t u = sid / static_cast<std::uint32_t>(PhonemeHmm::kStates);
          const std::uint32_t st = sid % static_cast<std::uint32_t>(PhonemeHmm::kStates);
          const std::uint16_t pid = trie_[u].phoneme_id;
          const auto& hmm = model_.GetHmm(pid);

          // Self-loop on (u, st)
          relax_next(sid, sc + hmm.log_self_loop[st] + emit_at(t + 1U, pid, st), start_f);

          if (st + 1U < PhonemeHmm::kStates) {
            // Advance within phoneme (st -> st + 1)
            relax_next(sid + 1U, sc + hmm.log_advance[st] + emit_at(t + 1U, pid, st + 1U),
                       start_f);
          } else {
            // Exit phoneme into trie children (u -> child, st = 0)
            const float exit_sc = sc + hmm.log_advance[PhonemeHmm::kStates - 1U];
            for (const auto& [cpid, cnode] : trie_[u].children) {
              relax_next(cnode * static_cast<std::uint32_t>(PhonemeHmm::kStates),
                         exit_sc + emit_at(t + 1U, cpid, 0U), start_f);
            }
          }
        }
        cur_active.clear();
        cur_score.swap(next_score);
        cur_start.swap(next_start);
        cur_active.swap(next_active);
      } else {
        for (const std::uint32_t sid : cur_active) {
          cur_score[sid] = kNegInf;
        }
        cur_active.clear();
      }
    }

    // Backtrack decoded word path from T
    if (best_at_end[T].score > kNegInf * 0.5F) {
      std::vector<WordHypothesis> words;
      std::vector<std::uint16_t> full_ph_seq;
      std::ptrdiff_t cur = static_cast<std::ptrdiff_t>(T);
      std::vector<std::tuple<std::size_t, std::size_t, std::size_t>> rev_words;
      while (cur > 0 && best_at_end[static_cast<std::size_t>(cur)].prev_end_frame >= 0) {
        const auto& wb = best_at_end[static_cast<std::size_t>(cur)];
        if (wb.word_idx < lexicon_.size()) {
          rev_words.emplace_back(
              wb.word_idx, static_cast<std::size_t>(wb.prev_end_frame), static_cast<std::size_t>(cur - 1));
        }
        cur = wb.prev_end_frame;
      }
      std::reverse(rev_words.begin(), rev_words.end());

      std::unordered_map<int, int> lang_votes;
      for (const auto& [w_idx, sf, ef] : rev_words) {
        const auto& entry = lexicon_[w_idx];
        if (!res.transcript.empty()) res.transcript.push_back(' ');
        res.transcript += entry.word;
        words.push_back(WordHypothesis{
            .word = entry.word,
            .language = entry.language,
            .start_frame = static_cast<std::uint32_t>(sf),
            .end_frame = static_cast<std::uint32_t>(ef),
            .score = best_at_end[T].score / static_cast<float>(T),
        });
        lang_votes[static_cast<int>(entry.language)] += 1;
        full_ph_seq.insert(full_ph_seq.end(), entry.phonemes.begin(), entry.phonemes.end());
      }

      if (!words.empty()) {
        res.word_hypotheses = std::move(words);
        res.phoneme_alignments = ForcedAlign(mfccs, full_ph_seq);
        const float avg_ll = best_at_end[T].score / static_cast<float>(T);
        // Sigmoid confidence mapping centered around typical MFCC log-likelihood range
        res.confidence = std::clamp(1.0F / (1.0F + std::exp(-0.08F * (avg_ll + 24.0F))), 0.15F, 0.98F);

        int best_lang = static_cast<int>(language::LanguageCode::English);
        int best_cnt = -1;
        const bool has_en = lang_votes.count(static_cast<int>(language::LanguageCode::English)) > 0U;
        const bool has_hi_or_hg =
            lang_votes.count(static_cast<int>(language::LanguageCode::Hindi)) > 0U ||
            lang_votes.count(static_cast<int>(language::LanguageCode::Hinglish)) > 0U;
        if (has_en && has_hi_or_hg) {
          res.detected_language = language::LanguageCode::Hinglish;
        } else {
          for (const auto& [lg, cnt] : lang_votes) {
            if (cnt > best_cnt) {
              best_cnt = cnt;
              best_lang = lg;
            }
          }
          res.detected_language = static_cast<language::LanguageCode>(best_lang);
        }
        res.language_tag = language::LanguageEngine::LanguageTag(res.detected_language);
        return res;
      }
    }
  }

  // Fallback: open phoneme-loop decoding for unknown / OOV words
  float ph_score = 0.0F;
  res.phoneme_alignments = DecodePhonemeLoop(mfccs, &ph_score);
  res.used_unknown_word_fallback = true;
  for (const auto& pa : res.phoneme_alignments) {
    if (!res.transcript.empty()) res.transcript.push_back('-');
    res.transcript += pa.symbol;
  }
  const float avg_ll = ph_score / static_cast<float>(std::max<std::size_t>(T, 1U));
  res.confidence = std::clamp(1.0F / (1.0F + std::exp(-0.08F * (avg_ll + 28.0F))), 0.12F, 0.72F);
  res.detected_language = language::LanguageCode::Unknown;
  res.language_tag = "unknown";
  return res;
}

}  // namespace friday::stt
