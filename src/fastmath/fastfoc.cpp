// See fastfoc.h
#include "fastfoc.h"

namespace fast {
const int16_t SINE_Q15[65] = {
  0, 804, 1608, 2411, 3212, 4011, 4808, 5602, 6393, 7180, 7962, 8740, 9512, 10279, 11039, 11793, 12540, 13279, 
  14010, 14733, 15447, 16151, 16846, 17531, 18205, 18868, 19520, 20160, 20788, 21403, 22006, 22595, 23170, 
  23732, 24279, 24812, 25330, 25833, 26320, 26791, 27246, 27684, 28106, 28511, 28899, 29269, 29622, 29957, 
  30274, 30572, 30853, 31114, 31357, 31581, 31786, 31972, 32138, 32286, 32413, 32522, 32610, 32679, 32729, 
  32758, 32767};

void sincosTable(float a, float* s, float* c) {
  const uint32_t p = phaseOf(a);
  *s = (1.0f / 32768.0f) * sineQ15(p);
  *c = (1.0f / 32768.0f) * sineQ15(p + 0x4000);
}
void sincosTableBits(float a, float* s, float* c) {
  const uint32_t p = phaseOf(a);
  *s = scale2((float)sineQ15(p), -15);
  *c = scale2((float)sineQ15(p + 0x4000), -15);
}
void sincosPoly(float a, float* s, float* c) {
  // nearest quarter of a turn, then sin and cos of the rest in [-pi/4, pi/4]
  const float q = a * (1 / _PI_2);
  const int32_t n = (int32_t)(q + (bitsOf(q) < 0 ? -0.5f : 0.5f));
  const float r = a - n * _PI_2, r2 = r * r;
  const float sn = r * (0.999995f + r2 * (-0.1666016f + r2 * 0.0081216f));
  const float cs = 0.99999f + r2 * (-0.4997081f + r2 * 0.0403985f);
  float ss = n & 1 ? cs : sn, cc = n & 1 ? sn : cs;
  if (n & 2) ss = -ss;
  if ((n + 1) & 2) cc = -cc;
  *s = ss; *c = cc;
}
void sincosFixed(uint32_t phase, int32_t* s, int32_t* c) {
  *s = sineQ15(phase);
  *c = sineQ15(phase + 0x4000);
}
void Rotation::turn(float d) {
  const float cd = 1.0f - 0.5f * d * d;
  const float s1 = s * cd + c * d, c1 = c * cd - s * d;
  const float g = 1.5f - 0.5f * (s1 * s1 + c1 * c1);  // 1 / modulus, first order
  s = s1 * g; c = c1 * g;
}

// octant: a = min / max, then the result put back in the right one
template <class F> static inline float atan2With(float y, float x, F poly) {
  const int32_t iy = bitsOf(y), ix = bitsOf(x), ay = iy & 0x7FFFFFFF, ax = ix & 0x7FFFFFFF;
  if (ax == 0 && ay == 0) return 0;
  const bool swap = ay > ax;
  float r = poly(swap ? ofBits(ax) / ofBits(ay) : ofBits(ay) / ofBits(ax));
  if (swap) r = _PI_2 - r;
  if (ix < 0) r = _PI - r;
  return ofBits(bitsOf(r) | (iy & (int32_t)0x80000000));
}
float atan2Bits(float y, float x) {
  return atan2With(y, x, [](float a) {
    const float s = a * a;
    return ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
  });
}
float atan2Small(float y, float x) {
  return atan2With(y, x, [](float a) { return a * (1.0584f - 0.273f * a); });
}
int32_t atan2Fixed(int32_t y, int32_t x) {
  const int32_t ay = y < 0 ? -y : y, ax = x < 0 ? -x : x;
  if (ax == 0 && ay == 0) return 0;
  const bool swap = ay > ax;
  const int32_t a = swap ? (ax << 15) / ay : (ay << 15) / ax, s = (a * a) >> 15;  // 32768 = 1
  // polynomial of dev / 2 pi x 65536, a in q15
  int32_t p = (((-485 * s) >> 15) + 1662);
  p = ((p * s) >> 15) - 3417;
  p = ((p * s) >> 15) + 10430;
  int32_t r = (p * a + 16384) >> 15;
  if (swap) r = 16384 - r;
  if (x < 0) r = 32768 - r;
  return y < 0 ? -r : r;
}
float normalizeFast(float a) {
  const float t = a * (1 / _2PI);
  int32_t n = (int32_t)t;
  if (bitsOf(t) < 0) n--;
  return a - n * _2PI;
}
float sqrtNewton(float x) {
  if (x <= 0) return 0;
  float y = ofBits(0x5f375a86 - (bitsOf(x) >> 1));
  y *= 1.5f - 0.5f * x * y * y;
  return x * y;
}

// ---------- integers
static inline int32_t mulShift(int32_t a, int32_t b, int n) { return (int32_t)(((int64_t)a * b + (1LL << (n - 1))) >> n); }
// a c + b d, sine or cosine in c and d
static inline int32_t dot(int32_t a, int32_t c, int32_t b, int32_t d, int n) {
  return (int32_t)(((int64_t)a * c + (int64_t)b * d + (1 << (n - 1))) >> n);
}
static inline int32_t lim32(int32_t x, int32_t l) { return x > l ? l : x < -l ? -l : x; }

void svpwmTicks(Hw* hw, int32_t al, int32_t bt, int32_t top) {
  const int32_t a = al, b = (bt - al) >> 1, c = (-bt - al) >> 1;
  int32_t lo = a, hi = a;
  if (b < lo) lo = b;
  if (b > hi) hi = b;
  if (c < lo) lo = c;
  if (c > hi) hi = c;
  const int32_t m = (top - lo - hi) >> 1;
  int32_t t[3] = {a + m, b + m, c + m};
  for (int i = 0; i < 3; i++) t[i] = t[i] < 0 ? 0 : t[i] > top ? top >> 4 : t[i] >> 4;
  hw->ticks(t[0], t[1], t[2]);
}

void FastFixed::config() {
  const float amps = fabsf(hw->amps_a) / (1 << CU);          // [A] of one current unit
  const float tpv = hw->arr / driver->voltage_power_supply;  // [ticks / V]; voltages: ticks x 4096
  off_a = (int32_t)(hw->offset_a * (1 << CU) + 0.5f);
  off_b = (int32_t)(hw->offset_b * (1 << CU) + 0.5f);
  sign_a = hw->amps_a < 0 ? -1 : 1;
  gain_b = (int32_t)(hw->amps_b / fabsf(hw->amps_a) * 16384.0f);
  dir = sensor_direction;
  zero = (int32_t)phaseOf(zero_electric_angle);
  el_ph = pole_pairs * (65536.0f / _2PI);
  sp_k = 16.0f / amps;                                       // errors: current units x 16
  sp_max = (int32_t)(current_limit * sp_k);
  tf16 = (int32_t)(LPF_current_q.Tf * 16e6f + 0.5f);         // [us / 16]
  const float g = amps / 16 * tpv * 4096.0f;                 // error x gain [V/A] -> voltage units
  const float fp = PID_current_q.P * g * 65536.0f, fi = PID_current_q.I * 0.5e-6f * g * 16777216.0f;
  const float fl = PID_current_q.limit * tpv * 4096.0f;
  kp = (int32_t)fp;
  ki = (int32_t)(fi + 0.5f);                                 // per us, x 2^24
  lim = (int32_t)fl;
  top = (int32_t)(driver->voltage_limit * tpv * 16.0f);
  range_ok = fp < 1e9f && fi < 2e6f && fi > 50 && fl < 1e8f && sp_max < (1 << 22);  // ki x 1000 us < 2^31
}

void FastFixed::loopFOC() {
  uint32_t ph;
  if (est) {
    ph = est->step(hw->halls());
  } else if (!(int_angle && hw->phase(&ph))) {
    sensor->update();
    if (!enabled) return;
    ph = (uint32_t)(int32_t)(sensor->getMechanicalAngle() * el_ph);
  }
  if (!enabled) return;
  uint32_t us = elapsed();
  if (us > 300000u) { restart(); return; }
  if (us > 1000u) us = 1000u;  // range of ki x us
  int32_t s, c;
  sincosFixed((dir < 0 ? -ph : ph) - zero, &s, &c);

  int32_t ra, rb;
  hw->raw(&ra, &rb);
  int32_t ia = ra * (1 << CU) - off_a;
  if (sign_a < 0) ia = -ia;
  const int32_t ib = ((rb * (1 << CU) - off_b) * gain_b + 8192) >> 14;
  const int32_t be = mulShift(ia + 2 * ib, 37837, 16);
  // filters, state x 4096
  const int32_t k = (int32_t)((us << 20) / (uint32_t)(tf16 + (us << 4)));
  iq += mulShift(dot(be, c, -ia, s, 3) - iq, k, 16);
  id += mulShift(dot(ia, c, be, s, 3) - id, k, 16);
  // PI
  const int32_t e_q = lim32((int32_t)(current_sp * sp_k), sp_max) - (iq >> 8), e_d = -(id >> 8);
  const int32_t kdt = ki * (int32_t)us;
  sq = lim32(sq + mulShift(kdt, e_q + eq, 24), lim);
  sd = lim32(sd + mulShift(kdt, e_d + ed, 24), lim);
  eq = e_q; ed = e_d;
  const int32_t uq = lim32(mulShift(kp, e_q, 16) + sq, lim) >> 8, ud = lim32(mulShift(kp, e_d, 16) + sd, lim) >> 8;
  svpwmTicks(hw, dot(ud, c, -uq, s, 15), mulShift(dot(ud, s, uq, c, 15), 113512, 16), top);
}

void FastFixed::publish() {
  const float amps = fabsf(hw->amps_a) / (1 << CU) / 4096;
  current.q = iq * amps; current.d = id * amps;
}
}  // namespace fast
