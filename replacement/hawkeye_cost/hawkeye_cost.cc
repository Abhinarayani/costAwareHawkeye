#include "hawkeye_cost.h"

#include <cassert>
#include <cmath>
#include <iostream>

#include "champsim.h"

namespace
{
uint64_t bitmask_u64(unsigned int l) { return (l == 64) ? ~0ULL : ((1ULL << l) - 1ULL); }
uint64_t bits_u64(uint64_t x, unsigned int i, unsigned int l) { return (x >> i) & bitmask_u64(l); }
} // namespace

hawkeye_cost::hawkeye_cost(CACHE* cache)
    : replacement(cache), NUM_SET(cache->NUM_SET), NUM_WAY(cache->NUM_WAY), num_cores(NUM_CPUS),
      sample_bits((NUM_CPUS > 1) ? hawkeye_params::SAMPLE_BITS_MULTICORE : hawkeye_params::SAMPLE_BITS_1CORE),
      sampler_sets((hawkeye_params::SAMPLER_ENTRIES_PER_CORE * NUM_CPUS) / SAMPLER_WAYS),
      rrpv(static_cast<std::size_t>(NUM_SET), std::vector<uint32_t>(static_cast<std::size_t>(NUM_WAY), maxRRPV)),
      perset_mytimer(static_cast<std::size_t>(NUM_SET), 0),
      signatures(static_cast<std::size_t>(NUM_SET), std::vector<uint64_t>(static_cast<std::size_t>(NUM_WAY), 0)),
      prefetched(static_cast<std::size_t>(NUM_SET), std::vector<bool>(static_cast<std::size_t>(NUM_WAY), false)),
      perset_optgen(static_cast<std::size_t>(NUM_SET)), addr_history(sampler_sets), pending_detrain(static_cast<std::size_t>(NUM_SET), -1)
{
  uint64_t shct_size = (num_cores > 1) ? (1ULL << hawkeye_params::SHCT_BITS_MULTICORE) : (1ULL << hawkeye_params::SHCT_BITS_1CORE);
  demand_predictor = std::make_unique<HAWKEYE_PC_PREDICTOR>(shct_size, MAX_SHCT);
  prefetch_predictor = std::make_unique<HAWKEYE_PC_PREDICTOR>(shct_size, MAX_SHCT);

  for (long i = 0; i < NUM_SET; i++) {
    perset_optgen.at(static_cast<std::size_t>(i)).init(static_cast<uint64_t>(NUM_WAY) - hawkeye_params::OPTGEN_CAPACITY_REDUCTION);
  }

  std::cout << "Initialize Hawkeye state (sets=" << NUM_SET << ", ways=" << NUM_WAY << ", cores=" << num_cores << ")" << std::endl;
}

bool hawkeye_cost::is_sampled_set(long set) const
{
  unsigned int log2_sets = static_cast<unsigned int>(std::log2(NUM_SET));
  if (log2_sets < sample_bits)
    return true;
  return bits_u64(static_cast<uint64_t>(set), 0, sample_bits) == bits_u64(static_cast<uint64_t>(set), log2_sets - sample_bits, sample_bits);
}

void hawkeye_cost::replace_addr_history_element(unsigned int sampler_set)
{
  uint64_t lru_addr = 0;
  for (auto it = addr_history.at(sampler_set).begin(); it != addr_history.at(sampler_set).end(); ++it) {
    if (it->second.lru == (SAMPLER_WAYS - 1)) {
      lru_addr = it->first;
      break;
    }
  }
  addr_history.at(sampler_set).erase(lru_addr);
}

void hawkeye_cost::update_addr_history_lru(unsigned int sampler_set, unsigned int curr_lru)
{
  for (auto it = addr_history.at(sampler_set).begin(); it != addr_history.at(sampler_set).end(); ++it) {
    if (it->second.lru < curr_lru) {
      it->second.lru++;
      assert(it->second.lru < SAMPLER_WAYS);
    }
  }
}

