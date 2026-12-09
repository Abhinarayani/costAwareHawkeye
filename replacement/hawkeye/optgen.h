#ifndef OPTGEN_H
#define OPTGEN_H

#include <cassert>
#include <cstdint>
#include <vector>

#ifndef OPTGEN_VECTOR_SIZE
#define OPTGEN_VECTOR_SIZE 128
#endif

struct ADDR_INFO {
  uint64_t addr = 0;
  uint32_t last_quanta = 0;
  uint64_t PC = 0;
  bool prefetched = false;
  uint32_t lru = 0;

  void init(unsigned int curr_quanta)
  {
    (void)curr_quanta;
    last_quanta = 0;
    PC = 0;
    prefetched = false;
    lru = 0;
  }

  void update(unsigned int curr_quanta, uint64_t _pc, bool prediction)
  {
    (void)prediction;
    last_quanta = curr_quanta;
    PC = _pc;
  }

  void mark_prefetch() { prefetched = true; }
};

struct OPTgen {
  std::vector<unsigned int> liveness_history;

  uint64_t num_cache = 0;
  uint64_t num_dont_cache = 0;
  uint64_t access = 0;

  uint64_t CACHE_SIZE = 0;

  void init(uint64_t size)
  {
    num_cache = 0;
    num_dont_cache = 0;
    access = 0;
    CACHE_SIZE = size;
    liveness_history.assign(OPTGEN_VECTOR_SIZE, 0);
  }

  void add_access(uint64_t curr_quanta)
  {
    access++;
    liveness_history[curr_quanta] = 0;
  }

  void add_prefetch(uint64_t curr_quanta) { liveness_history[curr_quanta] = 0; }

  bool should_cache(uint64_t curr_quanta, uint64_t last_quanta)
  {
    bool is_cache = true;

    unsigned int i = static_cast<unsigned int>(last_quanta);
    while (i != curr_quanta) {
      if (liveness_history[i] >= CACHE_SIZE) {
        is_cache = false;
        break;
      }
      i = (i + 1) % liveness_history.size();
    }

    if (is_cache) {
      i = static_cast<unsigned int>(last_quanta);
      while (i != curr_quanta) {
        liveness_history[i]++;
        i = (i + 1) % liveness_history.size();
      }
      assert(i == curr_quanta);
    }

    if (is_cache)
      num_cache++;
    else
      num_dont_cache++;

    return is_cache;
  }

  uint64_t get_num_opt_hits() const { return num_cache; }

  // Statistics only: clear the counters (not the occupancy vector) at the end of warmup
  void reset_stats()
  {
    num_cache = 0;
    num_dont_cache = 0;
    access = 0;
  }
};

#endif
