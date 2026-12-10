#include "mlp_aware.h"

#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <string>
#include <fmt/core.h>

namespace
{
long env_long(const char* name, long fallback)
{
  const char* value = std::getenv(name);
  return (value != nullptr) ? std::strtol(value, nullptr, 10) : fallback;
}

bool is_demand(access_type type) { return type == access_type::LOAD || type == access_type::RFO || type == access_type::TRANSLATION; }

constexpr std::size_t COST_BIN = 20;
constexpr std::size_t COST_BINS = 40; // last bin collects everything >= 780 cycles
} // namespace

mlp_aware::mlp_aware(CACHE* cache) : mlp_aware(cache, cache->NUM_SET, cache->NUM_WAY) {}

mlp_aware::mlp_aware(CACHE* cache, long sets, long ways)
    : replacement(cache), NUM_SET(sets), NUM_WAY(ways), last_used(static_cast<std::size_t>(sets * ways), 0),
      leader_index(static_cast<std::size_t>(sets), -1), cost_hist(COST_BINS, 0)
{
  const char* policy_env = std::getenv("MLP_POLICY");
  const std::string policy_name = (policy_env != nullptr) ? policy_env : "sbar";
  if (policy_name == "lru")
    policy = policy_kind::LRU;
  else if (policy_name == "lin")
    policy = policy_kind::LIN;
  else
    policy = policy_kind::SBAR;

  lambda = env_long("MLP_LAMBDA", 4);
  bucket = static_cast<uint32_t>(std::max(1L, env_long("MLP_BUCKET", 60)));
  num_leaders = std::clamp(env_long("MLP_LEADERS", 32), 1L, sets);
  const long sctr_bits = std::clamp(env_long("MLP_SCTR_BITS", 6), 1L, 30L);
  sctr_max = (1L << sctr_bits) - 1;
  sctr = 1L << (sctr_bits - 1); // start with the MSB set (LIN); the counter settles within the warmup

  // Simple-static leader selection: divide the cache into num_leaders constituencies and
  // pick set i of constituency i. For 1024 sets and 32 leaders this is sets 0, 33, 66, ..., 1023.
  const long constituency = sets / num_leaders;
  for (long leader = 0; leader < num_leaders; ++leader) {
    const long offset = (constituency > leader) ? leader : 0;
    leader_index.at(static_cast<std::size_t>(leader * constituency + offset)) = leader;
  }
  atd.resize(static_cast<std::size_t>(num_leaders * ways));
}

uint32_t mlp_aware::quantize(uint32_t cost) const { return std::min<uint32_t>(cost / bucket, 7); }

bool mlp_aware::use_lin(long set) const
{
  switch (policy) {
  case policy_kind::LRU:
    return false;
  case policy_kind::LIN:
    return true;
  case policy_kind::SBAR:
  default:
    // Leader sets always run LIN; followers obey the MSB of SCTR
    return leader_index.at(static_cast<std::size_t>(set)) >= 0 || sctr > (sctr_max / 2);
  }
}

long mlp_aware::lru_victim(long set) const
{
  auto begin = std::next(std::begin(last_used), set * NUM_WAY);
  return std::distance(begin, std::min_element(begin, std::next(begin, NUM_WAY)));
}

long mlp_aware::lin_victim(long set, const champsim::cache_block* current_set) const
{
  auto begin = std::next(std::begin(last_used), set * NUM_WAY);

  // Victim_LIN = argmin{ R(i) + lambda * cost_q(i) }, R = position in the LRU stack (0 = LRU, NUM_WAY-1 = MRU).
  // Ties go to the smaller recency value.
  long victim = 0;
  long best_score = 0;
  long best_recency = 0;
  for (long way = 0; way < NUM_WAY; ++way) {
    const auto my_stamp = *std::next(begin, way);
    const long recency = std::count_if(begin, std::next(begin, NUM_WAY), [my_stamp](auto other) { return other < my_stamp; });
    const long score = recency + lambda * static_cast<long>(quantize(current_set[way].mlp_cost));
    if (way == 0 || score < best_score || (score == best_score && recency < best_recency)) {
      victim = way;
      best_score = score;
      best_recency = recency;
    }
  }
  return victim;
}

bool mlp_aware::atd_contains(long leader, uint64_t tag) const
{
  auto begin = std::next(std::begin(atd), leader * NUM_WAY);
  return std::any_of(begin, std::next(begin, NUM_WAY), [tag](const auto& x) { return x.valid && x.tag == tag; });
}

bool mlp_aware::atd_access(long leader, uint64_t tag)
{
  auto begin = std::next(std::begin(atd), leader * NUM_WAY);
  auto end = std::next(begin, NUM_WAY);

  auto entry = std::find_if(begin, end, [tag](const auto& x) { return x.valid && x.tag == tag; });
  const bool hit = (entry != end);
  if (!hit) {
    entry = std::find_if_not(begin, end, [](const auto& x) { return x.valid; });
    if (entry == end)
      entry = std::min_element(begin, end, [](const auto& x, const auto& y) { return x.last_used < y.last_used; });
    entry->valid = true;
    entry->tag = tag;
  }
  entry->last_used = ++atd_stamp;
  return hit;
}