// ChampSim gives replacement modules no end-of-warmup hook, so the first call after warmup clears the statistics.
// Only counters are touched: OPTgen occupancy, sampler, predictor and RRPV state carry over unchanged (fix H3).
void hawkeye_cost::start_measuring_if_warmup_ended()
{
  if (measuring || intern_->warmup)
    return;
  measuring = true;
  for (auto& optgen : perset_optgen)
    optgen.reset_stats();
  chk_miss_tagcheck_calls = 0;
  chk_find_victim_calls = 0;
  chk_detrain_decisions = 0;
  chk_detrains = 0;
  chk_fills = 0;
  chk_evicting_fills = 0;
  chk_sampled_evicting_fills = 0;
}

long hawkeye_cost::find_victim(uint32_t triggering_cpu, uint64_t instr_id, long set, const champsim::cache_block* current_set, champsim::address ip,
                          champsim::address full_addr, access_type type)
{
  (void)triggering_cpu;
  (void)instr_id;
  (void)current_set;
  (void)ip;
  (void)full_addr;
  (void)type;

  start_measuring_if_warmup_ended();
  auto s = static_cast<std::size_t>(set);
  ++chk_find_victim_calls;
  pending_detrain.at(s) = -1;

  // Look for a maxRRPV (cache-averse) line
  for (long i = 0; i < NUM_WAY; i++) {
    if (rrpv.at(s).at(static_cast<std::size_t>(i)) == maxRRPV)
      return i;
  }

  // Evict the oldest cache-friendly line
  uint32_t max_rrip = 0;
  long lru_victim = -1;
  for (long i = 0; i < NUM_WAY; i++) {
    if (rrpv.at(s).at(static_cast<std::size_t>(i)) >= max_rrip) {
      max_rrip = rrpv.at(s).at(static_cast<std::size_t>(i));
      lru_victim = i;
    }
  }

  assert(lru_victim != -1);

  // The predictor is trained negatively on friendly evictions in sampled sets; record it here, apply it at fill
  if (is_sampled_set(set)) {
    ++chk_detrain_decisions;
    pending_detrain.at(s) = lru_victim;
  }

  return lru_victim;
}

// ChampSim calls this on every tag check. For a miss it passes way == NUM_WAY (no line yet), because this module also
// defines replacement_cache_fill. The CRC2 Hawkeye expects to be called only on hits and fills, so a miss is ignored
// here and handled once, at fill time, through replacement_cache_fill (fix H1).
void hawkeye_cost::update_replacement_state(uint32_t triggering_cpu, long set, long way, champsim::address full_addr, champsim::address ip,
                                       champsim::address victim_addr, access_type type, uint8_t hit)
{
  (void)victim_addr;
  start_measuring_if_warmup_ended();

  if (!hit) {
    ++chk_miss_tagcheck_calls;
    return;
  }
  hawkeye_update(triggering_cpu, set, way, full_addr, ip, type, true);
}

