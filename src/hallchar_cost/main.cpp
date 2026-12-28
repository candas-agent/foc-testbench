/**
 * Time of HallMotorCharacteriser (experimental class of the Arduino-FOC fork, Candas1/simplefoc-work#139) on a board.
 * NO PERIPHERAL: the driver and the current sense below do the same calculations as BLDCDriver6PWM and LowsideCurrentSense
 * but write to memory; no PWM, ADC or pin is configured, the motor cannot move. The currents and halls come from the small wheel
 * model of src/motorid_cost, calculated between the timed calls, so the test runs slower than real time.
 * With -D HALL_COST_WAY=1, 2 or 3 the real classes run instead: 1 BLDCDriver6PWM and LowsideCurrentSense of the library, 2 the
 * lighter FastDriver6PWM and FastLowsideCurrentSense of lib/testbench (simplefoc-work #134), 3 the same without any float: ADC
 * steps in, timer ticks out. The compare registers are those of TIM1, never started (counter stopped, main output off, no pin);
 * the ADC values are written in the memory where the library's ADC interrupt puts them.
 * Not counted: ADC registers, interrupt entry, and with way 0 the timer registers. Results in `hall_cost`, read by tools/hallchar_cost_read.py.
 * The same file is a sketch for Arduino-FOC-sim, to get the check sum of a PC: test_native/motorid/library/cost_on_pc.py.
 */
#include <SimpleFOC.h>
#define private public  // to know the phase of each step; does not change the class
#include <characterisation/HallMotorCharacteriser.h>
#undef private

#ifdef HALL_COST_PC
static uint32_t cycles() { return 0; }
#else
static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }  // DWT_CYCCNT
#endif

#ifndef HALL_COST_WAY
#define HALL_COST_WAY 0
#endif
#define COST_MAGIC 0x31DC0C1Au
#define PHASES 9
struct Results {
  uint32_t magic, state, cpu_hz, status;                       // state 1: running, 5: done; status of the class at the end
  uint32_t n[PHASES], step_mean[PHASES], step_max[PHASES];     // step() by phase of the test [cycles]
  uint32_t io_mean;                                            // part of step() in getPhaseCurrents() and setPwm()
  uint32_t poll_mean, poll_max, poll_periods;                  // poll() in the free wheel test: per step, longest call and its steps
  uint32_t solve[3];                                           // poll() that ends the voltage steps, the halls, the test
  uint32_t sum;                                                // check sum of the duty cycles
  float r, l, kv, dead, phase[3], hall[3];
  uint32_t read_cycles[5];                                     // way 2, two phases: library from memory, from the ADC registers,
  float read_gap;                                              // lighter one, same with fixed calibration, raw; largest gap [A]
} hall_cost;

static uint32_t io;
static float ia, ib;                                           // stationary axes

static const float CONV = 3.3f / 4096.0f, AMPS_PER_VOLT = 37.0f;  // 1 ADC step = 0.030 A
#if HALL_COST_WAY == 0
struct MemoryDriver : public BLDCDriver {
  int init() override { return 1; }
  void enable() override {}
  void disable() override {}
  void setPhaseState(PhaseState, PhaseState, PhaseState) override {}
  void setPwm(float Ua, float Ub, float Uc) override {
    const uint32_t t = cycles();
    Ua = _constrain(Ua, 0, voltage_limit); Ub = _constrain(Ub, 0, voltage_limit); Uc = _constrain(Uc, 0, voltage_limit);
    dc_a = _constrain(Ua / voltage_power_supply, 0.0f, 1.0f);
    dc_b = _constrain(Ub / voltage_power_supply, 0.0f, 1.0f);
    dc_c = _constrain(Uc / voltage_power_supply, 0.0f, 1.0f);
    compare[0] = (uint32_t)(2000 * dc_a); compare[1] = (uint32_t)(2000 * dc_b); compare[2] = (uint32_t)(2000 * dc_c);  // 64 MHz, 16 kHz, centred
    io += cycles() - t;
  }
  volatile uint32_t compare[3];
} driver;

