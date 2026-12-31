/**
 * Time of src/motorid (the board measures its own motor, Candas1/simplefoc-work#139) on a board, calculation only.
 * NO PERIPHERAL: no PWM, ADC or pin is configured, the motor cannot move. The currents and Halls come from a small wheel
 * model calculated on the board between the timed calls, so the whole test (about 3.4 s) runs, slower than real time.
 * Counted apart: mid_period (PWM interrupt), mid_poll (main loop), mid_finish (once). Not counted: ADC, timer and
 * interrupt entry. Results in the global `mid_cost`, read by tools/motorid_cost_read.py.
 * The same file built on a PC (MID_COST_HOST, test_native/motorid/build.sh) prints the check sum and the values found.
 */
#include "../motorid/motor_id.h"
#include "../motorid/leg_loss.h"
#ifdef MID_COST_HOST
#include <cstdio>
static inline uint32_t cycles() { return 0; }
static inline void irqOff() {}
static inline void irqOn() {}
static const uint32_t SystemCoreClock = 0;
#else
#include <Arduino.h>
static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }  // DWT_CYCCNT
static inline void irqOff() { noInterrupts(); }
static inline void irqOn() { interrupts(); }
#endif

#define COST_MAGIC 0x31DC0571u
#define N_STILL 34240   // SETTLE + STILL + 2 PULSE of motor_id.c
struct Results {
  uint32_t magic, state, cpu_hz, end;          // state 1: running, 5: done; end: what mid_period / mid_finish returned
  uint32_t still_mean, still_max;              // mid_period, wheel held still [cycles]
  uint32_t free_mean, free_max;                // mid_period, free wheel
  uint32_t poll_mean, poll_max, poll_periods;  // mid_poll: per period of the free wheel test, longest call and the periods it treated
  uint32_t finish, sum;                        // mid_finish; check sum of the compare values
  mid_result found;
} mid_cost;

// sine without the C library, to calculate the same bits on the board and on the PC
static float sine(float x) {                   // x in turns, any sign
  x -= (float)(int32_t)x; if (x < 0) x += 1.f;
  float s = 1.f; if (x >= .5f) { x -= .5f; s = -1.f; }
  float y = x * (.5f - x);                     // Bhaskara: 16 y / (1.25 - 4 y), y = x (1/2 - x) with x in turns, scaled
  return s * 16.f * y * 4.f / (5.f - 16.f * y);
}
static const float TS = 62.5e-6f, VBUS = 26.f, R = .198f, L = .43e-3f, FLUX = .0214f, DEAD = .8e-6f, J = .0057f, TC = .177f;
static float ia, ib, turn = .3f, w;            // stationary axes; electrical turns; mechanical speed
static uint32_t seed = 12345;
static int32_t noise() { seed = seed * 1664525u + 1013904223u; return (int32_t)((seed >> 24) & 63) - 32; }   // 1/512 A, about +-0.06 A

static void wheel(const int32_t duty[3]) {
  const float pa = ia, pb = -.5f * ia + .8660254f * ib, pc = -pa - pb, d = duty[0] | duty[1] | duty[2] ? DEAD / TS : 0;   // no switching, no loss
  const float va = VBUS * ((float)duty[0] / 32768.f - (pa > 0 ? d : -d)), vb = VBUS * ((float)duty[1] / 32768.f - (pb > 0 ? d : -d)),
              vc = VBUS * ((float)duty[2] / 32768.f - (pc > 0 ? d : -d));
  const float ua = (2.f * va - vb - vc) / 3.f, ub = (vb - vc) * .57735027f, s = sine(turn), c = sine(turn + .25f), we = w * 15.f;
  ia += TS / L * (ua - R * ia + we * FLUX * s);
  ib += TS / L * (ub - R * ib - we * FLUX * c);
  const float torque = 1.5f * 15.f * FLUX * (ib * c - ia * s);
  float f = w > .05f ? TC : w < -.05f ? -TC : TC * w * 20.f;
  w += TS / J * (torque - f);
  turn += we * TS * .15915494f; if (turn >= 1.f) turn -= 1.f; if (turn < 0) turn += 1.f;
}

#ifdef MID_COST_LOSS
struct { uint32_t state, mean, max, finish; loss_result found; } loss_cost;   // state 5: done; loss_period and loss_finish [cycles]
static float lost(float i) { return i > 0 ? .6f * i / (i + .06f) : .4f * i / (.4f - i); }
static void lossCost(uint32_t empty) {        // wheel held still: each leg is a resistance and the loss above
  loss_config c = {}; c.kp = 20270; c.ki = 491; c.level = 1536; c.trip = 4096; c.sensed = 3; c.r[0] = c.r[1] = c.r[2] = R;
  loss_start(&c); int32_t duty[3] = {16384, 16384, 16384}; int open = -1, st; float a = 0, b = 0; uint64_t total = 0; uint32_t n = 0;
  for (;; n++) {
    int32_t i[3] = {(int32_t)(a * 512.f) + noise(), (int32_t)(b * 512.f) + noise(), 0};
    irqOff(); const uint32_t t0 = cycles(); st = loss_period(i, duty, &open); const uint32_t t = cycles() - t0 - empty; irqOn();
    if (st != LOSS_BUSY) break;
    total += t; if (t > loss_cost.max) loss_cost.max = t;
    const float cc = -a - b; float u[3] = {VBUS * duty[0] / 32768.f - R * a - lost(a), VBUS * duty[1] / 32768.f - R * b - lost(b), VBUS * duty[2] / 32768.f - R * cc - lost(cc)};
    if (open == 0) a = 0, b += TS / L * (u[1] - u[2]) / 2; else if (open == 1) b = 0, a += TS / L * (u[0] - u[2]) / 2;
    else if (open == 2) a += TS / L * (u[0] - u[1]) / 2, b = -a; else { const float m = (u[0] + u[1] + u[2]) / 3; a += TS / L * (u[0] - m); b += TS / L * (u[1] - m); }
  }
  if (n) loss_cost.mean = (uint32_t)(total / n);
  if (st == LOSS_DONE) { irqOff(); const uint32_t t0 = cycles(); st = loss_finish(VBUS, &loss_cost.found); loss_cost.finish = cycles() - t0 - empty; irqOn(); }
  loss_cost.state = st == LOSS_DONE ? 5 : 100 + st;
}
#endif

