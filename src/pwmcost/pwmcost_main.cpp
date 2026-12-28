/**
 * Time from the three phase voltages to the compare registers, library against lighter ways (simplefoc-work #134).
 * TIM1 is clocked so that its registers answer at their real speed, but its counter never runs, its main output (MOE)
 * stays off and no pin is connected to it: the motor cannot be driven. enable() and init() are never called.
 * Each way adds to the previous one:
 *   0 dev: BLDCDriver6PWM::setPwm + _writeDutyCycle6PWM of the library      1 one limit, one division (780c5fb)
 *   2 pointers to the three compare registers                               3 period kept as a float, not read and converted
 *   4 outputs of a phase switched only when its state changes               5 volts to ticks in one product, no division
 *   6 same, limits on the integers
 * then with the space vector centring, from the alpha and beta voltages: 7 dev, 8 centring in float + way 5, 9 all in integers.
 * 10: FastDriver6PWM of the bench firmware, volts to ticks factor calculated in every call; 11 factor calculated once;
 * 12 as 10 with the centring of the motor in float; 13 as 10, sine PWM in the motor and centring by the driver.
 * Then random supply voltages, limits, phase voltages and phase states: registers of FastDriver6PWM against the library's.
 * Results in the global `pc`, read by tools/pwmcost.py.
 */
#include <Arduino.h>
#include <SimpleFOC.h>
#include "drivers/hardware_specific/stm32/stm32_mcu.h"
#include "drivers/hardware_api.h"
#include "../../lib/testbench/src/fast_driver.h"

#define PC_MAGIC 0x5E2F1342u
#define TICKS 2000
#define VBUS 26.0f
#define N 512
enum { WAYS = 14, CHECKS = 20000 };

struct Results {
  uint32_t magic, state, cpu_hz, ways, n;
  uint32_t cycles[WAYS][3];     // mean, min, max
  uint32_t differ[WAYS], most;  // compare values that differ from dev, largest compare value used
  uint32_t gap[WAYS];           // largest difference in ticks
  uint32_t checks, check_differ, check_gap, check_outputs;  // compare values, largest difference, output enables
  uint32_t unsafe;              // MOE seen on, or counter running
} pc;

static TIM_HandleTypeDef ht;
static STM32DriverParams par;
static BLDCDriver6PWM driver(1, 2, 3, 4, 5, 6);
static FastDriver6PWM fast(1, 2, 3, 4, 5, 6);
static struct Cached {
  volatile uint32_t* ccr[3];
  float ticks;                  // period in timer ticks
  float ticks_per_volt, supply; // recalculated if the supply voltage changes
  int32_t max_ticks; float limit;
  uint8_t written[3];           // phase states already in the registers
} k;

static float abc[N][3], ab[N][2];
static uint16_t ref[2][N][3];

static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }
#define WAY static __attribute__((noinline)) void

WAY dev(float a, float b, float c) { driver.setPwm(a, b, c); }