struct MemorySense : public CurrentSense {
  int init() override { return 1; }
  PhaseCurrent_s getPhaseCurrents() override {
    const uint32_t t = cycles();
    PhaseCurrent_s c;
    c.a = (!_isset(pinA)) ? 0 : (adc[0] * CONV - offset_ia) * gain_a;
    c.b = (!_isset(pinB)) ? 0 : (adc[1] * CONV - offset_ib) * gain_b;
    c.c = (!_isset(pinC)) ? 0 : (adc[2] * CONV - offset_ic) * gain_c;
    io += cycles() - t;
    return c;
  }
  volatile uint32_t adc[3];
} sense;
static void prepare() {}
static uint32_t compareValue(int p) { return driver.compare[p]; }
static void setAdc(int p, uint32_t v) { sense.adc[p] = v; }
#else
#include "../../lib/testbench/src/fast_driver.h"
#include "../../lib/testbench/src/fast_current_sense.h"
template <class Driver> struct TimedDriver : public Driver {
  using Driver::Driver;
  void setPwm(float a, float b, float c) override { const uint32_t t = cycles(); Driver::setPwm(a, b, c); io += cycles() - t; }
};
template <class Sense> struct TimedSense : public Sense {
  using Sense::Sense;
  PhaseCurrent_s getPhaseCurrents() override { const uint32_t t = cycles(); const PhaseCurrent_s c = Sense::getPhaseCurrents(); io += cycles() - t; return c; }
};
#if HALL_COST_WAY == 1
static TimedDriver<BLDCDriver6PWM> driver(1, 2, 3, 4, 5, 6);   // init() never called: no pin configured
static TimedSense<LowsideCurrentSense> sense(1.0f / AMPS_PER_VOLT, 1.0f, 1, 2);
#else
static TimedDriver<FastDriver6PWM> driver(1, 2, 3, 4, 5, 6);
static TimedSense<FastLowsideCurrentSense> sense(1.0f / AMPS_PER_VOLT, 1.0f, 1, 2);
#endif
static TIM_HandleTypeDef timer_handle;
static ADC_HandleTypeDef adc_handle;
static STM32DriverParams driver_params;
static Stm32CurrentSenseParams sense_params;
static void prepare() {                                        // what the two init() leave, without the pins and the ADC
  __HAL_RCC_TIM1_CLK_ENABLE();
  TIM1->CR1 = 0; TIM1->BDTR = 0; TIM1->ARR = 1999;
  timer_handle.Instance = TIM1;
  const uint32_t ll[6] = {LL_TIM_CHANNEL_CH1, LL_TIM_CHANNEL_CH1N, LL_TIM_CHANNEL_CH2, LL_TIM_CHANNEL_CH2N, LL_TIM_CHANNEL_CH3, LL_TIM_CHANNEL_CH3N};
  for (int i = 0; i < 6; i++) { driver_params.timers_handle[i] = &timer_handle; driver_params.channels[i] = i / 2 + 1; driver_params.llchannels[i] = ll[i]; }
  driver_params.num_timers = 1; driver_params.interface_type = _HARDWARE_6PWM;
  driver.params = &driver_params; driver.initialized = true;
  adc_handle.Instance = ADC1;
  sense_params.pins[0] = 1; sense_params.pins[1] = 2; sense_params.pins[2] = _NC;
  sense_params.adc_voltage_conv = CONV; sense_params.adc_handle = &adc_handle;
  adc_interrupt_config[0].use_adc_interrupt = true;            // values read in adc_val; the interrupt itself is not enabled
  sense.params = &sense_params; sense.initialized = true;
}
static uint32_t compareValue(int p) { return (&TIM1->CCR1)[p]; }
static void setAdc(int p, uint32_t v) { adc_val[0][p] = v; }
#endif

HallSensor sensor = HallSensor(2, 3, 4, 15);                   // init() never called: no pin configured
#if HALL_COST_WAY == 3
struct RawCharacteriser : public HallMotorCharacteriser {
  using HallMotorCharacteriser::HallMotorCharacteriser;
  void prepare() { for (int p = 0; p < 2; p++) scale[p] = (int32_t)(sense.ampsPerRaw16(p) * units * 4096.0f + 0.5f); }  // after start()
  void readCurrents(int32_t i[3]) override {
    const uint32_t t = cycles();
    i[0] = sense.raw16(0) * scale[0] >> 12; i[1] = sense.raw16(1) * scale[1] >> 12; i[2] = 0;
    io += cycles() - t;
  }
  void writeDuty(const int32_t d[3]) override {
    const uint32_t t = cycles();
    const int32_t n = ::driver.periodTicks();
    ::driver.setTicks(d[0] * n >> 15, d[1] * n >> 15, d[2] * n >> 15);
    io += cycles() - t;
  }
  int32_t scale[2] = {0, 0};
};
RawCharacteriser meter = RawCharacteriser(driver, sense, sensor);
#else
HallMotorCharacteriser meter = HallMotorCharacteriser(driver, sense, sensor);
#endif

