#include "hawkeye_cost.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

#include "champsim.h"

namespace
{
uint64_t bitmask_u64(unsigned int l) { return (l == 64) ? ~0ULL : ((1ULL << l) - 1ULL); }
uint64_t bits_u64(uint64_t x, unsigned int i, unsigned int l) { return (x >> i) & bitmask_u64(l); }

std::string env_or(const char* name, const std::string& fallback)
{
  const char* v = std::getenv(name);
  return (v != nullptr && *v != '\0') ? std::string{v} : fallback;
}

hawkeye_cost::cost_mode parse_mode(const std::string& s)
{
  if (s == "measured")
    return hawkeye_cost::cost_mode::measured;
  if (s == "random")
    return hawkeye_cost::cost_mode::random;
  if (s == "inverted")
    return hawkeye_cost::cost_mode::inverted;
  throw std::invalid_argument("CAH_COST_MODE must be measured, random or inverted, not '" + s + "'");
}

hawkeye_cost::ifetch_mode parse_ifetch(const std::string& s)
{
  if (s == "normal")
    return hawkeye_cost::ifetch_mode::normal;
  if (s == "friendly")
    return hawkeye_cost::ifetch_mode::friendly;
  throw std::invalid_argument("CAH_IFETCH must be normal or friendly, not '" + s + "'");
}

bool parse_select(const std::string& s)
{
  if (s == "cost")
    return false;
  if (s == "random")
    return true;
  throw std::invalid_argument("CAH_CHEAP_SELECT must be cost or random, not '" + s + "'");
}

const char* mode_name(hawkeye_cost::cost_mode m)
{
  switch (m) {
  case hawkeye_cost::cost_mode::random:
    return "random";
  case hawkeye_cost::cost_mode::inverted:
    return "inverted";
  default:
    return "measured";
  }
}
} // namespace

