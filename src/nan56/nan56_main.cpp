/**
 * Candas1/simplefoc-work#56 on the target (STM32F103, soft float), NO PERIPHERAL: no PWM, no ADC, no pin.
 *  1. Cycles per call of the library _atan2 (dev) and of the two fixes (A: early return, B: FLT_MIN injected),
 *     DWT counter, interrupts off, same inputs for all.
 *  2. Fixes vs dev bit for bit on many inputs (normal, tiny, subnormal, zero, infinity), (0, 0) results.
 *  3. What a NaN electrical angle gives on this target: _sin/_cos/_normalizeAngle(NaN), the phase voltages of
 *     BLDCMotor::setPhaseVoltage (SinePWM and SpaceVectorPWM) and the duty cycles / timer counts of the 6PWM
 *     driver. The driver is never initialised: _writeDutyCycle6PWM is replaced at link time
 *     (-Wl,--wrap) by a copy of its duty computation that only stores the values.
 * Results in the global `nan56`, read with tools/nan56_read.py (pyOCD).
 */
#include <Arduino.h>
#include <SimpleFOC.h>
#include <math.h>
#include <float.h>

float atan2_fixA(float y, float x);
float atan2_fixB(float y, float x);

struct Nan56 {
  uint32_t magic, state;            // state 0 running, 1 done
  // 1. cycles: min and mean over the input set, overhead removed
  uint32_t cyc_min[3], cyc_mean[3]; // dev, fix A, fix B
  uint32_t cyc00[3];                // (0, 0) call
  // 2. fixes vs dev
  uint32_t cases;
  uint32_t diffA, diffB;            // results not identical to dev (both not NaN)
  float maxdiffA, maxdiffB;         // largest |difference|
  float worstB_y, worstB_x;         // input of the largest B difference
  uint32_t nanDev, nanA, nanB;      // NaN results
  float r00[3];                     // (0, 0): dev, A, B
  float r_negzero[3];               // (-0, -0)
  // 3. NaN angle
  float sin_nan, cos_nan, norm_nan;
  uint32_t f2u_nan;                 // (uint32_t)(NaN * 2000.0f)
  float sine_U[3], sine_dc[3]; uint32_t sine_duty[3];
  float svpwm_U[3], svpwm_dc[3]; uint32_t svpwm_duty[3];
  float ref_U[3]; uint32_t ref_duty[3];  // angle 1.0, SinePWM: sanity check
} nan56 = {0x56A72A00u, 0};

static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }

// copy of the duty computation of _writeDutyCycle6PWM (stm32_mcu.cpp, _HARDWARE_6PWM), ARR + 1 = 2000
static volatile float last_dc[3];
static volatile uint32_t last_duty[3];
extern "C" void __wrap__Z19_writeDutyCycle6PWMfffP10PhaseStatePv(float dc_a, float dc_b, float dc_c, PhaseState*, void*) {
  const uint32_t period = 2000;
  last_dc[0] = dc_a; last_dc[1] = dc_b; last_dc[2] = dc_c;
  uint32_t d1 = dc_a * period, d2 = dc_b * period, d3 = dc_c * period;
  last_duty[0] = d1; last_duty[1] = d2; last_duty[2] = d3;
}

// xorshift, the same input set for every variant
static uint32_t rng = 1;
static uint32_t rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static float rnd_float() {  // any finite float with a random exponent (normal, tiny, subnormal, zero)
  uint32_t r = rnd();
  uint32_t kind = r & 7;
  if (kind == 0) return (r & 8) ? 0.0f : -0.0f;
  float f;
  uint32_t bits = rnd();
  if (kind == 1) bits &= 0x807FFFFFu;                       // subnormal
  else if (kind == 2) bits = (bits & 0x807FFFFFu) | (((rnd() % 40) + 1) << 23);  // tiny normal
  else bits = (bits & 0x807FFFFFu) | (((rnd() % 40) + 107) << 23);  // ~1e-6 .. 1e6
  memcpy(&f, &bits, 4);
  return f;
}

static bool same(float a, float b) { return memcmp(&a, &b, 4) == 0; }

#define N_IN 256
static float in_y[N_IN], in_x[N_IN];
static volatile float sink;