// sine without the C library, to calculate the same bits on the board and on the PC
static float sine(float x) {                                   // x in turns
  x -= (float)(int32_t)x; if (x < 0) x += 1.f;
  float s = 1.f; if (x >= .5f) { x -= .5f; s = -1.f; }
  const float y = x * (.5f - x);
  return s * 16.f * y * 4.f / (5.f - 16.f * y);
}
static const float TS = 62.5e-6f, VBUS = 26.f, R = .198f, L = .43e-3f, FLUX = .0214f, DEAD = .8e-6f, J = .0057f, TC = .177f;
static float turn = .3f, w;                                    // electrical turns; mechanical speed
static uint32_t seed = 12345;
static int32_t noise() { seed = seed * 1664525u + 1013904223u; return (int32_t)((seed >> 24) % 5) - 2; }  // +-2 ADC steps

static void wheel(const uint32_t c[3]) {
  const float pa = ia, pb = -.5f * ia + .8660254f * ib, pc = -pa - pb, d = DEAD / TS;
  const float va = VBUS * (c[0] / 2000.f - (pa > 0 ? d : -d)), vb = VBUS * (c[1] / 2000.f - (pb > 0 ? d : -d)),
              vc = VBUS * (c[2] / 2000.f - (pc > 0 ? d : -d));
  const float ua = (2.f * va - vb - vc) / 3.f, ub = (vb - vc) * .57735027f, s = sine(turn), k = sine(turn + .25f), we = w * 15.f;
  ia += TS / L * (ua - R * ia + we * FLUX * s);
  ib += TS / L * (ub - R * ib - we * FLUX * k);
  const float torque = 1.5f * 15.f * FLUX * (ib * k - ia * s), f = w > .05f ? TC : w < -.05f ? -TC : TC * w * 20.f;
  w += TS / J * (torque - f);
  turn += we * TS * .15915494f; if (turn >= 1.f) turn -= 1.f; if (turn < 0) turn += 1.f;
}

#if HALL_COST_WAY == 2
// one reading of two phases, library against FastLowsideCurrentSense: time, and values for each ADC step
static void readings(uint32_t empty) {
  static volatile float sink; static volatile int32_t raw_sink;
  Results& r = hall_cost;
  setAdc(0, 2100); setAdc(1, 1990);
  auto timed = [&](int way) {
    uint32_t sum = 0;
    for (int n = -8; n < 64; n++) {
      noInterrupts();
      const uint32_t t0 = cycles();
      if (way == 2) raw_sink = sense.raw16(0) + sense.raw16(1);
      else { const PhaseCurrent_s c = way == 0 ? sense.LowsideCurrentSense::getPhaseCurrents() : sense.FastLowsideCurrentSense::getPhaseCurrents(); sink = c.a; sink = c.b; }
      const uint32_t t = cycles() - t0 - empty;
      interrupts();
      if (n >= 0) sum += t;
    }
    return sum / 64;
  };
  r.read_cycles[0] = timed(0);
  __HAL_RCC_ADC1_CLK_ENABLE();
  adc_interrupt_config[0].use_adc_interrupt = false;           // registers of an ADC that never converts: only the time counts
  r.read_cycles[1] = timed(0);
  sense.attach();
  r.read_cycles[2] = timed(1);
  sense.fixCalibration();
  r.read_cycles[3] = timed(1);
  r.read_cycles[4] = timed(2);
  adc_interrupt_config[0].use_adc_interrupt = true;
  sense.offset_ia = 2041.37f * CONV; sense.offset_ib = 2050.81f * CONV; sense.gain_b = -1.07f * AMPS_PER_VOLT;
  sense.attach();
  for (uint32_t v = 0; v < 4096; v++) {
    setAdc(0, v); setAdc(1, 4095 - v);
    const PhaseCurrent_s a = sense.LowsideCurrentSense::getPhaseCurrents(), b = sense.FastLowsideCurrentSense::getPhaseCurrents();
    r.read_gap = max(r.read_gap, max(fabsf(a.a - b.a), fabsf(a.b - b.b)));
  }
}
#endif

void setup() {
#ifndef HALL_COST_PC
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);               // DEMCR.TRCENA
  *(volatile uint32_t*)0xE0001004 = 0;
  *(volatile uint32_t*)0xE0001000 |= 1u;                       // DWT_CYCCNT on
  hall_cost.cpu_hz = SystemCoreClock;
