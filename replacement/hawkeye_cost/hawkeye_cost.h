#ifndef REPLACEMENT_HAWKEYE_COST_H
#define REPLACEMENT_HAWKEYE_COST_H

#include <array>
#include <fstream>
#include <cstdint>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "cache.h"
#include "../hawkeye/hawkeye_params.h"
#include "../hawkeye/hawkeye_predictor.h"
#include "cost_predictor.h"
#include "modules.h"
#include "../hawkeye/optgen.h"
#include "hawkeye_cost_params.h"

struct hawkeye_cost : public champsim::modules::replacement {
  static constexpr uint32_t maxRRPV = hawkeye_params::MAX_RRPV;
  static constexpr uint64_t TIMER_SIZE = hawkeye_params::TIMER_SIZE;
  static constexpr unsigned short MAX_SHCT = hawkeye_params::MAX_SHCT;
  static constexpr unsigned int SAMPLER_WAYS = hawkeye_params::SAMPLER_WAYS;

  long NUM_SET;
  long NUM_WAY;
  unsigned int num_cores;
  unsigned int sample_bits;
  unsigned int sampler_sets;

  std::vector<std::vector<uint32_t>> rrpv;
  std::vector<uint64_t> perset_mytimer;
  std::vector<std::vector<uint64_t>> signatures;
  std::vector<std::vector<bool>> prefetched;

  std::unique_ptr<COST_PC_PREDICTOR> demand_predictor;
  std::unique_ptr<COST_PC_PREDICTOR> prefetch_predictor;

  std::vector<OPTgen> perset_optgen;
  std::vector<std::map<uint64_t, ADDR_INFO>> addr_history;

  // Per set: way that find_victim chose as a friendly (detrain) victim, -1 if none. The detrain itself happens in
  // replacement_cache_fill, because a fill can fail after find_victim and be retried (fix H2).
  std::vector<long> pending_detrain;

  // Cost-aware victim rule (see hawkeye_cost_params.h). Cost is read only when evicting in a non-sampled set whose
  // lines are all friendly; training, prediction, insertion, aging and detraining are Hawkeye's, unchanged.
  enum class cost_mode { measured, random, inverted };
  double lambda_q;
  double l_iso;
  uint32_t cost_default;
  cost_mode mode;
  std::mt19937_64 rng;

  std::vector<std::vector<uint8_t>> cost_q; // quantized cost of the miss that brought each line in (0..7)
  std::vector<std::vector<bool>> cost_known; // false: cost_q is cost_default (warmup, writeback or prefetch fill)

  // Per set: victim chosen by the cost rule and the victim plain Hawkeye would have chosen, -1 if the rule was not
  // used. Statistics are taken in replacement_cache_fill, once per real eviction (a fill can be retried).
  std::vector<long> pending_cost_victim;
  std::vector<long> pending_plain_victim;

  // Instruction fetches (CACHE::last_access_is_ifetch). normal: Hawkeye as is. friendly: a demand fill or hit of an
  // instruction fetch is inserted/promoted as cache-friendly whatever the predictor says; training is unchanged.
  enum class ifetch_mode { normal, friendly };
  ifetch_mode ifetch;

  // CAH_DUMP=<file>: measured-region LLC demand stream for offline analysis (statistics only). One text line per
  // demand tag check "A <block> <pc> <hit> <ifetch>" and per demand fill with a measured cost "F <block> <pc> <cycles> <ifetch>"
  std::unique_ptr<std::ofstream> dump;

  // Per-PC cost table (see hawkeye_cost_params.h); a negative entry has no measured miss yet (tier medium)
  std::vector<double> pc_cost;
  double cheap_frac;
  double exp_frac;
  std::size_t pc_cost_index(uint64_t pc) const;
  uint8_t pc_tier(uint64_t pc) const;      // tier used by the design: measured, or the random / inverted control
  uint8_t measured_tier(uint64_t pc) const; // tier from the cost table
  uint64_t rng_seed;
  void pc_cost_update(uint64_t pc, uint32_t cycles);
  std::array<uint64_t, 4> tier_data_accesses{};

  // Cost-aware training and insertion (all off by default, see hawkeye_cost_params.h)
  unsigned int shct_bits;
  std::array<unsigned short, 3> train_step{}; // scaled OPT-hit increment per PC tier
  uint32_t cheap_rrpv;
  uint32_t exp_rrpv;
  unsigned short exp_margin; // scaled
  std::array<uint64_t, 2> ins_cheap_exp{}; // fills inserted at cheap_rrpv / exp_rrpv because of the tier rule

  // Non-cost baseline and training side-effect switches (see hawkeye_cost_params.h)
  bool cheap_select_random;
  bool tier_sampled;
  bool detrain_weighted;
  bool tier_ifetch;
  uint32_t ifetch_rrpv;
  bool evict_all;

