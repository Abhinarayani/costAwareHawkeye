#ifndef HAWKEYE_COST_PARAMS_H
#define HAWKEYE_COST_PARAMS_H

// Parameters of the cost-aware victim rule. Defaults are here; each can be overridden at run time by an environment
// variable (same name prefixed with CAH_), so one binary serves every variant. The values in use are printed at start.
//
//   CAH_LAMBDA_Q      weight of the cost against the RRPV            default 0 (rule off: identical to Hawkeye)
//   CAH_COST_MODE     measured | random | inverted                  default measured
//   CAH_L_ISO         isolated-miss cost in cycles (quantizer scale) default 220 (M2 check C, flat memory)
//   CAH_COST_DEFAULT  cost level of a line without a measured cost   default 4
//   CAH_SEED          random-number seed for COST_MODE=random       default 1
//   CAH_CHEAP_FRAC    PC cost tier "cheap" below this * L_iso        default 0.5
//   CAH_EXP_FRAC      PC cost tier "expensive" from this * L_iso     default 0.8
//   CAH_SHCT_BITS     predictor entries = 2^bits                     default 11 (Hawkeye single-core)
//   CAH_TRAIN_W       OPT-hit training weight cheap,medium,expensive default 1,1,1 (Hawkeye); plan: 1,1.5,2
//   CAH_CHEAP_RRPV    insertion RRPV of a friendly line of a cheap PC                default 0 (Hawkeye); plan: 3
//   CAH_EXP_RRPV      insertion RRPV of an averse line of an expensive PC whose
//                     predictor counter is within CAH_EXP_MARGIN of the threshold  default 7 (Hawkeye); plan: 6
//   CAH_EXP_MARGIN    in Hawkeye counter steps                       default 4
//   CAH_CHEAP_SELECT  cost | random: which friendly data fills CAH_CHEAP_RRPV applies to. random = the non-cost
//                     baseline: PCs chosen by a hash, at the same running share as the cost tiers mark cheap  default cost
//   CAH_TIER_SAMPLED  1 | 0: apply the tiered insertion in Hawkeye's sampled sets too        default 1
//   CAH_DETRAIN_W     0 | 1: detrain by the tier weight (like the OPT-hit step) instead of 1  default 0
//   CAH_TIER_IFETCH   0 | 1: instruction-fetch fills also take the cost path (cheap code demoted)  default 0
//   CAH_IFETCH_RRPV   insertion RRPV of friendly instruction-fetch fills (code safety valve)  default 0
//   CAH_EVICT_ALL     0 | 1: the CAH_LAMBDA_Q victim rule scores every line of a non-sampled set, averse ones included
//                     (LIN-like), instead of only all-friendly sets                            default 0
//   CAH_DUEL          0 | 1: set dueling for CAH_EVICT_ALL. 32 leader sets always use Hawkeye's victim rule, 32 always
//                     the cost rule; a saturating counter charged with the measured cost of their misses picks the rule
//                     for all other (non-sampled) sets                                          default 0
//   CAH_PSEL_BITS     width of that counter                                                     default 10

#include <cstdint>

namespace hawkeye_cost_params
{
// Cost is quantized to 3 bits: level = min(7, floor(COST_LEVELS * cycles / L_iso)), so an isolated miss gets 7
constexpr uint32_t COST_LEVELS = 8;
constexpr uint32_t MAX_COST = COST_LEVELS - 1;

// Victim score among friendly lines: RRPV_WEIGHT * rrpv - lambda_q * cost (highest score is evicted).
// No pinning requires RRPV_WEIGHT * (MAX_RRPV - 1) > lambda_q * MAX_COST (a line at RRPV 6 with cost 7 must still
// lose to a line at RRPV 0 with cost 0), i.e. lambda_q < 24 / 7; the specification limits lambda_q to 3.
constexpr double RRPV_WEIGHT = 4.0;
constexpr double MAX_LAMBDA_Q = 3.0;

constexpr double DEFAULT_LAMBDA_Q = 0.0;
constexpr double DEFAULT_L_ISO = 220.0;
constexpr uint32_t DEFAULT_COST_DEFAULT = 4; // mcf average cost 118.5 cycles -> level 4
constexpr uint64_t DEFAULT_SEED = 1;

// Per-PC cost table: running average (weight 1/4 per new miss) of the measured cost of each PC's LLC demand misses,
// indexed by hawkeye_crc(PC) like the predictor. 16K entries: server traces have tens of thousands of load PCs.
constexpr unsigned int PC_COST_BITS = 14;
constexpr double PC_COST_EWMA = 0.25;
constexpr double DEFAULT_CHEAP_FRAC = 0.5;
constexpr double DEFAULT_EXP_FRAC = 0.8;
enum : uint8_t { TIER_CHEAP = 0, TIER_MEDIUM = 1, TIER_EXPENSIVE = 2 };
} // namespace hawkeye_cost_params

#endif
