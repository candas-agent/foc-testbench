/**
 * How often does a measured phase current read EXACTLY 0, and what does CurrentSense::getABCurrents() cost?
 * Gen 1 hoverboard mainboard (GD32F103RC / STM32F103RC, Cortex-M3, no FPU), tools/zero_count.py. No motor control: BLDCDriver6PWM + LowsideCurrentSense.
 *
 * getABCurrents() of dev takes a current that is exactly 0 for a phase that is not measured (wrong current for that
 * cycle with sensors on A C or B C). candas-agent/Arduino-FOC 6acc76b (PR 13 of the fork) uses the pins instead.
 *  1. At start-up: cycles of getABCurrents() before / after (DWT, interrupts off, same inputs), results bit for bit.
 *  2. On command (zc.cmd): one offset calibration as in LowsideCurrentSense::calibrateOffsets() (2000 reads, 1 ms
 *     apart), then zc.count_n NEW conversions (end of injected group flag, one per PWM period) read with
 *     getPhaseCurrents(): number of exact zeros per phase, and whether any ADC code can give 0 with this offset.
 *     CMD_OFF: outputs disabled (default). CMD_PWM: 0 V, 50 % on the three phases, ONLY with zc.key = PWM_KEY:
 *     the low side MOSFETs must conduct for the R_ds_on measurement to mean something. Outputs off again at the end,
 *     if zc.heartbeat stops for 1 s, or above CUT_AMPS.
 */
#include <Arduino.h>
#include <SimpleFOC.h>
#include "board_stm32f103_split.h"
#include "current_sense/hardware_specific/stm32/stm32_mcu.h"
#include "AbCurrentSense.h"

#if !defined(SIMPLEFOC_PWM_LOWSIDE_ACTIVE_HIGH) || SIMPLEFOC_PWM_LOWSIDE_ACTIVE_HIGH
#error "active low low side drivers on this board"
#endif

#define ZC_MAGIC 0x5E2F0103u
#define PWM_KEY  0x0FF50000u
#define CMD_OFF  1
#define CMD_PWM  2
#define N_BINS   96
#define CUT_AMPS 15.0f   // 10 reads in a row, no motor connected

enum State : uint32_t { BOOT = 0, IDLE = 1, CALIB = 2, COUNT = 3 };
enum Error : uint32_t { OK = 0, INIT_FAILED = 1, NO_KEY = 2, NO_HEARTBEAT = 3, OVERCURRENT = 4, NO_CONVERSION = 5 };

struct ZeroCount {
  uint32_t magic, state, error, cpu_hz;
  // commands, written by the tool
  uint32_t cmd, key, heartbeat, count_n;
  // last run
  uint32_t runs, pwm_on, n, overrun;
  uint32_t zero[2], can_zero[2];      // reads exactly 0; number of ADC codes that give exactly 0 with this offset
  float offset[2], conv;              // [V], volts per ADC code
  uint32_t code_min[2], code_max[2];  // ADC codes while counting
  float vbus;                         // [V] before the run (approximate gain)
  uint32_t bin0[2], hist[2][N_BINS];  // codes bin0 .. bin0 + N_BINS - 1 (outside: only in min / max)
  // cycles: wired phases ABC, AB, AC, BC x (before, after, after with Unknown): mean and min over N_IN inputs
  uint32_t cyc_mean[4][3], cyc_min[4][3];
  uint32_t foc_mean, phase_mean;      // library: getFOCCurrents() and getPhaseCurrents() of the real current sense
  uint32_t same_cases[4], diff[4];    // before / after, bit for bit, no exact 0 on a measured phase
  float wrong_before, wrong_after;    // sensors on A C, a = 0, c = 1 A: beta (right value -1.1547 A)
};
extern "C" { volatile ZeroCount zc; }

BLDCDriver6PWM driver(DRIVER_PINS);
LowsideCurrentSense cs(CS_SHUNT, CS_GAIN, CS_PINS);
ProbeSense probe;

static uint32_t rng = 1;
static uint32_t rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static float rndAmps() { return ((int32_t)(rnd() % 40000) - 20000) * 0.0005f + 0.0001f; }  // +-10 A, never 0

static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }
static void dwtOn() {
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);  // DEMCR.TRCENA
  *(volatile uint32_t*)0xE0001000 |= 1u;          // DWT_CYCCNT on
}

static PhaseCurrent_s wired(int w) {  // currents as getPhaseCurrents() gives them, the phase without sensor is 0
  PhaseCurrent_s i;
  i.a = rndAmps(); i.b = rndAmps(); i.c = -i.a - i.b;
  if (w == 1) i.c = 0; else if (w == 2) i.b = 0; else if (w == 3) i.a = 0;
  return i;
}
static const Phases WIRED[4] = {Phases::PhasesABC, Phases::PhasesAB, Phases::PhasesAC, Phases::PhasesBC};

