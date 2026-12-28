// Lighter versions of the current loop of SimpleFOC (loopFOC in foc_current + SVPWM, 2 current sensors), to compare with
// the library: cost on a board without FPU (src/fastmath, env fastmath_f103) and precision in the simulator
// (Arduino-FOC-sim, sketches/fastmath). The same file is compiled on both sides. Bench study only, not a library change.
//   FastFloat<false>  same formulas as dev, regrouped: one sine/cosine, one dt, one division, inverse Park and SVPWM merged
//   FastFloat<true>   + sine and cosine from one table index, float bit tricks (compare, constrain), SVPWM in integers
//   FastFixed         integers from the ADC codes to the timer ticks; floats only for the target and the sensor angle
#pragma once
#include <SimpleFOC.h>
#include <string.h>

namespace fast {

// ---------- bits of a float (IEEE 754: sign, exponent, mantissa)
static inline int32_t bitsOf(float f) { int32_t i; memcpy(&i, &f, 4); return i; }
static inline float ofBits(int32_t i) { float f; memcpy(&f, &i, 4); return f; }
// integer with the same order as the float (NaN excluded), so that floats are compared as integers
static inline int32_t key(float f) { int32_t i = bitsOf(f); return i ^ ((i >> 31) & 0x7FFFFFFF); }
static inline float absBits(float f) { return ofBits(bitsOf(f) & 0x7FFFFFFF); }
static inline float constrainBits(float x, float lo, float hi) {
  const int32_t k = key(x);
  return k < key(lo) ? lo : k > key(hi) ? hi : x;
}
// x limited to [-lim, lim], lim >= 0: one comparison without the sign
static inline float limitBits(float x, float lim) {
  const int32_t i = bitsOf(x), l = bitsOf(lim);
  return (i & 0x7FFFFFFF) > l ? ofBits(l | (i & (int32_t)0x80000000)) : x;
}
// x * 2^n on the exponent; 0 and results too small give 0 (no overflow check)
static inline float scale2(float x, int n) {
  const int32_t i = bitsOf(x);
  const int e = ((i >> 23) & 0xFF) + n;
  return e <= n || e <= 0 ? 0.0f : ofBits(i + n * (1 << 23));
}

// ---------- sine and cosine. phase: 65536 = one turn
extern const int16_t SINE_Q15[65];  // quarter of a turn, 32767 = 1
static inline int32_t sineQ15(uint32_t phase) {
  uint32_t p = phase & 0x7FFF;
  if (p > 0x4000) p = 0x8000 - p;
  const uint32_t i = p >> 8;
  const int32_t a = SINE_Q15[i];
  const int32_t v = i < 64 ? a + (((SINE_Q15[i + 1] - a) * (int32_t)(p & 0xFF) + 128) >> 8) : a;
  return phase & 0x8000 ? -v : v;
}
static inline uint32_t phaseOf(float a) { return (uint32_t)(int32_t)(a * (65536.0f / _2PI)); }

void sincosTable(float a, float* s, float* c);     // one index for both
void sincosTableBits(float a, float* s, float* c); // + scaling on the exponent
void sincosPoly(float a, float* s, float* c);      // polynomials, no table
void sincosFixed(uint32_t phase, int32_t* s, int32_t* c);
// sine and cosine turned by a small angle d (no table, no absolute angle: it drifts, see the README of the results)
struct Rotation {
  float s = 0, c = 1;
  void turn(float d);          // second order, modulus brought back to 1
};

float atan2Bits(float y, float x);     // polynomial of dev, comparisons on the bits
float atan2Small(float y, float x);    // second order polynomial, comparisons on the bits
int32_t atan2Fixed(int32_t y, int32_t x);  // 65536 = one turn, |x|, |y| < 2^15
float normalizeFast(float a);          // [0, 2pi], no fmodf
float sqrtNewton(float x);             // _sqrtApprox + one Newton step

// ---------- current loop
struct Hw {
  virtual void raw(int32_t* a, int32_t* b) = 0;                  // ADC codes of the phases A and B
  virtual void ticks(int32_t a, int32_t b, int32_t c) = 0;       // timer compare values, 0 .. arr
  // electrical position without float, 65536 = one electrical turn, before direction and zero; false: not available
  virtual bool phase(uint32_t*) { return false; }
  virtual int halls() { return 0; }                              // levels of the three hall sensors, bits A B C
  float offset_a = 0, offset_b = 0;   // [codes]
  float amps_a = 1, amps_b = 1;       // [A / code]
  int32_t arr = 2000;                 // compare value of 100 %
};

// SVPWM (midpoint clamp) in integers. al: alpha, bt: beta x sqrt 3, top: driver limit, all in ticks x 16
void svpwmTicks(Hw* hw, int32_t al, int32_t bt, int32_t top);

struct FastMotor : BLDCMotor {
  FastMotor(int pp) : BLDCMotor(pp) {}
  Hw* hw = nullptr;
  uint32_t dt_fixed = 0;              // [us] tests: used instead of the clock
  uint32_t last_us = 0;
  uint32_t elapsed() {
    if (dt_fixed) return dt_fixed;
    const uint32_t now = _micros(), d = now - last_us;
    last_us = now;
    return d;
  }
  virtual void config() = 0;          // after any change of a gain, limit or bus voltage
  virtual void restart() = 0;
};

template <bool BITS> struct FastFloat : FastMotor {
  FastFloat(int pp) : FastMotor(pp) {}
  float ticks_per_volt = 0, el = 0;
  int32_t top16 = 0;
  float iq = 0, id = 0, eq = 0, ed = 0, sq = 0, sd = 0;
  void restart() override { iq = id = eq = ed = sq = sd = 0; last_us = _micros(); }
  void config() override {
    ticks_per_volt = hw->arr / driver->voltage_power_supply;
    el = (float)(sensor_direction * pole_pairs);
    top16 = (int32_t)(driver->voltage_limit * ticks_per_volt * 16.0f);
  }
  static inline float limit(float x, float l) { return BITS ? limitBits(x, l) : _constrain(x, -l, l); }

  void loopFOC() override {
    sensor->update();
    if (!enabled) return;
    const uint32_t us = elapsed();
    if (us > 300000u) { restart(); return; }
    const float dt = us * 1e-6f;

    float s, c;
    if (BITS) {
      electrical_angle = el * sensor->getMechanicalAngle() - zero_electric_angle;  // any turn: the table index wraps
      sincosTableBits(electrical_angle, &s, &c);
    } else {
      electrical_angle = electricalAngle();
      _sincos(electrical_angle, &s, &c);
    }
    // currents, Clarke, Park
    int32_t ra, rb;
    hw->raw(&ra, &rb);
    const float ia = (ra - hw->offset_a) * hw->amps_a, ib = (rb - hw->offset_b) * hw->amps_b;
    const float be = (ia + ib + ib) * _1_SQRT3;
    // filters: y += dt / (Tf + dt) (x - y), the same coefficient for both
    const float k = dt / (LPF_current_q.Tf + dt);
    iq += k * (be * c - ia * s - iq);
    id += k * (ia * c + be * s - id);
    // PI, the same gains for both, no derivative, no ramp
    const float e_q = limit(current_sp, current_limit) - iq, e_d = -id;
    const float ki = PID_current_q.I * 0.5f * dt, lim = PID_current_q.limit;
    sq = limit(sq + ki * (e_q + eq), lim);
    sd = limit(sd + ki * (e_d + ed), lim);
    eq = e_q; ed = e_d;
    const float uq = limit(PID_current_q.P * e_q + sq, lim), ud = limit(PID_current_q.P * e_d + sd, lim);
    current.q = iq; current.d = id; voltage.q = uq; voltage.d = ud;

    // inverse Park directly in timer ticks, then SVPWM (midpoint clamp)
    const float k2 = ticks_per_volt;
    const float al = (ud * c - uq * s) * k2, bt = (ud * s + uq * c) * k2;
    if (BITS) {
      svpwmTicks(hw, (int32_t)(al * 16.0f), (int32_t)(bt * (16.0f * _SQRT3)), top16);
    } else {
      const float h = 0.5f * al, g = _SQRT3_2 * bt;
      const float a = al, b = g - h, d = -h - g;
      const float top = driver->voltage_limit * k2;
      const float lo = min(a, min(b, d)), hi = max(a, max(b, d));
      const float m = 0.5f * (top - lo - hi);
      hw->ticks((int32_t)_constrain(a + m, 0, top), (int32_t)_constrain(b + m, 0, top), (int32_t)_constrain(d + m, 0, top));
    }
  }
};

// Hall position and speed in integers, counted in control periods (fixed rate), the position interpolated between two
// edges with the speed of the last sector. 65536 = one electrical turn.
struct HallEstimator {
  static const int32_t SECTOR = 10923, STOPPED = 2000;  // [periods] without an edge: no interpolation
  int32_t sector = 0, count = 0, dir = 0;
  int32_t speed = 0;                             // [phase / period x 256], signed
  uint32_t step(int code) {
    static const int8_t OF_CODE[8] = {-1, 0, 2, 1, 4, 5, 3, -1};
    const int32_t s = OF_CODE[code & 7];
    if (s >= 0 && s != sector) {
      int32_t d = s - sector;
      if (d > 3) d -= 6; else if (d < -3) d += 6;
      dir = d > 0 ? 1 : -1;
      speed = dir * (SECTOR << 8) / (count + 1);  // the period of the edge counts too
      sector = s; count = 0;
    } else if (count < STOPPED) {
      count++;
    } else {
      speed = 0;
    }
    if (speed == 0) return (uint32_t)(sector * SECTOR + SECTOR / 2);
    int32_t f = (count * (speed < 0 ? -speed : speed)) >> 8;
    if (f > SECTOR) f = SECTOR;
    return (uint32_t)(sector * SECTOR + (dir > 0 ? f : SECTOR - f));
  }
};

struct FastFixed : FastMotor {
  FastFixed(int pp) : FastMotor(pp) {}
  static const int CU = 2;                       // currents: ADC codes of phase A x 4
  int32_t off_a, off_b, gain_b, sign_a;          // offsets x 4, gain of B relative to A x 16384
  int32_t dir, zero;
  float el_ph, sp_k;
  int32_t sp_max, tf16, kp, ki, lim, top;
  int32_t iq = 0, id = 0, eq = 0, ed = 0, sq = 0, sd = 0;
  bool int_angle = false;                        // position from Hw::phase(), no float
  HallEstimator* est = nullptr;                  // position from Hw::halls(), interpolated, and speed; no float
  bool range_ok = false;                         // the gains fit in the integers
  void restart() override { iq = id = eq = ed = sq = sd = 0; last_us = _micros(); }
  void config() override;
  void loopFOC() override;
  void publish();                                // currents and voltages in A and V, when somebody reads them
};

}  // namespace fast