#endif
  Results& r = hall_cost;
  r.magic = COST_MAGIC; r.state = 1;
  uint32_t empty = 0xFFFFFFFFu;
  for (int i = 0; i < 32; i++) { const uint32_t t0 = cycles(), t = cycles() - t0; if (t < empty) empty = t; }
  driver.voltage_power_supply = driver.voltage_limit = VBUS;
  driver.pwm_frequency = 16000;
  sense.pinA = 1; sense.pinB = 2; sense.pinC = _NC;
  sense.offset_ia = sense.offset_ib = 2048 * CONV; sense.offset_ic = 0;
  sense.gain_a = sense.gain_b = sense.gain_c = AMPS_PER_VOLT;
  prepare();
#if HALL_COST_WAY >= 2
  if (!driver.attach() || !sense.attach()) { r.state = 9; return; }
#endif
  meter.start(3, TS);
#if HALL_COST_WAY == 3
  meter.prepare();
#endif
  uint32_t applied[3] = {1000, 1000, 1000}, last = 0, before = 9;
  uint64_t total[PHASES] = {}, polls = 0, ios = 0; uint32_t steps = 0;
  while (meter.status() == HallMotorCharacteriser::BUSY && steps < 400000) {
    const float x = turn;
    const uint32_t a = x < .5f, b = x >= .33333333f && x < .83333333f, c = x >= .66666667f || x < .16666667f;
    sensor.hall_state = (int8_t)(a << 2 | b << 1 | c);
    setAdc(0, (uint32_t)(ia * (1 / (CONV * AMPS_PER_VOLT)) + 2048.5f) + noise());
    setAdc(1, (uint32_t)((-.5f * ia + .8660254f * ib) * (1 / (CONV * AMPS_PER_VOLT)) + 2048.5f) + noise());
    int p = meter.phase;
    io = 0;
    noInterrupts(); uint32_t t0 = cycles(); meter.step(); uint32_t t = cycles() - t0 - empty; interrupts();
    r.n[p]++; total[p] += t; ios += io; steps++;
    if (t > r.step_max[p]) r.step_max[p] = t;
    p = meter.phase;
    noInterrupts(); t0 = cycles(); meter.poll(); t = cycles() - t0 - empty; interrupts();
    if (p == HallMotorCharacteriser::FREE) {
      polls += t;
      const uint32_t h = sensor.hall_state;
      if (h != before) { if (t > r.poll_max) { r.poll_max = t; r.poll_periods = steps - last; } last = steps; before = h; }
    } else if (p == HallMotorCharacteriser::SHAKE_SOLVE) r.solve[0] = t;
    else if (p == HallMotorCharacteriser::HALLS_SOLVE) r.solve[1] = t;
    else if (p == HallMotorCharacteriser::SOLVE) r.solve[2] = t;
    wheel(applied);
    for (int q = 0; q < 3; q++) { applied[q] = compareValue(q); r.sum = r.sum * 31 + applied[q]; }
  }
  for (int p = 0; p < PHASES; p++) if (r.n[p]) r.step_mean[p] = (uint32_t)(total[p] / r.n[p]);
  if (r.n[HallMotorCharacteriser::FREE]) r.poll_mean = (uint32_t)(polls / r.n[HallMotorCharacteriser::FREE]);
  r.io_mean = (uint32_t)(ios / steps);
  r.status = meter.status();
  r.r = meter.phase_resistance; r.l = meter.phase_inductance; r.kv = meter.KV(15); r.dead = meter.dead_time;
  for (int p = 0; p < 3; p++) { r.phase[p] = meter.dead_time_phase[p]; r.hall[p] = meter.hall_error[p]; }
#if HALL_COST_WAY == 2
  readings(empty);
#endif
  r.state = 5;
#ifdef HALL_COST_PC
  Serial.begin(115200);
  Serial.print("status "); Serial.print((int)r.status); Serial.print(" sum "); Serial.print((unsigned long)r.sum);
  Serial.print(" steps"); for (int p = 0; p < PHASES; p++) { Serial.print(" "); Serial.print((unsigned long)r.n[p]); }
  Serial.print(" R "); Serial.print(r.r, 5); Serial.print(" L_mH "); Serial.print(r.l * 1e3f, 4); Serial.print(" KV "); Serial.print(r.kv, 3);
  Serial.print(" dead_us "); Serial.println(r.dead * 1e6f, 3);
#endif
}
void loop() {}