typedef float (*Atan2Fn)(float, float);
static void time_fn(int k, Atan2Fn fn) {
  uint32_t empty = 0xFFFFFFFFu;
  for (int i = 0; i < 32; i++) { uint32_t t0 = cycles(); uint32_t t = cycles() - t0; if (t < empty) empty = t; }
  uint32_t mn = 0xFFFFFFFFu, sum = 0;
  __disable_irq();
  for (int i = 0; i < N_IN; i++) {
    float y = in_y[i], x = in_x[i];
    uint32_t t0 = cycles();
    sink = fn(y, x);
    uint32_t t = cycles() - t0 - empty;
    if (t < mn) mn = t;
    sum += t;
  }
  uint32_t t0 = cycles();
  sink = fn(0.0f, 0.0f);
  nan56.cyc00[k] = cycles() - t0 - empty;
  __enable_irq();
  nan56.cyc_min[k] = mn;
  nan56.cyc_mean[k] = sum / N_IN;
}

BLDCDriver6PWM driver(PA8, PB13, PA9, PB14, PA10, PB15);  // never initialised
BLDCMotor motor(15);

static void phase_case(FOCModulationType mod, float angle, float* U, float* dc, uint32_t* duty) {
  motor.foc_modulation = mod;
  motor.setPhaseVoltage(1.0f, 0.0f, angle);
  U[0] = motor.Ua; U[1] = motor.Ub; U[2] = motor.Uc;
  for (int i = 0; i < 3; i++) { if (dc) dc[i] = last_dc[i]; duty[i] = last_duty[i]; }
}

void setup() {
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);  // DEMCR.TRCENA
  *(volatile uint32_t*)0xE0001004 = 0;
  *(volatile uint32_t*)0xE0001000 |= 1u;          // DWT_CYCCNT on

  // 1. timing: angles of unit vectors scaled 0.01 .. 10, all four quadrants
  for (int i = 0; i < N_IN; i++) {
    float ang = (float)i * (_2PI / N_IN) - _PI, mag = 0.01f + 10.0f * (float)(rnd() % 1000) / 1000.0f;
    in_y[i] = mag * sinf(ang); in_x[i] = mag * cosf(ang);
  }
  time_fn(0, _atan2);
  time_fn(1, atan2_fixA);
  time_fn(2, atan2_fixB);

  // 2. fixes vs dev
  for (uint32_t n = 0; n < 200000; n++) {
    float y = rnd_float(), x = rnd_float();
    if (n % 1000 == 0) x = (n & 1000) ? INFINITY : -INFINITY;
    float d = _atan2(y, x), a = atan2_fixA(y, x), b = atan2_fixB(y, x);
    nan56.cases++;
    if (isnan(d)) nan56.nanDev++;
    if (isnan(a)) nan56.nanA++;
    if (isnan(b)) nan56.nanB++;
    if (isnan(d)) continue;  // the (0, 0) family, compared below
    if (!same(a, d)) { nan56.diffA++; float e = fabsf(a - d); if (e > nan56.maxdiffA) nan56.maxdiffA = e; }
    if (!same(b, d)) { nan56.diffB++; float e = fabsf(b - d); if (e > nan56.maxdiffB) { nan56.maxdiffB = e; nan56.worstB_y = y; nan56.worstB_x = x; } }
  }
  nan56.r00[0] = _atan2(0.0f, 0.0f); nan56.r00[1] = atan2_fixA(0.0f, 0.0f); nan56.r00[2] = atan2_fixB(0.0f, 0.0f);
  nan56.r_negzero[0] = _atan2(-0.0f, -0.0f); nan56.r_negzero[1] = atan2_fixA(-0.0f, -0.0f); nan56.r_negzero[2] = atan2_fixB(-0.0f, -0.0f);

  // 3. NaN angle on this target
  volatile float vnan = NAN;
  nan56.sin_nan = _sin(vnan);
  nan56.cos_nan = _cos(vnan);
  nan56.norm_nan = _normalizeAngle(vnan);
  nan56.f2u_nan = (uint32_t)(vnan * 2000.0f);
  driver.voltage_power_supply = 26.0f;
  driver.voltage_limit = 26.0f;
  motor.voltage_limit = 6.0f;
  motor.linkDriver(&driver);
  phase_case(FOCModulationType::SinePWM, vnan, nan56.sine_U, nan56.sine_dc, nan56.sine_duty);
  phase_case(FOCModulationType::SpaceVectorPWM, vnan, nan56.svpwm_U, nan56.svpwm_dc, nan56.svpwm_duty);
  phase_case(FOCModulationType::SinePWM, 1.0f, nan56.ref_U, nullptr, nan56.ref_duty);
  nan56.state = 1;
}

void loop() {}
