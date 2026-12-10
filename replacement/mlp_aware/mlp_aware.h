#ifndef REPLACEMENT_MLP_AWARE_H
#define REPLACEMENT_MLP_AWARE_H

// MLP-aware cache replacement: Qureshi, Lynch, Mutlu, Patt, "A Case for MLP-Aware Cache Replacement", ISCA 2006.
//
// The per-miss MLP-based cost (Algorithm 1) is computed in CACHE::update_mlp_cost() and stored in cache_block::mlp_cost.
// This module implements three policies, selected at run time with environment variables:
//   MLP_POLICY   = lru | lin | sbar   (default sbar)
//   MLP_LAMBDA   = lambda in Victim = argmin{R(i) + lambda * cost_q(i)}   (default 4)
//   MLP_BUCKET   = cycles per cost_q step (paper: 60 for a 444-cycle isolated miss)   (default 60)
//   MLP_LEADERS  = number of SBAR leader sets   (default 32)
//   MLP_SCTR_BITS = width of the SBAR saturating counter   (default 6)

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "cache.h"
#include "modules.h"

class mlp_aware : public champsim::modules::replacement
{
  enum class policy_kind { LRU, LIN, SBAR };

  struct atd_entry {
    bool valid = false;
    uint64_t tag = 0;
    uint64_t last_used = 0;
  };

  long NUM_SET;
  long NUM_WAY;

  policy_kind policy = policy_kind::SBAR;
  long lambda = 4;
  uint32_t bucket = 60;
  long num_leaders = 32;
  long sctr_max = 63;
  long sctr = 32;

  // Main tag directory recency (larger timestamp = more recently used)
  std::vector<uint64_t> last_used;
  uint64_t stamp = 0;

  // SBAR: leader index per set (-1 for follower sets), and ATD-LRU for the leader sets only
  std::vector<long> leader_index;
  std::vector<atd_entry> atd;
  uint64_t atd_stamp = 0;

  // Leader-set demand misses waiting for their fill; value is true if ATD-LRU hit (SCTR decrement pending until the cost is known)
  std::unordered_map<uint64_t, bool> outstanding_leader_miss;

  // Statistics (region of interest only)
  std::array<uint64_t, 8> costq_hist{};
  std::vector<uint64_t> cost_hist; // 20-cycle bins
  uint64_t demand_fills = 0;
  double cost_sum = 0;
  uint64_t victims_lin = 0, victims_lru = 0;
  uint64_t sctr_incs = 0, sctr_decs = 0;
  uint64_t follower_decisions = 0, follower_lin_decisions = 0;

  // Table 1 (predictability of mlp-cost): |cost - previous cost| for successive misses to a block, sampled in the leader sets
  std::unordered_map<uint64_t, uint32_t> previous_cost;
  std::array<uint64_t, 3> delta_hist{}; // <60, 60-119, >=120 cycles
  uint64_t delta_count = 0;
  double delta_sum = 0;

  [[nodiscard]] uint32_t quantize(uint32_t cost) const;
  [[nodiscard]] bool use_lin(long set) const;
  long lin_victim(long set, const champsim::cache_block* current_set) const;
  long lru_victim(long set) const;
  bool atd_access(long leader, uint64_t tag);
  [[nodiscard]] bool atd_contains(long leader, uint64_t tag) const;

public:
  explicit mlp_aware(CACHE* cache);
  mlp_aware(CACHE* cache, long sets, long ways);

  long find_victim(uint32_t triggering_cpu, uint64_t instr_id, long set, const champsim::cache_block* current_set, champsim::address ip,
                   champsim::address full_addr, access_type type);
  void replacement_cache_fill(uint32_t triggering_cpu, long set, long way, champsim::address full_addr, champsim::address ip, champsim::address victim_addr,
                              access_type type);
  void update_replacement_state(uint32_t triggering_cpu, long set, long way, champsim::address full_addr, champsim::address ip,
                                champsim::address victim_addr, access_type type, uint8_t hit);
  void replacement_final_stats();
};

#endif
