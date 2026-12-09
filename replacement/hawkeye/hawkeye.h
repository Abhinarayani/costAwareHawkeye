#ifndef REPLACEMENT_HAWKEYE_H
#define REPLACEMENT_HAWKEYE_H

#include <cstdint>
#include <map>
#include <memory>
#include <vector>

#include "cache.h"
#include "hawkeye_predictor.h"
#include "modules.h"
#include "optgen.h"

struct hawkeye : public champsim::modules::replacement {
  static constexpr uint32_t maxRRPV = 7;
  static constexpr uint64_t TIMER_SIZE = 1024;
  static constexpr unsigned short MAX_SHCT = 31;
  static constexpr unsigned int SAMPLER_WAYS = 8;

  long NUM_SET;
  long NUM_WAY;
  unsigned int num_cores;
  unsigned int sample_bits;
  unsigned int sampler_sets;

  std::vector<std::vector<uint32_t>> rrpv;
  std::vector<uint64_t> perset_mytimer;
  std::vector<std::vector<uint64_t>> signatures;
  std::vector<std::vector<bool>> prefetched;

  std::unique_ptr<HAWKEYE_PC_PREDICTOR> demand_predictor;
  std::unique_ptr<HAWKEYE_PC_PREDICTOR> prefetch_predictor;

  std::vector<OPTgen> perset_optgen;
  std::vector<std::map<uint64_t, ADDR_INFO>> addr_history;

  // Check counters (statistics only; they never affect a decision)
  uint64_t chk_miss_tagcheck_calls = 0; // update_replacement_state called at tag check for a miss (ignored since fix H1)
  uint64_t chk_find_victim_calls = 0;   // find_victim calls (a retried fill calls it again)
  uint64_t chk_detrains = 0;            // predictor decrements made in find_victim
  uint64_t chk_fills = 0;               // replacement_cache_fill calls
  uint64_t chk_evicting_fills = 0;      // fills that replaced a valid line
  uint64_t chk_sampled_evicting_fills = 0;

  explicit hawkeye(CACHE* cache);

  bool is_sampled_set(long set) const;
  void replace_addr_history_element(unsigned int sampler_set);
  void update_addr_history_lru(unsigned int sampler_set, unsigned int curr_lru);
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
