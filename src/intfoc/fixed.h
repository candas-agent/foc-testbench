// Integer arithmetic of the experimental all-integer FOC firmware (src/intfoc). No float anywhere in this folder.
//
// One scale per quantity, written in its type name. A value never changes scale without one of the functions below.
//   angle_t   electrical angle       65536 = one electrical turn (wraps by itself)
//   q15_t     sine, cosine           32767 = 1
//   cur_t     current                8 = one ADC code of phase A      (12 bit ADC: |current| <= 16384)
//   volt_t    voltage                8 = one timer tick of duty       (bus voltage = 8 x timer period, <= 2^16)
//   speed_t   electrical speed       256 = one angle unit per control period
// The settings are given in mA, mV, mrad/s and converted once (intfoc.cpp, configure()).
//
// Everything in the fast step is 32 bit: the ranges above make every product fit. On a PC, build with -DIFOC_CHECK and
// each function verifies its range (test_native/intfoc).
#pragma once
#include <stdint.h>

#ifdef IFOC_CHECK
#include <assert.h>
#define IFOC_RANGE(cond) assert(cond)
#else
#define IFOC_RANGE(cond) ((void)0)
#endif

namespace ifoc {

typedef uint16_t angle_t;
typedef int32_t q15_t;
typedef int32_t cur_t;
typedef int32_t volt_t;
typedef int32_t speed_t;

const int32_t CUR_PER_CODE = 8;    // cur_t units in one ADC code
const int32_t CUR_MAX = 16383;     // largest phase current in cur_t (half the range of a 12 bit ADC)
const int32_t VOLT_PER_TICK = 8;   // volt_t units in one timer tick
const int32_t TURN = 65536;        // angle_t units in one electrical turn
const int32_t SPEED_ONE = 256;     // speed_t units for one angle unit per control period

static inline int32_t absOf(int32_t x) { return x < 0 ? -x : x; }
// x limited to [-lim, lim]
static inline int32_t limit(int32_t x, int32_t lim) { return x > lim ? lim : x < -lim ? -lim : x; }

// x * q / 32768, rounded. |x| < 2^16
static inline int32_t mulQ15(int32_t x, q15_t q) {
  IFOC_RANGE(absOf(x) < 65536 && absOf(q) <= 32768);
  return (x * q + 16384) >> 15;
}
// (x * p + y * q) / 32768, rounded: one axis of a rotation by (cosine, sine). |x|, |y| < 2^15
static inline int32_t dotQ15(int32_t x, q15_t p, int32_t y, q15_t q) {
  IFOC_RANGE(absOf(x) < 32768 && absOf(y) < 32768 && absOf(p) <= 32768 && absOf(q) <= 32768);
  return (x * p + y * q + 16384) >> 15;
}

// A gain between two scales: y = x * mul / 2^shift, mul below 2^14, so that x up to 2^16 fits in 32 bit.
struct Gain {
  int32_t mul = 0;
  int32_t shift = 15;
  bool valid = false;   // false: the ratio is too large or too small for these ranges
};
// the gain num / den (both positive, any size), with the most bits that fit; shift between min_shift and 30
Gain makeGain(int64_t num, int64_t den, int min_shift = 1);
static inline int32_t applyGain(const Gain& g, int32_t x) {
  IFOC_RANGE(absOf(x) <= 65536);
  return (x * g.mul + (1 << (g.shift - 1))) >> g.shift;
}
// same for any 32 bit x, 64 bit result (slow loop only)
static inline int64_t applyGainWide(const Gain& g, int32_t x) {
  return ((int64_t)x * g.mul + ((int64_t)1 << (g.shift - 1))) >> g.shift;
}
static inline int64_t limitWide(int64_t x, int64_t lim) { return x > lim ? lim : x < -lim ? -lim : x; }

// sine and cosine from one table of a quarter turn, 1024 points per turn, no interpolation (0.18 deg at worst)
extern const int16_t SINE_QUARTER[257];
static inline q15_t sineOf(angle_t a) {
  const uint32_t i = (a >> 6) & 511;                      // position in the half turn, 0..511
  const q15_t v = SINE_QUARTER[i <= 256 ? i : 512 - i];
  return a & 0x8000 ? -v : v;
}
static inline q15_t cosineOf(angle_t a) { return sineOf((angle_t)(a + 16384)); }

}  // namespace ifoc
