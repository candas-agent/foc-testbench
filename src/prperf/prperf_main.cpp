/**
 * Cost on the target (STM32F103, 64 MHz, soft float) of two upstream PRs, NO PERIPHERAL (no PWM, ADC or pin):
 *   simplefoc/Arduino-FOC#583 (_atan2(0, 0) = 0, simplefoc-work #56) and #524 (_sin / _cos of a negative angle, #9).
 *  1. Cycles per call (DWT, interrupts off, same inputs for every variant): _atan2 dev / #583 / our fix A,
 *     _sin and _cos dev / #524 on angles in [0, 2pi) (what the library passes today) and in [-2pi, 0).
 *  2. On-target results: #583 vs dev bit for bit (200 000 random finite floats), #524 vs dev bit for bit on
 *     [0, 2000) rad, and #524 / dev max error against sinf / cosf on [-100, 0).
 * Results in the global `prperf`, read with tools/prperf_read.py (pyOCD).
 */
#include <Arduino.h>
#include <SimpleFOC.h>
#include <math.h>

float atan2_pr583(float y, float x);
float atan2_fixA(float y, float x);
float sin_pr524(float a);
float cos_pr524(float a);

struct PrPerf {
  uint32_t magic, state;                    // state 0 running, 1 done
  uint32_t atan_min[3], atan_mean[3];       // dev, #583, fix A
  uint32_t atan00[3];                       // (0, 0) call
  uint32_t sin_min[2], sin_mean[2];         // dev, #524, angles [0, 2pi)
  uint32_t cos_min[2], cos_mean[2];
  uint32_t sinneg_mean[2], cosneg_mean[2];  // angles [-2pi, 0)
  uint32_t atan_cases, atan_diff, atan_nan_dev, atan_nan_pr;
  uint32_t sc_cases, sin_diff, cos_diff;    // #524 vs dev on [0, 2000) rad
  float err_sin_neg[2], err_cos_neg[2];     // max |error| on [-100, 0): dev, #524
  float err_sin_pos[2];                     // max |error| on [0, 100)
} prperf = {0x5E2F0583u, 0};

static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }

static uint32_t rng = 1;
static uint32_t rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static bool same(float a, float b) { return memcmp(&a, &b, 4) == 0; }

#define N_IN 256
static float in_y[N_IN], in_x[N_IN], in_a[N_IN], in_n[N_IN];
static volatile float sink;
static uint32_t empty_cost;

typedef float (*F2)(float, float);
typedef float (*F1)(float);

static void time2(F2 fn, uint32_t* mn_out, uint32_t* mean_out, uint32_t* c00) {
  uint32_t mn = 0xFFFFFFFFu, sum = 0;
  __disable_irq();
  for (int i = 0; i < N_IN; i++) {
    float y = in_y[i], x = in_x[i];
    uint32_t t0 = cycles();
    sink = fn(y, x);
    uint32_t t = cycles() - t0 - empty_cost;
    if (t < mn) mn = t;
    sum += t;
  }
  uint32_t t0 = cycles();
  sink = fn(0.0f, 0.0f);
  *c00 = cycles() - t0 - empty_cost;
  __enable_irq();
  *mn_out = mn; *mean_out = sum / N_IN;
}

static void time1(F1 fn, const float* in, uint32_t* mn_out, uint32_t* mean_out) {
  uint32_t mn = 0xFFFFFFFFu, sum = 0;
  __disable_irq();
  for (int i = 0; i < N_IN; i++) {
    float a = in[i];
    uint32_t t0 = cycles();
    sink = fn(a);
    uint32_t t = cycles() - t0 - empty_cost;
    if (t < mn) mn = t;
    sum += t;
  }
  __enable_irq();
  if (mn_out) *mn_out = mn;
  *mean_out = sum / N_IN;
}

static float rnd_finite() {  // finite float, random sign, exponent 1..254 or zero
  uint32_t b = rnd() & 0x807FFFFFu;
  uint32_t e = rnd() % 256;
  if (e == 255) e = 0;
  b |= e << 23;
  float f; memcpy(&f, &b, 4); return f;
}