// 780c5fb
static inline __attribute__((always_inline)) bool duty(float a, float b, float c, float* d) {
  float u_max = driver.voltage_limit < driver.voltage_power_supply ? driver.voltage_limit : driver.voltage_power_supply;
  float inv = 1.0f / driver.voltage_power_supply;
  if (!(u_max > 0.0f && inv < INFINITY)) { d[0] = d[1] = d[2] = 0; return false; }
  d[0] = _constrain(a, 0.0f, u_max) * inv; d[1] = _constrain(b, 0.0f, u_max) * inv; d[2] = _constrain(c, 0.0f, u_max) * inv;
  return true;
}
WAY oneDivision(float a, float b, float c) {
  duty(a, b, c, &driver.dc_a);  // dc_a, dc_b, dc_c follow each other
  _writeDutyCycle6PWM(driver.dc_a, driver.dc_b, driver.dc_c, driver.phase_state, driver.params);
}
static __attribute__((noinline)) void setState(int i) {  // as _setSinglePhaseState
  const uint32_t hi = par.llchannels[2 * i], lo = par.llchannels[2 * i + 1];
  TIM_TypeDef* t = par.timers_handle[2 * i]->Instance;
  switch (driver.phase_state[i]) {
    case PhaseState::PHASE_OFF: LL_TIM_CC_DisableChannel(t, hi | lo); break;
    case PhaseState::PHASE_HI: LL_TIM_CC_DisableChannel(t, lo); LL_TIM_CC_EnableChannel(t, hi); break;
    case PhaseState::PHASE_LO: LL_TIM_CC_DisableChannel(t, hi); LL_TIM_CC_EnableChannel(t, lo); break;
    default: LL_TIM_CC_EnableChannel(t, hi | lo); break;
  }
  k.written[i] = (uint8_t)driver.phase_state[i];
}
static inline __attribute__((always_inline)) void write(uint32_t d1, uint32_t d2, uint32_t d3, bool always) {
  const uint32_t d[3] = {d1, d2, d3};
  LL_TIM_DisableUpdateEvent(ht.Instance);
  for (int i = 0; i < 3; i++) {
    if (always || k.written[i] != (uint8_t)driver.phase_state[i]) setState(i);
    *k.ccr[i] = driver.phase_state[i] == PhaseState::PHASE_OFF ? 0 : d[i];
  }
  LL_TIM_EnableUpdateEvent(ht.Instance);
}
WAY pointers(float a, float b, float c) {
  duty(a, b, c, &driver.dc_a);
  write(driver.dc_a * (par.timers_handle[0]->Instance->ARR + 1), driver.dc_b * (par.timers_handle[2]->Instance->ARR + 1),
        driver.dc_c * (par.timers_handle[4]->Instance->ARR + 1), true);
}
WAY keptPeriod(float a, float b, float c) {
  duty(a, b, c, &driver.dc_a);
  write(driver.dc_a * k.ticks, driver.dc_b * k.ticks, driver.dc_c * k.ticks, true);
}
WAY stateOnChange(float a, float b, float c) {
  duty(a, b, c, &driver.dc_a);
  write(driver.dc_a * k.ticks, driver.dc_b * k.ticks, driver.dc_c * k.ticks, false);
}
static __attribute__((noinline)) void newSupply() {
  k.supply = driver.voltage_power_supply; k.limit = driver.voltage_limit;
  k.ticks_per_volt = k.ticks / k.supply;
  k.max_ticks = _constrain(k.limit * k.ticks_per_volt, 0.0f, k.ticks);
}
static inline __attribute__((always_inline)) void check() { if (driver.voltage_power_supply != k.supply || driver.voltage_limit != k.limit) newSupply(); }
WAY oneProduct(float a, float b, float c) {
  check();
  const float u = k.limit < k.supply ? k.limit : k.supply;
  write(_constrain(a, 0.0f, u) * k.ticks_per_volt, _constrain(b, 0.0f, u) * k.ticks_per_volt, _constrain(c, 0.0f, u) * k.ticks_per_volt, false);
}
static inline int32_t clampTicks(int32_t t) { return t < 0 ? 0 : t > k.max_ticks ? k.max_ticks : t; }
WAY integerLimits(float a, float b, float c) {
  check();
  write(clampTicks(a * k.ticks_per_volt), clampTicks(b * k.ticks_per_volt), clampTicks(c * k.ticks_per_volt), false);
}

// from alpha and beta: the end of BLDCMotor::setPhaseVoltage, centred SVPWM
static inline __attribute__((always_inline)) void centred(float ual, float ube, float* u) {
  u[0] = ual;
  u[1] = -0.5f * ual + _SQRT3_2 * ube;
  u[2] = -0.5f * ual - _SQRT3_2 * ube;
  float center = driver.voltage_limit / 2;
  float lo = min(u[0], min(u[1], u[2])), hi = max(u[0], max(u[1], u[2]));
  center -= (hi + lo) / 2;
  u[0] += center; u[1] += center; u[2] += center;
}
WAY devCentred(float a, float b, float) { float u[3]; centred(a, b, u); driver.setPwm(u[0], u[1], u[2]); }
WAY floatCentred(float a, float b, float) { float u[3]; centred(a, b, u); oneProduct(u[0], u[1], u[2]); }
WAY allIntegers(float a, float b, float) {
  check();
  const float scale = k.ticks_per_volt * 256;                     // 1/256 tick, +-2^23 = +-16 periods
  const int32_t ta = a * scale, y = ((int64_t)(int32_t)(b * scale) * 56756) >> 16;  // sqrt(3)/2
  const int32_t tb = -(ta >> 1) + y, tc = -(ta >> 1) - y;
  const int32_t lo = min(ta, min(tb, tc)), hi = max(ta, max(tb, tc));
  const int32_t center = k.max_ticks * 128 - (hi + lo) / 2;
  write(clampTicks((ta + center) >> 8), clampTicks((tb + center) >> 8), clampTicks((tc + center) >> 8), false);
}