// Hawkeye's per-access work (the CRC2 UpdateReplacementState): training in sampled sets, prediction, RRPV and aging.
// Called once per hit and once per fill.
void hawkeye_cost::hawkeye_update(uint32_t triggering_cpu, long set, long way, champsim::address full_addr, champsim::address ip, access_type type,
                             bool hit)
{
  (void)triggering_cpu;
  assert(set >= 0 && set < NUM_SET);
  assert(way >= 0 && way < NUM_WAY);

  auto s = static_cast<std::size_t>(set);
  auto w = static_cast<std::size_t>(way);

  uint64_t paddr = (full_addr.to<uint64_t>() >> 6) << 6;
  uint64_t PC = ip.to<uint64_t>();

  if (type == access_type::PREFETCH) {
    if (!hit)
      prefetched.at(s).at(w) = true;
  } else {
    prefetched.at(s).at(w) = false;
  }

  // Ignore writebacks
  if (type == access_type::WRITE)
    return;

  if (is_sampled_set(set)) {
    uint64_t curr_quanta = perset_mytimer.at(s) % OPTGEN_VECTOR_SIZE;

    uint32_t sampler_set = static_cast<uint32_t>((paddr >> 6) % sampler_sets);
    uint64_t sampler_tag = hawkeye_crc(paddr >> 12) % 256;
    assert(sampler_set < sampler_sets);

    if ((addr_history.at(sampler_set).find(sampler_tag) != addr_history.at(sampler_set).end()) && (type != access_type::PREFETCH)) {
      unsigned int curr_timer = static_cast<unsigned int>(perset_mytimer.at(s));
      if (curr_timer < addr_history.at(sampler_set)[sampler_tag].last_quanta)
        curr_timer += TIMER_SIZE;
      bool wrap = ((curr_timer - addr_history.at(sampler_set)[sampler_tag].last_quanta) > OPTGEN_VECTOR_SIZE);
      uint64_t last_quanta = addr_history.at(sampler_set)[sampler_tag].last_quanta % OPTGEN_VECTOR_SIZE;

      if (!wrap && perset_optgen.at(s).should_cache(curr_quanta, last_quanta)) {
        if (addr_history.at(sampler_set)[sampler_tag].prefetched)
          prefetch_predictor->increment(addr_history.at(sampler_set)[sampler_tag].PC);
        else
          demand_predictor->increment(addr_history.at(sampler_set)[sampler_tag].PC);
      } else {
        if (addr_history.at(sampler_set)[sampler_tag].prefetched)
          prefetch_predictor->decrement(addr_history.at(sampler_set)[sampler_tag].PC);
        else
          demand_predictor->decrement(addr_history.at(sampler_set)[sampler_tag].PC);
      }

      perset_optgen.at(s).add_access(curr_quanta);
      update_addr_history_lru(sampler_set, addr_history.at(sampler_set)[sampler_tag].lru);
      addr_history.at(sampler_set)[sampler_tag].prefetched = false;
    } else if (addr_history.at(sampler_set).find(sampler_tag) == addr_history.at(sampler_set).end()) {
      if (addr_history.at(sampler_set).size() == SAMPLER_WAYS)
        replace_addr_history_element(sampler_set);

      assert(addr_history.at(sampler_set).size() < SAMPLER_WAYS);
      addr_history.at(sampler_set)[sampler_tag].init(static_cast<unsigned int>(curr_quanta));

      if (type == access_type::PREFETCH) {
        addr_history.at(sampler_set)[sampler_tag].mark_prefetch();
        perset_optgen.at(s).add_prefetch(curr_quanta);
      } else {
        perset_optgen.at(s).add_access(curr_quanta);
      }
      update_addr_history_lru(sampler_set, SAMPLER_WAYS - 1);
    } else {
      assert(addr_history.at(sampler_set).find(sampler_tag) != addr_history.at(sampler_set).end());
      uint64_t last_quanta = addr_history.at(sampler_set)[sampler_tag].last_quanta % OPTGEN_VECTOR_SIZE;
      if (perset_mytimer.at(s) - addr_history.at(sampler_set)[sampler_tag].last_quanta < 5 * num_cores) {
        if (perset_optgen.at(s).should_cache(curr_quanta, last_quanta)) {
          if (addr_history.at(sampler_set)[sampler_tag].prefetched)
            prefetch_predictor->increment(addr_history.at(sampler_set)[sampler_tag].PC);
          else
            demand_predictor->increment(addr_history.at(sampler_set)[sampler_tag].PC);
        }
      }

      addr_history.at(sampler_set)[sampler_tag].mark_prefetch();
      perset_optgen.at(s).add_prefetch(curr_quanta);
      update_addr_history_lru(sampler_set, addr_history.at(sampler_set)[sampler_tag].lru);
    }

    bool new_prediction = (type == access_type::PREFETCH) ? prefetch_predictor->get_prediction(PC) : demand_predictor->get_prediction(PC);
    addr_history.at(sampler_set)[sampler_tag].update(static_cast<unsigned int>(perset_mytimer.at(s)), PC, new_prediction);
    addr_history.at(sampler_set)[sampler_tag].lru = 0;
    perset_mytimer.at(s) = (perset_mytimer.at(s) + 1) % TIMER_SIZE;
  }

  bool new_prediction = (type == access_type::PREFETCH) ? prefetch_predictor->get_prediction(PC) : demand_predictor->get_prediction(PC);
  signatures.at(s).at(w) = PC;

  if (!new_prediction) {
    rrpv.at(s).at(w) = maxRRPV;
  } else {
    rrpv.at(s).at(w) = 0;
    if (!hit) {
      bool saturated = false;
      for (long i = 0; i < NUM_WAY; i++) {
        if (rrpv.at(s).at(static_cast<std::size_t>(i)) == maxRRPV - 1)
          saturated = true;
      }

      for (long i = 0; i < NUM_WAY; i++) {
        if (!saturated && rrpv.at(s).at(static_cast<std::size_t>(i)) < maxRRPV - 1)
          rrpv.at(s).at(static_cast<std::size_t>(i))++;
      }
    }
    rrpv.at(s).at(w) = 0;
  }
}

