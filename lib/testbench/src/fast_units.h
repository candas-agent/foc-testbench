// Scales, integer arithmetic and interfaces shared by the fast components (simplefoc-work #134, exploration):
// FastDriver6PWM, FastLowsideCurrentSense, FastHallSensor, FastBLDCMotor. Each one alone works with the unmodified classes
// of SimpleFOC, in volts, amperes and radians. Together they exchange integers through the three interfaces below.
//   angle     65536 = one electrical turn (uint16_t, wraps by itself)
//   raw16     current, 16 = one ADC step (what the current sense gives)
//   current   8 = one ADC step of phase A, |i| <= 16383
//   voltage   2^shift = one timer tick of duty, 100 % <= 16384 (shift 3 for a period of 2000 ticks)
// The conversions from and to physical units are in FastUnits: used when a setting changes and to display, not in the fast loop.
// Ranges and Gain after src/intfoc/fixed.h (branch claude/project-thread-d4txu6). On a PC, -DFAST_CHECK verifies the ranges.
#pragma once
#include <SimpleFOC.h>
#ifdef FAST_CHECK
#include <assert.h>
#define FAST_RANGE(cond) assert(cond)
#else
#define FAST_RANGE(cond) ((void)0)
#endif

namespace fastfoc {

// ---------- what the components offer to a motor that calculates in integers
struct TicksOutput {      // driver
  virtual bool ticksReady() const = 0;
  virtual int32_t periodTicks() const = 0;             // compare value of 100 %
  virtual void setTicks(int32_t a, int32_t b, int32_t c) = 0;
  virtual void refreshLimits() = 0;                    // after a change of the supply voltage or of the voltage limit
};
struct RawCurrents {      // current sense, phases A and B
  virtual bool rawReady() const = 0;
  virtual void readRaw16(int32_t* a, int32_t* b) const = 0;
  virtual float ampsPerRaw16(int phase) const = 0;     // sign included
  virtual bool refreshCalibration() = 0;               // true: a zero or a gain has changed
};
struct IntegerAngle {     // position sensor
  virtual uint16_t electricalPosition() = 0;           // called once per fast loop, before the direction and the zero of the motor
  virtual void setPeriod(float seconds) = 0;           // time between two calls
};

// ---------- integer arithmetic, 32 bit
static inline int32_t absOf(int32_t x) { return x < 0 ? -x : x; }
static inline int32_t limit(int32_t x, int32_t lim) { return x > lim ? lim : x < -lim ? -lim : x; }
// x * q / 32768, rounded. |x| < 65536, |q| <= 32768
static inline int32_t mulQ15(int32_t x, int32_t q) { FAST_RANGE(absOf(x) < 65536 && absOf(q) <= 32768); return (x * q + 16384) >> 15; }
// (x p + y q) / 32768, rounded: one axis of a rotation by (cosine, sine), length of (x, y) < 32768 x sqrt(2)
static inline int32_t dotQ15(int32_t x, int32_t p, int32_t y, int32_t q) {
  FAST_RANGE((int64_t)x * x + (int64_t)y * y < 2147000000);
  return (x * p + y * q + 16384) >> 15;
}
// y = x * mul / 2^shift, rounded; mul < 2^bits
struct Gain {
  int32_t mul = 0, shift = 1;
  int32_t operator()(int32_t x) const { FAST_RANGE((int64_t)absOf(x) * mul < 2147000000); return (x * mul + (1 << (shift - 1))) >> shift; }
};
// false: the gain is negative, not a number, or too large for the range
static inline bool makeGain(float g, int bits, Gain* out) {
  *out = Gain();
  if (!(g >= 0) || g >= (float)(1 << (bits - 1))) return false;
  if (g == 0) return true;
  int shift = 0;
  while (shift < 30 && g < (float)(1 << (bits - 1))) { g *= 2; shift++; }
  out->mul = (int32_t)(g + 0.5f);
  if (out->mul >= (1 << bits)) out->mul = (1 << bits) - 1;
  out->shift = shift;
  return shift >= 1;
}
// quarter of a turn, 32767 = 1, interpolated
static const int16_t SINE[65] = {
  0, 804, 1608, 2411, 3212, 4011, 4808, 5602, 6393, 7180, 7962, 8740, 9512, 10279, 11039, 11793, 12540, 13279, 14010, 14733, 15447,
  16151, 16846, 17531, 18205, 18868, 19520, 20160, 20788, 21403, 22006, 22595, 23170, 23732, 24279, 24812, 25330, 25833, 26320, 26791,
  27246, 27684, 28106, 28511, 28899, 29269, 29622, 29957, 30274, 30572, 30853, 31114, 31357, 31581, 31786, 31972, 32138, 32286, 32413,
  32522, 32610, 32679, 32729, 32758, 32767};
static inline int32_t sineOf(uint16_t a) {
  uint32_t p = a & 0x7FFF;
  if (p > 0x4000) p = 0x8000 - p;
  const uint32_t i = p >> 8;
  const int32_t v = i < 64 ? SINE[i] + (((SINE[i + 1] - SINE[i]) * (int32_t)(p & 0xFF) + 128) >> 8) : SINE[64];
  return a & 0x8000 ? -v : v;
}
static inline int32_t cosineOf(uint16_t a) { return sineOf((uint16_t)(a + 0x4000)); }

// ---------- conversions, only at the borders
struct FastUnits {
  float amps = 1;          // [A] of one current unit
  float volts = 1;         // [V] of one voltage unit
  float amps_inv = 1, volts_inv = 1;
  int32_t volt_shift = 3;  // voltage unit = 1 tick / 2^volt_shift

  static int32_t rounded(float x) { return (int32_t)(x < 0 ? x - 0.5f : x + 0.5f); }
  // false: these values do not give usable scales
  bool set(float amps_per_raw16, int32_t period, float supply) {
    if (!(supply > 0) || period < 16 || period > 16384 || amps_per_raw16 == 0) return false;
    volt_shift = 3;
    while ((period << volt_shift) > 16384) volt_shift--;
    volts = supply / (period << volt_shift);
    amps = 2 * fabsf(amps_per_raw16);
    volts_inv = 1 / volts; amps_inv = 1 / amps;
    return true;
  }
  // limited to +-most
  int32_t fromAmps(float a, int32_t most = 16383) const { return bounded(a * amps_inv, most); }
  int32_t fromVolts(float v, int32_t most = 16384) const { return bounded(v * volts_inv, most); }
  float toAmps(int32_t i) const { return i * amps; }
  float toVolts(int32_t u) const { return u * volts; }
  static uint16_t fromRadians(float a) { return (uint16_t)rounded(a * (65536.0f / _2PI)); }  // |a| < 200000
  static float toRadians(uint16_t a) { return a * (_2PI / 65536.0f); }
 private:
  static int32_t bounded(float x, int32_t most) { return x >= most ? most : x <= -most ? -most : rounded(x); }
};

}  // namespace fastfoc
