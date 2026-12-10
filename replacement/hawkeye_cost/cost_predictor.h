#ifndef COST_PREDICTOR_H
#define COST_PREDICTOR_H

// Hawkeye's PC predictor (../hawkeye/hawkeye_predictor.h) with counters kept at twice the scale, so a training step can
// be fractional (cost-weighted training: +1, +1.5, +2 become +2, +3, +4). Counter range 0..62, initial value and
// friendly threshold 32: with steps of exactly 2 every state is twice Hawkeye's (0..31, initial and threshold 16), so the
// predictions are identical to Hawkeye's.

#include <algorithm>
#include <cstdint>
#include <map>

#include "../hawkeye/hawkeye_predictor.h" // hawkeye_crc

class COST_PC_PREDICTOR
{
  std::map<uint64_t, unsigned short> SHCT;
  uint64_t shct_size;

public:
  static constexpr unsigned short SCALE = 2;
  static constexpr unsigned short MAX = 31 * SCALE;
  static constexpr unsigned short THRESHOLD = 16 * SCALE;

  explicit COST_PC_PREDICTOR(uint64_t size) : shct_size(size) {}

  unsigned short& counter(uint64_t pc)
  {
    auto [it, inserted] = SHCT.try_emplace(hawkeye_crc(pc) % shct_size, THRESHOLD);
    return it->second;
  }

  // step in scaled units (SCALE = one Hawkeye step)
  void increment(uint64_t pc, unsigned short step = SCALE)
  {
    auto& c = counter(pc);
    c = static_cast<unsigned short>(std::min<unsigned>(c + step, MAX));
  }
  void decrement(uint64_t pc, unsigned short step = SCALE)
  {
    auto& c = counter(pc);
    c = static_cast<unsigned short>((c > step) ? c - step : 0);
  }
  // Friendly unless the PC has an entry below the threshold (an unseen PC is friendly, as in Hawkeye)
  bool get_prediction(uint64_t pc) const
  {
    auto it = SHCT.find(hawkeye_crc(pc) % shct_size);
    return !(it != SHCT.end() && it->second < THRESHOLD);
  }
  // Counter value, THRESHOLD for an unseen PC
  unsigned short value(uint64_t pc) const
  {
    auto it = SHCT.find(hawkeye_crc(pc) % shct_size);
    return it == SHCT.end() ? THRESHOLD : it->second;
  }
};

#endif