hawkeye_cost::hawkeye_cost(CACHE* cache)
    : replacement(cache), NUM_SET(cache->NUM_SET), NUM_WAY(cache->NUM_WAY), num_cores(NUM_CPUS),
      sample_bits((NUM_CPUS > 1) ? hawkeye_params::SAMPLE_BITS_MULTICORE : hawkeye_params::SAMPLE_BITS_1CORE),
      sampler_sets((hawkeye_params::SAMPLER_ENTRIES_PER_CORE * NUM_CPUS) / SAMPLER_WAYS),
      rrpv(static_cast<std::size_t>(NUM_SET), std::vector<uint32_t>(static_cast<std::size_t>(NUM_WAY), maxRRPV)),
      perset_mytimer(static_cast<std::size_t>(NUM_SET), 0),
      signatures(static_cast<std::size_t>(NUM_SET), std::vector<uint64_t>(static_cast<std::size_t>(NUM_WAY), 0)),
      prefetched(static_cast<std::size_t>(NUM_SET), std::vector<bool>(static_cast<std::size_t>(NUM_WAY), false)),
      perset_optgen(static_cast<std::size_t>(NUM_SET)), addr_history(sampler_sets), pending_detrain(static_cast<std::size_t>(NUM_SET), -1),
      lambda_q(std::stod(env_or("CAH_LAMBDA_Q", std::to_string(hawkeye_cost_params::DEFAULT_LAMBDA_Q)))),
      l_iso(std::stod(env_or("CAH_L_ISO", std::to_string(hawkeye_cost_params::DEFAULT_L_ISO)))),
      cost_default(static_cast<uint32_t>(std::stoul(env_or("CAH_COST_DEFAULT", std::to_string(hawkeye_cost_params::DEFAULT_COST_DEFAULT))))),
      mode(parse_mode(env_or("CAH_COST_MODE", "measured"))), rng(std::stoull(env_or("CAH_SEED", std::to_string(hawkeye_cost_params::DEFAULT_SEED)))),
      cost_q(static_cast<std::size_t>(NUM_SET), std::vector<uint8_t>(static_cast<std::size_t>(NUM_WAY), static_cast<uint8_t>(cost_default))),
      cost_known(static_cast<std::size_t>(NUM_SET), std::vector<bool>(static_cast<std::size_t>(NUM_WAY), false)),
      pending_cost_victim(static_cast<std::size_t>(NUM_SET), -1), pending_plain_victim(static_cast<std::size_t>(NUM_SET), -1),
      ifetch(parse_ifetch(env_or("CAH_IFETCH", "normal"))),
      pc_cost(std::size_t{1} << hawkeye_cost_params::PC_COST_BITS, -1.0),
      cheap_frac(std::stod(env_or("CAH_CHEAP_FRAC", std::to_string(hawkeye_cost_params::DEFAULT_CHEAP_FRAC)))),
      exp_frac(std::stod(env_or("CAH_EXP_FRAC", std::to_string(hawkeye_cost_params::DEFAULT_EXP_FRAC)))),
      shct_bits(static_cast<unsigned int>(std::stoul(env_or("CAH_SHCT_BITS", std::to_string(hawkeye_params::SHCT_BITS_1CORE))))),
      cheap_rrpv(static_cast<uint32_t>(std::stoul(env_or("CAH_CHEAP_RRPV", "0")))),
      exp_rrpv(static_cast<uint32_t>(std::stoul(env_or("CAH_EXP_RRPV", std::to_string(maxRRPV))))),
      exp_margin(static_cast<unsigned short>(COST_PC_PREDICTOR::SCALE * std::stoul(env_or("CAH_EXP_MARGIN", "4")))),
      cheap_select_random(parse_select(env_or("CAH_CHEAP_SELECT", "cost"))), tier_sampled(env_or("CAH_TIER_SAMPLED", "1") != "0"),
      detrain_weighted(env_or("CAH_DETRAIN_W", "0") != "0"), tier_ifetch(env_or("CAH_TIER_IFETCH", "0") != "0"),
      ifetch_rrpv(static_cast<uint32_t>(std::stoul(env_or("CAH_IFETCH_RRPV", "0")))), evict_all(env_or("CAH_EVICT_ALL", "0") != "0"),
      duel(env_or("CAH_DUEL", "0") != "0")
{
  {
    long bits = std::stol(env_or("CAH_PSEL_BITS", "10"));
    if (bits < 2 || bits > 20)
      throw std::invalid_argument("CAH_PSEL_BITS must be 2-20");
    psel_max = (1L << bits) - 1;
    psel = psel_max / 2; // midpoint: followers start on Hawkeye's rule until the leaders show the cost rule is cheaper
    duel_modulus = std::max(3L, NUM_SET / 32); // 32 leader sets of each kind
  }
  if (ifetch_rrpv > maxRRPV - 1)
    throw std::invalid_argument("CAH_IFETCH_RRPV must be 0-6 (code stays friendly)");
  rng_seed = std::stoull(env_or("CAH_SEED", std::to_string(hawkeye_cost_params::DEFAULT_SEED)));
  {
    // CAH_TRAIN_W "a,b,c": OPT-hit increment for cheap, medium, expensive PCs, in Hawkeye steps (scaled by 2)
    std::string w = env_or("CAH_TRAIN_W", "1,1,1");
    std::size_t pos = 0;
    for (std::size_t t = 0; t < 3; t++) {
      std::size_t end = w.find(',', pos);
      double v = std::stod(w.substr(pos, end == std::string::npos ? std::string::npos : end - pos));
      if (v < 1.0 || v > 4.0)
        throw std::invalid_argument("CAH_TRAIN_W weights must be between 1 and 4");
      train_step.at(t) = static_cast<unsigned short>(std::lround(COST_PC_PREDICTOR::SCALE * v));
      if (end == std::string::npos && t < 2)
        throw std::invalid_argument("CAH_TRAIN_W needs three weights: cheap,medium,expensive");
      pos = end + 1;
    }
  }
  if (cheap_rrpv > maxRRPV - 1 || exp_rrpv < 1 || exp_rrpv > maxRRPV)
    throw std::invalid_argument("CAH_CHEAP_RRPV must be 0-6 (friendly) and CAH_EXP_RRPV 1-7");
  // No pinning (specification V5): a line at RRPV 6 with the highest cost must still be evicted before one at RRPV 0
  if (lambda_q < 0.0 || lambda_q > hawkeye_cost_params::MAX_LAMBDA_Q)
    throw std::invalid_argument("CAH_LAMBDA_Q must be between 0 and 3");
  if (!(hawkeye_cost_params::RRPV_WEIGHT * (maxRRPV - 1) > lambda_q * hawkeye_cost_params::MAX_COST))
    throw std::invalid_argument("CAH_LAMBDA_Q too large: a costly friendly line could never be evicted");
  if (l_iso <= 0.0)
    throw std::invalid_argument("CAH_L_ISO must be positive");
  if (cost_default > hawkeye_cost_params::MAX_COST)
    throw std::invalid_argument("CAH_COST_DEFAULT must be between 0 and 7");

  if (auto path = env_or("CAH_DUMP", ""); !path.empty())
    dump = std::make_unique<std::ofstream>(path);

  uint64_t shct_size = (num_cores > 1) ? (1ULL << hawkeye_params::SHCT_BITS_MULTICORE) : (1ULL << shct_bits);
  demand_predictor = std::make_unique<COST_PC_PREDICTOR>(shct_size);
  prefetch_predictor = std::make_unique<COST_PC_PREDICTOR>(shct_size);

  for (long i = 0; i < NUM_SET; i++) {
    perset_optgen.at(static_cast<std::size_t>(i)).init(static_cast<uint64_t>(NUM_WAY) - hawkeye_params::OPTGEN_CAPACITY_REDUCTION);
  }

  std::cout << "Initialize Hawkeye state (sets=" << NUM_SET << ", ways=" << NUM_WAY << ", cores=" << num_cores << ")" << std::endl;
  std::cout << "Hawkeye-cost parameters: lambda_q " << lambda_q << " cost_mode " << mode_name(mode) << " l_iso " << l_iso << " cost_default "
            << cost_default << " seed " << env_or("CAH_SEED", std::to_string(hawkeye_cost_params::DEFAULT_SEED)) << " ifetch "
            << (ifetch == ifetch_mode::friendly ? "friendly" : "normal") << " cheap_frac " << cheap_frac << " exp_frac " << exp_frac << std::endl;
  std::cout << "Hawkeye-cost design: shct_bits " << shct_bits << " train_step(x" << COST_PC_PREDICTOR::SCALE << ") " << train_step.at(0) << ","
            << train_step.at(1) << "," << train_step.at(2) << " cheap_rrpv " << cheap_rrpv << " exp_rrpv " << exp_rrpv << " exp_margin(x"
            << COST_PC_PREDICTOR::SCALE << ") " << exp_margin << " cheap_select " << (cheap_select_random ? "random" : "cost") << " tier_sampled "
            << tier_sampled << " detrain_weighted " << detrain_weighted << " tier_ifetch " << tier_ifetch << " ifetch_rrpv " << ifetch_rrpv << " evict_all "
            << evict_all << " duel " << duel << " psel_max " << psel_max << std::endl;
}