void setup() {
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);  // DEMCR.TRCENA
  *(volatile uint32_t*)0xE0001004 = 0;
  *(volatile uint32_t*)0xE0001000 |= 1u;          // DWT_CYCCNT on
  empty_cost = 0xFFFFFFFFu;
  for (int i = 0; i < 32; i++) { uint32_t t0 = cycles(); uint32_t t = cycles() - t0; if (t < empty_cost) empty_cost = t; }

  // inputs: unit vectors scaled 0.01 .. 10 (all quadrants); angles spread on [0, 2pi) and [-2pi, 0)
  for (int i = 0; i < N_IN; i++) {
    float ang = (float)i * (_2PI / N_IN) - _PI, mag = 0.01f + 10.0f * (float)(rnd() % 1000) / 1000.0f;
    in_y[i] = mag * sinf(ang); in_x[i] = mag * cosf(ang);
    in_a[i] = (float)((i * 97) % N_IN) * (_2PI / N_IN);
    in_n[i] = -in_a[i] - 0.001f;
  }

  // 1. cycles
  time2(_atan2, &prperf.atan_min[0], &prperf.atan_mean[0], &prperf.atan00[0]);
  time2(atan2_pr583, &prperf.atan_min[1], &prperf.atan_mean[1], &prperf.atan00[1]);
  time2(atan2_fixA, &prperf.atan_min[2], &prperf.atan_mean[2], &prperf.atan00[2]);
  time1(_sin, in_a, &prperf.sin_min[0], &prperf.sin_mean[0]);
  time1(sin_pr524, in_a, &prperf.sin_min[1], &prperf.sin_mean[1]);
  time1(_cos, in_a, &prperf.cos_min[0], &prperf.cos_mean[0]);
  time1(cos_pr524, in_a, &prperf.cos_min[1], &prperf.cos_mean[1]);
  time1(_sin, in_n, nullptr, &prperf.sinneg_mean[0]);
  time1(sin_pr524, in_n, nullptr, &prperf.sinneg_mean[1]);
  time1(_cos, in_n, nullptr, &prperf.cosneg_mean[0]);
  time1(cos_pr524, in_n, nullptr, &prperf.cosneg_mean[1]);

  // 2. results on the target
  for (uint32_t n = 0; n < 200000; n++) {
    float y = rnd_finite(), x = rnd_finite();
    if (n % 7 == 0) x = y;
    if (n % 11 == 0) x = -y;
    float d = _atan2(y, x), p = atan2_pr583(y, x);
    prperf.atan_cases++;
    if (isnan(d)) { prperf.atan_nan_dev++; continue; }
    if (isnan(p)) prperf.atan_nan_pr++;
    if (!same(d, p)) prperf.atan_diff++;
  }
  for (uint32_t k = 0; k < 200000; k++) {
    float a = (float)k * 0.01f;  // [0, 2000) rad
    prperf.sc_cases++;
    if (!same(_sin(a), sin_pr524(a))) prperf.sin_diff++;
    if (!same(_cos(a), cos_pr524(a))) prperf.cos_diff++;
  }
  for (uint32_t k = 1; k <= 20000; k++) {
    float a = -(float)k * 0.005f, b = -a;  // [-100, 0) and (0, 100]
    float sn = sinf(a), cn = cosf(a), sp = sinf(b);
    float e;
    e = fabsf(_sin(a) - sn);      if (e > prperf.err_sin_neg[0]) prperf.err_sin_neg[0] = e;
    e = fabsf(sin_pr524(a) - sn); if (e > prperf.err_sin_neg[1]) prperf.err_sin_neg[1] = e;
    e = fabsf(_cos(a) - cn);      if (e > prperf.err_cos_neg[0]) prperf.err_cos_neg[0] = e;
    e = fabsf(cos_pr524(a) - cn); if (e > prperf.err_cos_neg[1]) prperf.err_cos_neg[1] = e;
    e = fabsf(_sin(b) - sp);      if (e > prperf.err_sin_pos[0]) prperf.err_sin_pos[0] = e;
    e = fabsf(sin_pr524(b) - sp); if (e > prperf.err_sin_pos[1]) prperf.err_sin_pos[1] = e;
  }
  prperf.state = 1;
}

void loop() {}