long mlp_aware::find_victim(uint32_t triggering_cpu, uint64_t instr_id, long set, const champsim::cache_block* current_set, champsim::address ip,
                            champsim::address full_addr, access_type type)
{
  const bool lin = use_lin(set);
  if (intern_->warmup)
    return lin ? lin_victim(set, current_set) : lru_victim(set);

  if (policy == policy_kind::SBAR && leader_index.at(static_cast<std::size_t>(set)) < 0) {
    ++follower_decisions;
    follower_lin_decisions += lin ? 1 : 0;
  }

  if (lin) {
    ++victims_lin;
    return lin_victim(set, current_set);
  }
  ++victims_lru;
  return lru_victim(set);
}

void mlp_aware::replacement_cache_fill(uint32_t triggering_cpu, long set, long way, champsim::address full_addr, champsim::address ip,
                                       champsim::address victim_addr, access_type type)
{
  last_used.at(static_cast<std::size_t>(set * NUM_WAY + way)) = ++stamp;

  const uint32_t cost = intern_->last_fill_mlp_cost;
  const bool demand = intern_->last_fill_is_demand;

  // SBAR: MTD (LIN) missed but ATD-LRU hit, so LRU did better; the cost of the LIN miss is only known now
  if (auto pending = outstanding_leader_miss.find(full_addr.to<uint64_t>()); pending != std::end(outstanding_leader_miss)) {
    if (pending->second && demand) {
      sctr = std::max(0L, sctr - static_cast<long>(quantize(cost)));
      ++sctr_decs;
    }
    outstanding_leader_miss.erase(pending);
  }

  // During warmup ChampSim's DRAM responds instantly, so costs measured then are not meaningful
  if (!demand || intern_->warmup)
    return;

  ++demand_fills;
  cost_sum += cost;
  ++costq_hist.at(quantize(cost));
  ++cost_hist.at(std::min<std::size_t>(cost / COST_BIN, COST_BINS - 1));

  if (leader_index.at(static_cast<std::size_t>(set)) >= 0) {
    auto [entry, first_miss] = previous_cost.try_emplace(full_addr.to<uint64_t>(), cost);
    if (!first_miss) {
      const uint32_t delta = (cost > entry->second) ? cost - entry->second : entry->second - cost;
      ++delta_hist.at(delta < 60 ? 0 : (delta < 120 ? 1 : 2));
      ++delta_count;
      delta_sum += delta;
      entry->second = cost;
    }
  }
}

void mlp_aware::update_replacement_state(uint32_t triggering_cpu, long set, long way, champsim::address full_addr, champsim::address ip,
                                         champsim::address victim_addr, access_type type, uint8_t hit)
{
  if (hit && type != access_type::WRITE) // Skip this for writeback hits
    last_used.at(static_cast<std::size_t>(set * NUM_WAY + way)) = ++stamp;

  const long leader = leader_index.at(static_cast<std::size_t>(set));
  if (policy != policy_kind::SBAR || leader < 0)
    return;

  const auto tag = full_addr.to<uint64_t>();

  // ATD-LRU must see what an LRU-managed cache would: writebacks allocate on a miss and do not touch recency on a hit
  if (type == access_type::WRITE) {
    if (!atd_contains(leader, tag))
      atd_access(leader, tag);
    return;
  }

  // A miss that is retried (MSHR full) or merged into an in-flight miss to the same block is the same miss: count it once
  if (!hit && outstanding_leader_miss.count(tag) > 0)
    return;

  const bool atd_hit = atd_access(leader, tag);

  if (!hit) {
    outstanding_leader_miss[tag] = atd_hit && is_demand(type);
  } else if (!atd_hit && is_demand(type)) {
    // LIN did better: increment by the cost of the miss ATD-LRU incurred, taken from the MTD entry (paper footnote 6)
    sctr = std::min(sctr_max, sctr + static_cast<long>(quantize(intern_->block.at(static_cast<std::size_t>(set * NUM_WAY + way)).mlp_cost)));
    ++sctr_incs;
  }
}

void mlp_aware::replacement_final_stats()
{
  const char* names[] = {"LRU", "LIN", "SBAR"};
  fmt::print("\n{} MLP-aware replacement: policy {} lambda {} bucket {} leaders {} sctr_max {}\n", intern_->NAME, names[static_cast<int>(policy)], lambda,
             bucket, num_leaders, sctr_max);
  fmt::print("{} MLP demand fills: {} average mlp-cost: {:.1f} cycles\n", intern_->NAME, demand_fills,
             demand_fills > 0 ? cost_sum / static_cast<double>(demand_fills) : 0.0);
  fmt::print("{} MLP cost_q histogram:", intern_->NAME);
  for (auto count : costq_hist)
    fmt::print(" {}", count);
  fmt::print("\n{} MLP cost histogram ({}-cycle bins):", intern_->NAME, COST_BIN);
  for (auto count : cost_hist)
    fmt::print(" {}", count);
  fmt::print("\n{} MLP delta (sampled sets): count {} <60: {} 60-119: {} >=120: {} average: {:.1f}\n", intern_->NAME, delta_count, delta_hist[0],
             delta_hist[1], delta_hist[2], delta_count > 0 ? delta_sum / static_cast<double>(delta_count) : 0.0);
  fmt::print("{} MLP victims LIN: {} LRU: {}\n", intern_->NAME, victims_lin, victims_lru);
  if (policy == policy_kind::SBAR) {
    fmt::print("{} SBAR final SCTR: {} increments: {} decrements: {} follower decisions using LIN: {} / {}\n", intern_->NAME, sctr, sctr_incs, sctr_decs,
               follower_lin_decisions, follower_decisions);
  }
}