int hawkeye_cost::leader_kind(long set) const
{
  if (is_sampled_set(set))
    return 0;
  long r = set % duel_modulus;
  return (r == 1) ? 1 : (r == 2) ? 2 : 0;
}

// Cost rule for this set? Without CAH_DUEL: always (when CAH_EVICT_ALL). With it: leader B always, leader A never,
// followers when the counter says leader A's misses cost more (counter in the upper half).
bool hawkeye_cost::use_cost_eviction(long set)
{
  if (!duel)
    return true;
  int k = leader_kind(set);
  if (k != 0)
    return k == 2;
  bool b = psel > psel_max / 2;
  if (measuring)
    ++duel_follower_victims.at(b ? 1 : 0);
  return b;
}

uint8_t hawkeye_cost::quantize(uint32_t cycles) const
{
  auto level = static_cast<uint32_t>(std::floor(hawkeye_cost_params::COST_LEVELS * static_cast<double>(cycles) / l_iso));
  return static_cast<uint8_t>(std::min(level, hawkeye_cost_params::MAX_COST));
}

// Cost level to store for the line being filled. The LLC sets last_fill_mlp_cost(_valid) just before calling
// replacement_cache_fill; only demand misses after warmup have a measured cost (M2), every other fill gets cost_default.
uint8_t hawkeye_cost::cost_of_this_fill(bool& known)
{
  known = intern_->last_fill_mlp_cost_valid;
  if (!known) {
    ++cst_fills_default;
    return static_cast<uint8_t>(cost_default);
  }
  uint8_t q = quantize(intern_->last_fill_mlp_cost);
  if (mode == cost_mode::random)
    q = static_cast<uint8_t>(rng() % hawkeye_cost_params::COST_LEVELS);
  else if (mode == cost_mode::inverted)
    q = static_cast<uint8_t>(hawkeye_cost_params::MAX_COST - q);
  ++cst_fills_measured;
  ++cst_fill_hist.at(q);
  return q;
}