static bool same(ABCurrent_s x, ABCurrent_s y) { return memcmp(&x, &y, sizeof(x)) == 0; }

typedef ABCurrent_s (ProbeSense::*AbFn)(PhaseCurrent_s);
static volatile float sink;

static void timeAB(AbFn fn, int w, volatile uint32_t* mean, volatile uint32_t* mn) {
  uint32_t sum = 0, best = 0xFFFFFFFFu;
  rng = 12345;  // same inputs for every version
  for (int k = 0; k < 257; k++) {
    PhaseCurrent_s i = wired(w);
    __disable_irq();
    uint32_t t0 = cycles();
    ABCurrent_s r = (probe.*fn)(i);
    uint32_t t = cycles() - t0;
    __enable_irq();
    sink = r.alpha + r.beta;
    if (k == 0) continue;  // first call: flash buffer cold
    sum += t;
    if (t < best) best = t;
  }
  *mean = sum / 256; *mn = best;
}

static void timing() {
  dwtOn();
  probe.driver_type = DriverType::BLDC;
  for (int w = 0; w < 4; w++) {
    probe.phases = WIRED[w];
    timeAB(&ProbeSense::abBefore, w, &zc.cyc_mean[w][0], &zc.cyc_min[w][0]);
    timeAB(&ProbeSense::abAfter, w, &zc.cyc_mean[w][1], &zc.cyc_min[w][1]);
    probe.phases = Phases::Unknown;
    timeAB(&ProbeSense::abAfter, w, &zc.cyc_mean[w][2], &zc.cyc_min[w][2]);
    probe.phases = WIRED[w];
    for (int k = 0; k < 20000; k++) {
      PhaseCurrent_s i = wired(w);
      if ((w == 0 || w == 2 || w == 3) && (i.c == 0)) continue;
      zc.same_cases[w] = zc.same_cases[w] + 1;
      if (!same(probe.abBefore(i), probe.abAfter(i))) zc.diff[w] = zc.diff[w] + 1;
    }
  }
  PhaseCurrent_s z; z.a = 0; z.b = 0; z.c = 1.0f;
  probe.phases = Phases::PhasesAC;
  zc.wrong_before = probe.abBefore(z).beta;
  zc.wrong_after = probe.abAfter(z).beta;
  uint32_t s1 = 0, s2 = 0;
  for (int k = 0; k < 256; k++) {
    __disable_irq();
    uint32_t t0 = cycles();
    DQCurrent_s dq = cs.getFOCCurrents(k * 0.0245f);
    uint32_t t1 = cycles();
    PhaseCurrent_s p = cs.getPhaseCurrents();
    uint32_t t2 = cycles();
    __enable_irq();
    sink = dq.d + p.a;
    s1 += t1 - t0; s2 += t2 - t1;
  }
  zc.foc_mean = s1 / 256; zc.phase_mean = s2 / 256;
}

// injected conversions of the two phase currents, triggered once per PWM period by TIM1 (no interrupt)
static ADC_TypeDef* adc;
static inline bool jeoc() { return adc->SR & ADC_SR_JEOC; }
static inline void clearJeoc() { adc->SR = ~ADC_SR_JEOC; }  // write 0 to clear, 1 has no effect

static bool newConversion() {
  uint32_t t0 = millis();
  while (!jeoc()) if (millis() - t0 > 10) return false;
  clearJeoc();
  return true;
}

static uint32_t hb_last, hb_ms;
static bool alive() {  // heartbeat only needed with the outputs on
  if (!zc.pwm_on) return true;
  if (zc.heartbeat != hb_last) { hb_last = zc.heartbeat; hb_ms = millis(); }
  return millis() - hb_ms < 1000;
}