void hawkeye_cost::replacement_final_stats()
{
  uint64_t hits = 0;
  uint64_t accesses = 0;
  for (long i = 0; i < NUM_SET; i++) {
    accesses += perset_optgen.at(static_cast<std::size_t>(i)).access;
    hits += perset_optgen.at(static_cast<std::size_t>(i)).get_num_opt_hits();
  }

  std::cout << "Hawkeye statistics below cover the measured region only (cleared at end of warmup: " << (measuring ? "yes" : "no") << ")" << std::endl;
  std::cout << "OPTgen accesses: " << accesses << std::endl;
  std::cout << "OPTgen hits: " << hits << std::endl;
  if (accesses > 0)
    std::cout << "OPTgen hit rate: " << 100.0 * static_cast<double>(hits) / static_cast<double>(accesses) << "%" << std::endl;

  long sampled_sets = 0;
  for (long i = 0; i < NUM_SET; i++)
    sampled_sets += is_sampled_set(i) ? 1 : 0;
  std::cout << "Hawkeye check: sampled_sets " << sampled_sets << std::endl;
  std::cout << "Hawkeye check: miss_tagcheck_calls " << chk_miss_tagcheck_calls << std::endl;
  std::cout << "Hawkeye check: find_victim_calls " << chk_find_victim_calls << std::endl;
  std::cout << "Hawkeye check: detrain_decisions " << chk_detrain_decisions << std::endl;
  std::cout << "Hawkeye check: detrains " << chk_detrains << std::endl;
  std::cout << "Hawkeye check: fills " << chk_fills << std::endl;
  std::cout << "Hawkeye check: evicting_fills " << chk_evicting_fills << std::endl;
  std::cout << "Hawkeye check: sampled_evicting_fills " << chk_sampled_evicting_fills << std::endl;
  std::cout << std::endl;
}

void hawkeye_cost::replacement_cache_fill(uint32_t triggering_cpu, long set, long way, champsim::address full_addr, champsim::address ip,
                                     champsim::address victim_addr, access_type type)
{
  start_measuring_if_warmup_ended();
  ++chk_fills;
  if (victim_addr != champsim::address{}) {
    ++chk_evicting_fills;
    if (is_sampled_set(set))
      ++chk_sampled_evicting_fills;
  }

  // Detrain once for the friendly line really being replaced; signatures/prefetched still describe it here
  auto s = static_cast<std::size_t>(set);
  if (pending_detrain.at(s) == way) {
    auto v = static_cast<std::size_t>(way);
    ++chk_detrains;
    if (prefetched.at(s).at(v))
      prefetch_predictor->decrement(signatures.at(s).at(v));
    else
      demand_predictor->decrement(signatures.at(s).at(v));
  }
  pending_detrain.at(s) = -1;

  hawkeye_update(triggering_cpu, set, way, full_addr, ip, type, false);
}
