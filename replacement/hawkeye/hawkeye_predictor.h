#ifndef HAWKEYE_PREDICTOR_H
#define HAWKEYE_PREDICTOR_H

#include <cstdint>
#include <map>

inline uint64_t hawkeye_crc(uint64_t _blockAddress)
{
  static constexpr unsigned long long crcPolynomial = 3988292384ULL;
  unsigned long long _returnVal = _blockAddress;
  for (unsigned int i = 0; i < 32; i++)
    _returnVal = ((_returnVal & 1) == 1) ? ((_returnVal >> 1) ^ crcPolynomial) : (_returnVal >> 1);
  return _returnVal;
}

class HAWKEYE_PC_PREDICTOR
{
  std::map<uint64_t, unsigned short> SHCT;
  uint64_t shct_size;
  unsigned short max_shct;

public:
  HAWKEYE_PC_PREDICTOR(uint64_t size = 2048, unsigned short max_val = 31) : shct_size(size), max_shct(max_val) {}

  void increment(uint64_t pc)
  {
    uint64_t signature = hawkeye_crc(pc) % shct_size;
    if (SHCT.find(signature) == SHCT.end())
      SHCT[signature] = (1 + max_shct) / 2;

    SHCT[signature] = (SHCT[signature] < max_shct) ? (SHCT[signature] + 1) : max_shct;
  }

  void decrement(uint64_t pc)
  {
    uint64_t signature = hawkeye_crc(pc) % shct_size;
    if (SHCT.find(signature) == SHCT.end())
      SHCT[signature] = (1 + max_shct) / 2;
    if (SHCT[signature] != 0)
      SHCT[signature] = SHCT[signature] - 1;
  }

  bool get_prediction(uint64_t pc)
  {
    uint64_t signature = hawkeye_crc(pc) % shct_size;
    if (SHCT.find(signature) != SHCT.end() && SHCT[signature] < ((max_shct + 1) / 2))
      return false;
    return true;
  }
};

#endif