static uint32_t run() {
  const float conv = 3.3f / 4096.0f;  // stm32f1_mcu.cpp
  zc.state = CALIB;
  zc.conv = conv;
  // LowsideCurrentSense::calibrateOffsets() (private)
  cs.offset_ia = cs.offset_ib = 0;
  for (int i = 0; i < 2000; i++) {
    if (!alive()) return NO_HEARTBEAT;
    cs.offset_ia += _readADCVoltageLowSide(cs.pinA, cs.params);
    cs.offset_ib += _readADCVoltageLowSide(cs.pinB, cs.params);
    _delay(1);
  }
  cs.offset_ia = cs.offset_ia / 2000;
  cs.offset_ib = cs.offset_ib / 2000;
  const float off[2] = {cs.offset_ia, cs.offset_ib}, gain[2] = {cs.gain_a, cs.gain_b};
  uint32_t zero[2] = {0, 0}, mn[2] = {4096, 4096}, mx[2] = {0, 0}, bin0[2];
  for (int p = 0; p < 2; p++) {
    zc.offset[p] = off[p];
    int mid = (int)(off[p] / conv + 0.5f);
    uint32_t can = 0;
    for (int c = _constrain(mid - 3, 0, 4095); c <= mid + 3; c++) if ((c * conv - off[p]) * gain[p] == 0) can++;
    zc.can_zero[p] = can;
    bin0[p] = mid > N_BINS / 2 ? mid - N_BINS / 2 : 0;
    zc.bin0[p] = bin0[p];
    for (int k = 0; k < N_BINS; k++) zc.hist[p][k] = 0;
  }
  zc.n = 0; zc.overrun = 0;
  zc.state = COUNT;
  uint32_t n = 0, overrun = 0, high = 0, err = OK;
  const uint32_t count_n = zc.count_n;
  clearJeoc();
  while (n < count_n) {
    if (!newConversion()) { err = NO_CONVERSION; break; }
    PhaseCurrent_s i = cs.getPhaseCurrents();
    uint32_t code[2] = {adc->JDR1, adc->JDR2};
    if (jeoc()) { overrun++; continue; }  // a new conversion ended during the reads
    n++;
    if (i.a == 0) zero[0]++;
    if (i.b == 0) zero[1]++;
    for (int p = 0; p < 2; p++) {
      if (code[p] < mn[p]) mn[p] = code[p];
      if (code[p] > mx[p]) mx[p] = code[p];
      uint32_t k = code[p] - bin0[p];
      if (k < N_BINS) zc.hist[p][k] = zc.hist[p][k] + 1;
    }
    if (zc.pwm_on) {
      high = (fabsf(i.a) > CUT_AMPS || fabsf(i.b) > CUT_AMPS) ? high + 1 : 0;
      if (high >= 10) { err = OVERCURRENT; break; }
      if ((n & 255) == 0 && !alive()) { err = NO_HEARTBEAT; break; }
    }
  }
  zc.n = n; zc.overrun = overrun;
  for (int p = 0; p < 2; p++) { zc.zero[p] = zero[p]; zc.code_min[p] = mn[p]; zc.code_max[p] = mx[p]; }
  return err;
}

void setup() {
  pinMode(SELF_HOLD_PIN, OUTPUT);
  digitalWrite(SELF_HOLD_PIN, HIGH);
  zc.cmd = 0; zc.key = 0; zc.count_n = 32000;
  zc.cpu_hz = SystemCoreClock;
  driver.voltage_power_supply = SUPPLY_VOLTAGE;
  driver.pwm_frequency = BENCH_PWM_FREQUENCY;
  driver.dead_zone = DEAD_ZONE;
  __HAL_RCC_ADC_CONFIG(RCC_ADCPCLK2_DIV6);  // 10.7 MHz as lib/testbench: the variant leaves 32 MHz (max 14 MHz)
  if (!driver.init()) { zc.error = INIT_FAILED; zc.magic = ZC_MAGIC; return; }
  driver.disable();  // the timer runs (it triggers the ADC), the six outputs stay off
  cs.linkDriver(&driver);
  if (!cs.init()) { zc.error = INIT_FAILED; zc.magic = ZC_MAGIC; return; }
  driver.disable();
  adc = ((Stm32CurrentSenseParams*)cs.params)->adc_handle->Instance;
  pinMode(BENCH_VBUS_RUNTIME_PIN, INPUT_ANALOG);  // not done by _readRegularADCVoltage(): it drifts as a digital input
  zc.vbus = _readRegularADCVoltage(BENCH_VBUS_RUNTIME_PIN) * BENCH_VBUS_RUNTIME_GAIN;
  timing();
  zc.state = IDLE;
  zc.magic = ZC_MAGIC;
}

void loop() {
  if (zc.error == INIT_FAILED || zc.cmd == 0) return;
  uint32_t cmd = zc.cmd, key = zc.key;
  zc.cmd = 0; zc.key = 0;
  zc.error = OK;
  zc.vbus = _readRegularADCVoltage(BENCH_VBUS_RUNTIME_PIN) * BENCH_VBUS_RUNTIME_GAIN;
  if (cmd == CMD_PWM) {
    if (key != PWM_KEY) { zc.error = NO_KEY; zc.runs = zc.runs + 1; return; }
    hb_last = zc.heartbeat; hb_ms = millis();
    zc.pwm_on = 1;
    driver.enable();
    driver.setPwm(driver.voltage_limit / 2, driver.voltage_limit / 2, driver.voltage_limit / 2);  // 0 V, 50 %
    _delay(200);
  } else {
    zc.pwm_on = 0;
  }
  uint32_t err = run();
  driver.disable();
  zc.error = err;
  zc.state = IDLE;
  zc.runs = zc.runs + 1;
}
