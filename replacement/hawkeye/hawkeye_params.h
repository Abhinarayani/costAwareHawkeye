#ifndef HAWKEYE_PARAMS_H
#define HAWKEYE_PARAMS_H

// All Hawkeye parameters in one place. Values are those of the official CRC2 Hawkeye (hawkeye_final.cc, configs 1-4),
// which this module ports; the ISCA 2016 paper's values are noted where they differ.

#include <cstdint>

namespace hawkeye_params
{
// Per-line re-reference prediction value: averse lines are inserted at MAX_RRPV, friendly lines age up to MAX_RRPV - 1
constexpr uint32_t MAX_RRPV = 7;

// Set sampling: a set is sampled if its low SAMPLE_BITS index bits equal its high SAMPLE_BITS index bits.
// With 2,048 sets (11 index bits) the two 6-bit fields overlap by one bit, so 32 sets are sampled (paper: 64).
constexpr unsigned int SAMPLE_BITS_1CORE = 6;
constexpr unsigned int SAMPLE_BITS_MULTICORE = 8;

// Sampler ("sampled cache"): entries per core, organized as sets of SAMPLER_WAYS with LRU (paper: 2,400 entries)
constexpr unsigned int SAMPLER_ENTRIES_PER_CORE = 2800;
constexpr unsigned int SAMPLER_WAYS = 8;

// Per-set timer for sampled sets (wraps at TIMER_SIZE)
constexpr uint64_t TIMER_SIZE = 1024;

// OPTgen: occupancy vector length (one entry per access, no quantum; paper: 32 entries of 4 accesses),
// and capacity = associativity - OPTGEN_CAPACITY_REDUCTION (paper: full associativity)
constexpr uint64_t OPTGEN_CAPACITY_REDUCTION = 2;

// Predictor: 2^SHCT_BITS entries of saturating counters 0..MAX_SHCT, one table for demand and one for prefetch
// (paper: one table of 8K 3-bit counters)
constexpr unsigned int SHCT_BITS_1CORE = 11;
constexpr unsigned int SHCT_BITS_MULTICORE = 14;
constexpr unsigned short MAX_SHCT = 31;
} // namespace hawkeye_params

// OPTgen's vector length is a macro because optgen.h uses it directly
#ifndef OPTGEN_VECTOR_SIZE
#define OPTGEN_VECTOR_SIZE 128
#endif

#endif