WAY benchDriver(float a, float b, float c) { fast.setPwm(a, b, c); }
WAY benchDriverCentred(float a, float b, float) { float u[3]; centred(a, b, u); fast.setPwm(u[0], u[1], u[2]); }

WAY benchSineCentred(float a, float b, float) {  // SinePWM of BLDCMotor::setPhaseVoltage, the driver centres
  const float center = driver.voltage_limit / 2;
  fast.setPwm(a + center, -0.5f * a + _SQRT3_2 * b + center, -0.5f * a - _SQRT3_2 * b + center);
}

typedef void (*Way)(float, float, float);
static const Way WAY_LIST[WAYS] = {dev, oneDivision, pointers, keptPeriod, stateOnChange, oneProduct, integerLimits, devCentred, floatCentred, allIntegers, benchDriver, benchDriver, benchDriverCentred, benchSineCentred};

WAY emptyWay(float, float, float) {}
static uint32_t once(Way f, const float* u, float third) {
  noInterrupts();
  const uint32_t t0 = cycles();
  f(u[0], u[1], third);
  const uint32_t t = cycles() - t0;
  interrupts();
  return t;
}

static bool useFast() {  // as init(), without the pins
  fast.voltage_power_supply = VBUS; fast.voltage_limit = VBUS;
  fast.params = &par; fast.initialized = true;
  fast.phase_state[0] = fast.phase_state[1] = fast.phase_state[2] = PhaseState::PHASE_ON;
  return fast.attach();
}

void setup() {
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);
  *(volatile uint32_t*)0xE0001004 = 0;
  *(volatile uint32_t*)0xE0001000 |= 1u;
#ifdef A_PHASE_UH  // ESC1: gate inputs held at 0
  for (int p : {A_PHASE_UH, A_PHASE_UL, A_PHASE_VH, A_PHASE_VL, A_PHASE_WH, A_PHASE_WL}) { digitalWrite(p, LOW); pinMode(p, OUTPUT); digitalWrite(p, LOW); }