// Should this friendly data fill get CAH_CHEAP_RRPV? cost: its PC's tier is cheap. random (non-cost baseline): its PC's
// fixed hash value is below a threshold that is steered so the random baseline demotes the same number of friendly data
// fills as the cost tiers would have (counted on the same fills): same amount of demotion, PCs chosen without cost.
bool hawkeye_cost::cheap_for_insertion(uint64_t pc, uint8_t tier)
{
  ++friendly_data_fills;
  if (tier == hawkeye_cost_params::TIER_CHEAP)
    ++friendly_data_cheap;
  if (!cheap_select_random)
    return tier == hawkeye_cost_params::TIER_CHEAP;
  double u = static_cast<double>(hawkeye_crc(pc ^ 0x5DEECE66DULL) % 1000000) / 1000000.0;
  bool demote = u < random_threshold;
  if (demote)
    ++friendly_data_random;
  // integral control on the demotion deficit (fraction of fills): raise the threshold while random demotes too little
  double deficit = (static_cast<double>(friendly_data_cheap) - static_cast<double>(friendly_data_random)) / static_cast<double>(friendly_data_fills);
  random_threshold = std::clamp(random_threshold + 0.01 * deficit, 0.0, 1.0);
  return demote;
}

std::size_t hawkeye_cost::pc_cost_index(uint64_t pc) const { return static_cast<std::size_t>(hawkeye_crc(pc) % pc_cost.size()); }

uint8_t hawkeye_cost::pc_tier(uint64_t pc) const
{
  if (mode == cost_mode::random) // control: a fixed pseudo-random tier per PC, no cost information
    return static_cast<uint8_t>(hawkeye_crc(pc ^ (0x9E3779B97F4A7C15ULL * (rng_seed + 1))) % 3);
  uint8_t t = measured_tier(pc);
  return (mode == cost_mode::inverted) ? static_cast<uint8_t>(2 - t) : t;
}

uint8_t hawkeye_cost::measured_tier(uint64_t pc) const
{
  double c = pc_cost.at(pc_cost_index(pc));
  if (c < 0.0)
    return hawkeye_cost_params::TIER_MEDIUM;
  if (c < cheap_frac * l_iso)
    return hawkeye_cost_params::TIER_CHEAP;
  return (c >= exp_frac * l_iso) ? hawkeye_cost_params::TIER_EXPENSIVE : hawkeye_cost_params::TIER_MEDIUM;
}