  // Set dueling between Hawkeye's victim rule (leader A) and the CAH_EVICT_ALL cost rule (leader B), see params
  bool duel;
  long duel_modulus = 0;  // leader A: set % modulus == 1, leader B: == 2 (sampled sets excluded)
  long psel = 0;
  long psel_max = 0;
  std::array<uint64_t, 2> duel_leader_misses{}; // measured-cost misses in A / B leader sets
  std::array<uint64_t, 2> duel_leader_cost{};   // their summed cost (cycles)
  std::array<uint64_t, 2> duel_follower_victims{}; // follower evictions decided with rule A / B
  int leader_kind(long set) const;              // 0 follower, 1 leader A (Hawkeye), 2 leader B (cost)
  bool use_cost_eviction(long set);
  uint64_t friendly_data_fills = 0; // friendly demand data fills (all phases), the share base of the random baseline
  uint64_t friendly_data_cheap = 0; // ... of which the cost tiers mark cheap
  uint64_t friendly_data_random = 0; // ... demoted by the random baseline
  double random_threshold = 0.0;     // random baseline: a PC is demoted when its hash value is below this
  bool cheap_for_insertion(uint64_t pc, uint8_t tier);
 // PC tier at demand data tag checks: cheap, medium, expensive, no cost yet

  // Statistics cover the measured region only: they are cleared the first time the cache is out of warmup
  bool measuring = false;

  // Check counters (statistics only; they never affect a decision)
  uint64_t chk_miss_tagcheck_calls = 0; // update_replacement_state called at tag check for a miss (ignored since fix H1)
  uint64_t chk_find_victim_calls = 0;   // find_victim calls (a retried fill calls it again)
  uint64_t chk_detrain_decisions = 0;  // find_victim chose a friendly victim in a sampled set (repeats on retried fills)
  uint64_t chk_detrains = 0;            // predictor decrements actually made (once per real eviction since fix H2)
  uint64_t chk_fills = 0;               // replacement_cache_fill calls
  uint64_t chk_evicting_fills = 0;      // fills that replaced a valid line
  uint64_t chk_sampled_evicting_fills = 0;

  // Cost-rule statistics
  uint64_t cst_fills_measured = 0;                                   // fills that stored a measured cost
  uint64_t cst_fills_default = 0;                                    // fills that stored cost_default (no valid cost)
  std::array<uint64_t, hawkeye_cost_params::COST_LEVELS> cst_fill_hist{}; // stored cost levels of measured fills
  uint64_t cst_decisions = 0;      // evictions decided by the cost rule (non-sampled set, all lines friendly)
  uint64_t cst_changed = 0;        // ... where the victim differs from plain Hawkeye's
  uint64_t cst_victim_cost_sum = 0; // cost level of the evicted line
  uint64_t cst_plain_cost_sum = 0;  // cost level of the line plain Hawkeye would have evicted
  uint64_t cst_victim_default = 0;  // evicted line had no measured cost
  std::array<uint64_t, hawkeye_params::MAX_RRPV> cst_rrpv_drop{}; // RRPV of plain victim - RRPV of actual victim

  // Per access class, index 0 data, 1 instruction fetch (statistics only): demand (non-write, non-prefetch) tag-check
  // hits and misses, and the predictor's own answer at fill (before any CAH_IFETCH override)
  std::array<uint64_t, 2> cls_hits{};
  std::array<uint64_t, 2> cls_misses{};
  std::array<uint64_t, 2> cls_fills_friendly{};
  std::array<uint64_t, 2> cls_fills_averse{};

  explicit hawkeye_cost(CACHE* cache);

  bool is_sampled_set(long set) const;
  uint8_t quantize(uint32_t cycles) const;
  uint8_t cost_of_this_fill(bool& known);
  void replace_addr_history_element(unsigned int sampler_set);
  void update_addr_history_lru(unsigned int sampler_set, unsigned int curr_lru);
  void start_measuring_if_warmup_ended();
  void hawkeye_update(uint32_t triggering_cpu, long set, long way, champsim::address full_addr, champsim::address ip, access_type type, bool hit);

  long find_victim(uint32_t triggering_cpu, uint64_t instr_id, long set, const champsim::cache_block* current_set, champsim::address ip,
                   champsim::address full_addr, access_type type);
  void replacement_cache_fill(uint32_t triggering_cpu, long set, long way, champsim::address full_addr, champsim::address ip, champsim::address victim_addr,
                              access_type type);
  void update_replacement_state(uint32_t triggering_cpu, long set, long way, champsim::address full_addr, champsim::address ip, champsim::address victim_addr,
                                access_type type, uint8_t hit);
  void replacement_final_stats();
};

#endif