#endif
  __HAL_RCC_TIM1_CLK_ENABLE();
  TIM1->CR1 = 0; TIM1->BDTR = 0; TIM1->ARR = TICKS - 1;
  ht.Instance = TIM1;
  for (int i = 0; i < 6; i++) par.timers_handle[i] = &ht;
  const uint32_t ll[6] = {LL_TIM_CHANNEL_CH1, LL_TIM_CHANNEL_CH1N, LL_TIM_CHANNEL_CH2, LL_TIM_CHANNEL_CH2N, LL_TIM_CHANNEL_CH3, LL_TIM_CHANNEL_CH3N};
  for (int i = 0; i < 6; i++) { par.channels[i] = i / 2 + 1; par.llchannels[i] = ll[i]; }
  par.num_timers = 1; par.interface_type = _HARDWARE_6PWM;
  driver.voltage_power_supply = VBUS; driver.voltage_limit = VBUS;
  driver.params = &par; driver.initialized = true;
  driver.setPhaseState(PhaseState::PHASE_ON, PhaseState::PHASE_ON, PhaseState::PHASE_ON);
  k.ccr[0] = &TIM1->CCR1; k.ccr[1] = &TIM1->CCR2; k.ccr[2] = &TIM1->CCR3;
  k.ticks = TICKS;
  if (!useFast()) { pc.state = 9; return; }
  for (int i = 0; i < 3; i++) setState(i);

  for (int i = 0; i < N; i++) {  // 16 V amplitude at most: a few voltages are over the limits, as in saturation
    const float m = 16.0f * ((i * 37) % N) / N, t = _2PI * i / 101;
    ab[i][0] = m * cosf(t); ab[i][1] = m * sinf(t);
    centred(ab[i][0], ab[i][1], abc[i]);
  }
  pc.magic = PC_MAGIC; pc.cpu_hz = SystemCoreClock; pc.ways = WAYS; pc.n = N; pc.state = 1;
  uint32_t empty = 0xFFFFFFFFu;
  for (int i = 0; i < 32; i++) { const uint32_t t = once(emptyWay, abc[0], 0); if (t < empty) empty = t; }
  for (int w = 0; w < WAYS; w++) {
    const bool from_ab = w >= 7 && w != 10 && w != 11;
    if (w == 11) fast.fixSupply();
    if (w == 12) { fast = FastDriver6PWM(1, 2, 3, 4, 5, 6); useFast(); }
    fast.center_phases = w == 13;
    uint32_t sum = 0, lo = 0xFFFFFFFFu, hi = 0;
    for (int i = -16; i < N; i++) {
      const int j = i & (N - 1);
      const uint32_t t = once(WAY_LIST[w], from_ab ? ab[j] : abc[j], from_ab ? 0 : abc[j][2]) - empty;
      if (i < 0) continue;
      sum += t; if (t < lo) lo = t; if (t > hi) hi = t;
      for (int p = 0; p < 3; p++) {
        const uint16_t v = *k.ccr[p];
        if (w == 0 || w == 7) ref[from_ab][i][p] = v;
        const uint32_t d = abs((int)v - (int)ref[from_ab][i][p]);
        if (d) pc.differ[w]++;
        if (d > pc.gap[w]) pc.gap[w] = d;
        if (v > pc.most) pc.most = v;
      }
      if ((TIM1->BDTR & TIM_BDTR_MOE) || (TIM1->CR1 & TIM_CR1_CEN)) pc.unsafe++;
    }
    pc.cycles[w][0] = sum / N; pc.cycles[w][1] = lo; pc.cycles[w][2] = hi;
  }
  fast.center_phases = false;
  uint32_t g = 1;
  auto rnd = [&](float lo, float hi) { g ^= g << 13; g ^= g >> 17; g ^= g << 5; return lo + (hi - lo) * (g >> 8) / 16777216.0f; };
  static const PhaseState STATES[4] = {PhaseState::PHASE_ON, PhaseState::PHASE_OFF, PhaseState::PHASE_HI, PhaseState::PHASE_LO};
  for (int i = 0; i < CHECKS; i++) {
    const float supply = i % 50 == 7 ? 0.0f : rnd(6, 60);
    // (a supply of 0 with a limit above it, impossible after init(): the library writes 100 %, FastDriver6PWM 0)
    const float limit = i % 3 || supply == 0 ? supply : i % 50 == 9 ? 0.0f : rnd(0, 70);
    const float u[3] = {i % 5 ? rnd(-10, 70) : supply, rnd(-10, 70), i % 7 ? rnd(0, supply) : limit};
    PhaseState s[3];
    for (int p = 0; p < 3; p++) s[p] = i % 4 ? PhaseState::PHASE_ON : STATES[(int)rnd(0, 3.99f)];
    driver.voltage_power_supply = fast.voltage_power_supply = supply;
    driver.voltage_limit = fast.voltage_limit = limit;
    uint32_t v[2][4];
    for (int d = 0; d < 2; d++) {
      BLDCDriver6PWM& drv = d ? fast : driver;
      if (d) { TIM1->CCER = 0; *k.ccr[0] = *k.ccr[1] = *k.ccr[2] = 12345; }  // nothing left from the library's call
      drv.setPhaseState(s[0], s[1], s[2]);
      drv.setPwm(u[0], u[1], u[2]);
      for (int p = 0; p < 3; p++) v[d][p] = *k.ccr[p];
      v[d][3] = TIM1->CCER;
    }
    for (int p = 0; p < 3; p++) {
      const uint32_t e = abs((int32_t)v[0][p] - (int32_t)v[1][p]);
      if (e) pc.check_differ++;
      if (e > pc.check_gap) pc.check_gap = e;
    }
    if (v[0][3] != v[1][3]) pc.check_outputs++;
    if ((TIM1->BDTR & TIM_BDTR_MOE) || (TIM1->CR1 & TIM_CR1_CEN)) pc.unsafe++;
    pc.checks++;
  }
  pc.state = 5;
}

void loop() {}