void hawkeye_cost::pc_cost_update(uint64_t pc, uint32_t cycles)
{
  double& c = pc_cost.at(pc_cost_index(pc));
  c = (c < 0.0) ? cycles : c + hawkeye_cost_params::PC_COST_EWMA * (cycles - c);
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
  cst_fills_measured = 0;
  cst_fills_default = 0;
  cst_fill_hist.fill(0);
  cst_decisions = 0;
  cst_changed = 0;
  cst_victim_cost_sum = 0;
  cst_plain_cost_sum = 0;
  cst_victim_default = 0;
  cst_rrpv_drop.fill(0);
  cls_hits.fill(0);
  cls_misses.fill(0);
  cls_fills_friendly.fill(0);
  cls_fills_averse.fill(0);
  duel_leader_misses.fill(0);
  duel_leader_cost.fill(0);
  duel_follower_victims.fill(0);
  tier_data_accesses.fill(0);
  ins_cheap_exp.fill(0);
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
  pending_cost_victim.at(s) = -1;
  pending_plain_victim.at(s) = -1;

  // CAH_EVICT_ALL (LIN-like): in a non-sampled set, score every line, averse ones included. Plain Hawkeye's victim (first
  // RRPV-7 line, else the oldest) is kept for the statistics. Off by default; sampled sets never use it.
  if (evict_all && lambda_q > 0.0 && !is_sampled_set(set) && use_cost_eviction(set)) {
    long plain = -1;
    for (long i = 0; i < NUM_WAY && plain < 0; i++)
      if (rrpv.at(s).at(static_cast<std::size_t>(i)) == maxRRPV)
        plain = i;
    double best_score = -1e300;
    long cost_victim = -1;
    uint32_t max_rrip = 0;
    for (long i = 0; i < NUM_WAY; i++) {
      auto w = static_cast<std::size_t>(i);
      if (plain < 0 && rrpv.at(s).at(w) >= max_rrip) {
        max_rrip = rrpv.at(s).at(w);
        pending_plain_victim.at(s) = i;
      }
      double score = hawkeye_cost_params::RRPV_WEIGHT * rrpv.at(s).at(w) - lambda_q * cost_q.at(s).at(w);
      if (score >= best_score) {
        best_score = score;
        cost_victim = i;
      }
    }
    if (plain >= 0)
      pending_plain_victim.at(s) = plain;
    pending_cost_victim.at(s) = cost_victim;
    return cost_victim;
  }

  // Look for a maxRRPV (cache-averse) line: plain Hawkeye, cost never used (specification V3)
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

  // The predictor is trained negatively on friendly evictions in sampled sets; record it here, apply it at fill.
  // Sampled sets always use plain Hawkeye's victim, so the cost rule never causes a detrain (specification V2, V9).
  if (is_sampled_set(set)) {
    ++chk_detrain_decisions;
    pending_detrain.at(s) = lru_victim;
    return lru_victim;
  }

  // Non-sampled set, all lines friendly: evict the highest RRPV_WEIGHT * rrpv - lambda_q * cost, ties to the last way
  // (as plain Hawkeye). With lambda_q = 0 this is exactly plain Hawkeye's victim.
  double best_score = -1e300;
  long cost_victim = -1;
  for (long i = 0; i < NUM_WAY; i++) {
    auto w = static_cast<std::size_t>(i);
    double score = hawkeye_cost_params::RRPV_WEIGHT * rrpv.at(s).at(w) - lambda_q * cost_q.at(s).at(w);
    if (score >= best_score) {
      best_score = score;
      cost_victim = i;
    }
  }
  assert(cost_victim != -1);

  pending_cost_victim.at(s) = cost_victim;
  pending_plain_victim.at(s) = lru_victim;
  return cost_victim;
}