void setup() {
#ifndef MID_COST_HOST
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);  // DEMCR.TRCENA
  *(volatile uint32_t*)0xE0001004 = 0;
  *(volatile uint32_t*)0xE0001000 |= 1u;          // DWT_CYCCNT on
#endif
  Results& r = mid_cost;
  r.magic = COST_MAGIC; r.state = 1; r.cpu_hz = SystemCoreClock;
  uint32_t empty = 0xFFFFFFFFu;
  for (int i = 0; i < 32; i++) { const uint32_t t0 = cycles(), t = cycles() - t0; if (t < empty) empty = t; }
  mid_config c = {};
  c.kp = 20270; c.ki = 491; c.level = 1536; c.trip = 4096; c.late = 32768; c.noise = 341 * 3 / 2; c.vbus = VBUS; c.pole_pairs = 15;
  static const int32_t lower[8] = {-1, 10923, 32768, 21845, 54613, 0, 43691, -1};
  for (int p = 0; p < 8; p++) c.hall_lower[p] = lower[p];
  mid_start(&c);
  int32_t applied[3] = {16384, 16384, 16384};
  uint64_t still = 0, turning = 0, poll = 0; uint32_t n = 0, last = N_STILL; int st;
  for (;; n++) {
    const float x = turn; const uint32_t h = (x < .5f ? 1 : 0) | (x >= .33333333f && x < .83333333f ? 2 : 0) | (x >= .66666667f || x < .16666667f ? 4 : 0);
    int32_t i[3], duty[3]; static uint32_t before;
    i[0] = (int32_t)(ia * 512.f) + noise(); i[1] = (int32_t)((-.5f * ia + .8660254f * ib) * 512.f) + noise(); i[2] = -i[0] - i[1];
    irqOff(); uint32_t t0 = cycles(); st = mid_period(i, h, duty); uint32_t t = cycles() - t0 - empty; irqOn();
    if (st != MID_BUSY) break;
    if (n < N_STILL) { still += t; if (t > r.still_max) r.still_max = t; }
    else { turning += t; if (t > r.free_max) r.free_max = t; }
    irqOff(); t0 = cycles(); mid_poll(); t = cycles() - t0 - empty; irqOn();
    if (n >= N_STILL) poll += t;
    if (h != before) { if (t > r.poll_max) { r.poll_max = t; r.poll_periods = n - last; } last = n; before = h; }
    wheel(applied);
    for (int p = 0; p < 3; p++) { applied[p] = duty[p]; r.sum = r.sum * 31 + (uint32_t)duty[p]; }
  }
  r.still_mean = (uint32_t)(still / N_STILL);
  if (n > N_STILL) { r.free_mean = (uint32_t)(turning / (n - N_STILL)); r.poll_mean = (uint32_t)(poll / (n - N_STILL)); }
  if (st == MID_DONE) { irqOff(); const uint32_t t0 = cycles(); st = mid_finish(TS, &r.found); r.finish = cycles() - t0 - empty; irqOn(); }
#ifdef MID_COST_LOSS
  lossCost(empty);
#endif
  r.end = (uint32_t)st; r.state = 5;
}
void loop() {}

#ifdef MID_COST_HOST
int main() {
  setup(); const mid_result& f = mid_cost.found;
  std::printf("0x%08x end %u R %.5f Lq %.4f Ld %.4f mH flux %.5f dead %.3f us (A %.3f B %.3f C %.3f) Halls %.2f %.2f %.2f\n", (unsigned)mid_cost.sum, (unsigned)mid_cost.end, f.r, f.lq * 1e3, f.ld * 1e3,
              f.flux, f.dead * 1e6, f.phase[0] * 1e6, f.phase[1] * 1e6, f.phase[2] * 1e6, f.hall[0], f.hall[1], f.hall[2]);
#ifdef MID_COST_LOSS
  const loss_result& q = loss_cost.found; std::printf("loss: state %u, half %.3f %.3f A (true 0.060 0.400), height %.3f %.3f %.3f V (0.600), ratio %.3f (0.667), rms %.1f mV\n", (unsigned)loss_cost.state, q.half[0], q.half[1], q.height[0], q.height[1], q.height[2], q.ratio, 1e3 * q.rms);
#endif
  return mid_cost.end == MID_DONE ? 0 : 1;
}
#endif
