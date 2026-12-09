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
} // namespace hawkeye_cost_params

#endif