// ChampSim calls this on every tag check. For a miss it passes way == NUM_WAY (no line yet), because this module also
// defines replacement_cache_fill. The CRC2 Hawkeye expects to be called only on hits and fills, so a miss is ignored
// here and handled once, at fill time, through replacement_cache_fill (fix H1).
void hawkeye_cost::update_replacement_state(uint32_t triggering_cpu, long set, long way, champsim::address full_addr, champsim::address ip,
                                       champsim::address victim_addr, access_type type, uint8_t hit)
{
  (void)victim_addr;
  start_measuring_if_warmup_ended();

  if (type != access_type::WRITE && type != access_type::PREFETCH) {
    auto c = static_cast<std::size_t>(intern_->last_access_is_ifetch);
    ++(hit ? cls_hits : cls_misses).at(c);
    if (!intern_->last_access_is_ifetch && measuring) {
      uint8_t t = pc_cost.at(pc_cost_index(ip.to<uint64_t>())) < 0.0 ? 3 : pc_tier(ip.to<uint64_t>());
      ++tier_data_accesses.at(t);
    }
    if (dump && measuring)
      *dump << "A " << std::hex << (full_addr.to<uint64_t>() >> 6) << " " << ip.to<uint64_t>() << std::dec << " " << int{hit != 0} << " " << c << "\n";
  }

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
        else // cost-weighted training: an OPT hit of an expensive PC counts more (CAH_TRAIN_W; 1,1,1 = Hawkeye)
          demand_predictor->increment(addr_history.at(sampler_set)[sampler_tag].PC,
                                      train_step.at(pc_tier(addr_history.at(sampler_set)[sampler_tag].PC)));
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

  const bool is_ifetch = intern_->last_access_is_ifetch && type != access_type::PREFETCH;
  if (!hit)
    ++(new_prediction ? cls_fills_friendly : cls_fills_averse).at(static_cast<std::size_t>(is_ifetch));
  if (is_ifetch && ifetch == ifetch_mode::friendly)
    new_prediction = true;

  // Cost-tiered insertion of data fills (CAH_CHEAP_RRPV, CAH_EXP_RRPV; defaults give Hawkeye's 0 and 7)
  const bool tier_fill = !hit && (!is_ifetch || tier_ifetch) && type != access_type::PREFETCH && type != access_type::WRITE
                         && (tier_sampled || !is_sampled_set(set));
  const uint8_t fill_tier = tier_fill ? pc_tier(PC) : hawkeye_cost_params::TIER_MEDIUM;

  if (!new_prediction) {
    rrpv.at(s).at(w) = maxRRPV;
    if (fill_tier == hawkeye_cost_params::TIER_EXPENSIVE && exp_rrpv != maxRRPV
        && demand_predictor->value(PC) + exp_margin >= COST_PC_PREDICTOR::THRESHOLD) {
      rrpv.at(s).at(w) = exp_rrpv;
      if (measuring)
        ++ins_cheap_exp.at(1);
    }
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
    if (!hit && is_ifetch && ifetch_rrpv != 0) // code safety valve: friendly code starts less protected
      rrpv.at(s).at(w) = ifetch_rrpv;
    if (tier_fill && cheap_rrpv != 0 && cheap_for_insertion(PC, fill_tier)) {
      rrpv.at(s).at(w) = std::max(rrpv.at(s).at(w), cheap_rrpv);
      if (measuring)
        ++ins_cheap_exp.at(0);
    }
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

  auto avg = [](uint64_t sum, uint64_t n) { return n > 0 ? static_cast<double>(sum) / static_cast<double>(n) : 0.0; };
  std::cout << "Hawkeye-cost: fills_measured " << cst_fills_measured << " fills_default " << cst_fills_default << std::endl;
  std::cout << "Hawkeye-cost: stored cost levels 0-7:";
  for (auto c : cst_fill_hist)
    std::cout << " " << c;
  std::cout << std::endl;
  std::cout << "Hawkeye-cost: decisions " << cst_decisions << " changed " << cst_changed << std::endl;
  std::cout << "Hawkeye-cost: average victim cost " << avg(cst_victim_cost_sum, cst_decisions) << " plain-Hawkeye victim cost "
            << avg(cst_plain_cost_sum, cst_decisions) << std::endl;
  std::cout << "Hawkeye-cost: victims without measured cost " << cst_victim_default << std::endl;
  const char* cls_name[2] = {"data", "ifetch"};
  for (std::size_t c = 0; c < 2; c++) {
    std::cout << "Hawkeye-class " << cls_name[c] << ": demand hits " << cls_hits.at(c) << " misses " << cls_misses.at(c) << " fills predicted friendly "
              << cls_fills_friendly.at(c) << " averse " << cls_fills_averse.at(c) << std::endl;
  }
  std::cout << "Hawkeye-cost: PC tier at data accesses cheap/medium/expensive/no-cost-yet:";
  for (auto c : tier_data_accesses)
    std::cout << " " << c;
  std::cout << std::endl;
  std::cout << "Hawkeye-cost: friendly data fills " << friendly_data_fills << " cost-cheap " << friendly_data_cheap << " random-demoted "
            << friendly_data_random << " random threshold " << random_threshold << std::endl;
  std::cout << "Hawkeye-cost: tier insertions cheap-friendly " << ins_cheap_exp.at(0) << " expensive-averse " << ins_cheap_exp.at(1) << std::endl;
  if (duel)
    std::cout << "Hawkeye-cost duel: leader misses Hawkeye-rule " << duel_leader_misses.at(0) << " (cost " << duel_leader_cost.at(0)
              << ") cost-rule " << duel_leader_misses.at(1) << " (cost " << duel_leader_cost.at(1) << ") final psel " << psel << " of " << psel_max
              << " follower victims Hawkeye-rule " << duel_follower_victims.at(0) << " cost-rule " << duel_follower_victims.at(1) << std::endl;
  std::cout << "Hawkeye-cost: RRPV drop 0-6:";
  for (auto c : cst_rrpv_drop)
    std::cout << " " << c;
  std::cout << std::endl;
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
    else if (detrain_weighted) // CAH_DETRAIN_W: the same step as the OPT-hit step of the PC's tier
      demand_predictor->decrement(signatures.at(s).at(v), train_step.at(pc_tier(signatures.at(s).at(v))));
    else
      demand_predictor->decrement(signatures.at(s).at(v));
  }
  pending_detrain.at(s) = -1;

  // Statistics of the cost rule, once per real eviction; cost_q and rrpv still describe the lines being compared
  if (pending_cost_victim.at(s) == way) {
    auto v = static_cast<std::size_t>(way);
    auto p = static_cast<std::size_t>(pending_plain_victim.at(s));
    ++cst_decisions;
    if (v != p)
      ++cst_changed;
    cst_victim_cost_sum += cost_q.at(s).at(v);
    cst_plain_cost_sum += cost_q.at(s).at(p);
    if (!cost_known.at(s).at(v))
      ++cst_victim_default;
    assert(rrpv.at(s).at(p) >= rrpv.at(s).at(v));
    ++cst_rrpv_drop.at(rrpv.at(s).at(p) - rrpv.at(s).at(v));
  }
  pending_cost_victim.at(s) = -1;
  pending_plain_victim.at(s) = -1;

  if (intern_->last_fill_mlp_cost_valid) {
    pc_cost_update(ip.to<uint64_t>(), intern_->last_fill_mlp_cost);
    // Dueling: every measured miss in a leader set charges its cost level + 1 (so cheap misses still count) to the
    // counter: up for leader A (Hawkeye's rule), down for leader B (cost rule)
    if (duel) {
      int k = leader_kind(set);
      if (k != 0) {
        long step = 1 + static_cast<long>(quantize(intern_->last_fill_mlp_cost));
        psel = (k == 1) ? std::min(psel_max, psel + step) : std::max(0L, psel - step);
        if (measuring) {
          ++duel_leader_misses.at(static_cast<std::size_t>(k - 1));
          duel_leader_cost.at(static_cast<std::size_t>(k - 1)) += intern_->last_fill_mlp_cost;
        }
      }
    }
  }

  if (dump && measuring && intern_->last_fill_mlp_cost_valid)
    *dump << "F " << std::hex << (full_addr.to<uint64_t>() >> 6) << " " << ip.to<uint64_t>() << std::dec << " " << intern_->last_fill_mlp_cost << " "
          << int{intern_->last_access_is_ifetch} << "\n";

  bool known = false;
  cost_q.at(s).at(static_cast<std::size_t>(way)) = cost_of_this_fill(known);
  cost_known.at(s).at(static_cast<std::size_t>(way)) = known;

  hawkeye_update(triggering_cpu, set, way, full_addr, ip, type, false);
}
