/**
 * Fixes of simplefoc-work #151 on the real microcontroller WITHOUT power and without a motor, third part (after src/fixcheck and
 * src/fixcheck2): 1. what the library does with the timers, the ADC and the I2C of an STM32;  2. the time taken by each function of the
 * control loop, to compare dev with dev + one fix (envs fixcheck3_*, one library each).
 *
 * The motors are fakes (variables). Interrupts are held off during each measured call.
 * Outputs: TIM2 on PA0-PA2 (ESC1, not gate pins), TIM4 on PB8 / PB9 (F103, not wired). F103 only, at the end: gate pins of TIM1 and TIM8
 * (software and hardware 6PWM), as src/phasecheck does, so NOT with the main supply on: nothing starts above 6 V on the bus.
 *
 * Results: text in fixcheck_log, read as src/fixcheck (tools/fixcheck.py --end END).
 */
#include <Arduino.h>
#include <SimpleFOC.h>
#include <SPI.h>
#include <Wire.h>
#include <stdarg.h>
#include <encoders/MXLEMMING_observer/MXLEMMINGObserverSensor.h>
#include <encoders/smoothing/SmoothingSensor.h>
#include <encoders/stm32hwencoder/STM32HWEncoder.h>
#include "current_sense/hardware_api.h"
#include "current_sense/hardware_specific/stm32/stm32_adc_utils.h"
#include "drivers/hardware_specific/stm32/stm32_mcu.h"
#include "drivers/hardware_specific/stm32/stm32_searchtimers.h"
#ifdef SIM_BOARD  // Arduino-FOC-sim, simulated registers: part 1 only, without the low side sensing (src/adcusb is played there)
#include "sim_truth.h"
#endif

#if defined(STM32F1xx)
// gen 1 hoverboard mainboard: PB8, PB9, PB11 are not wired; PA2 is grounded on the 3946 (never an output)
#define F103 1
#define HALL_A PB8
#define HALL_B PB9
#define HALL_C PB11
#define SELF_HOLD_PIN PA5
#define I2C_SDA PB9
#define I2C_SCL PB8
#define BUS_PIN PC2
#define BUS_GAIN 29.3f
#define OTHER_PIN PC1
#define MOTOR_TIM TIM4
#define MOTOR_TIM_IRQ TIM4_IRQn
#define N_VECTORS (16 + 60)
#else
// B-G431B-ESC1, built for the generic STM32G431CB: PB6 to PB8 = J8 solder pads, nothing connected
#define F103 0
#define HALL_A PB6
#define HALL_B PB7
#define HALL_C PB8
#define I2C_SDA PB7
#define I2C_SCL PB8
#define BUS_PIN PA0
#define BUS_GAIN ((169.0f + 18) / 18)
#define OTHER_PIN PB12
#define MOTOR_TIM TIM2
#define MOTOR_TIM_IRQ TIM2_IRQn
#define N_VECTORS (16 + 102)
#endif

#define FIXCHECK_MAGIC 0xF1C5C4ECu
extern "C" {
volatile uint32_t fixcheck_magic = 0;
volatile uint32_t fixcheck_len = 0;
char fixcheck_log[10000];
}
class LogPrint : public Print {
 public:
  size_t write(uint8_t c) override {
#ifdef SIM_BOARD
    { char t[2] = {(char)c, 0}; Serial.print(t); }
#endif
    if (fixcheck_len < sizeof(fixcheck_log) - 1) { fixcheck_log[fixcheck_len] = c; fixcheck_len = fixcheck_len + 1; }
    return 1;
  }
  using Print::write;
} logp;
class NullPrint : public Print {
 public:
  size_t write(uint8_t) override { return 1; }
} nullp;

static int n_ok = 0, n_bad = 0;
static void check(const char* name, float v, float lo, float hi) {
  const bool ok = v >= lo && v <= hi;
  if (ok) n_ok++; else n_bad++;
  logp.print(ok ? "ok   " : "BAD  "); logp.print(name); logp.print(" = "); logp.print(v, 4);
  logp.print("  ["); logp.print(lo, 4); logp.print(" .. "); logp.print(hi, 4); logp.println("]");
}
static void info(const char* name, float v) { logp.print("info "); logp.print(name); logp.print(" = "); logp.println(v, 3); }

// ---- functions replaced at link time (-Wl,--wrap=...): the SPI and I2C transfers, and the ADC interrupt to time it ----
static inline uint32_t cycles() {
#ifdef SIM_BOARD
  return 0;
#else
  return *(volatile uint32_t*)0xE0001004;
#endif
}
static volatile uint32_t adc_irqs = 0, adc_irq_cycles = 0;
#ifndef SIM_BOARD
extern "C" {
void __real_HAL_ADC_IRQHandler(ADC_HandleTypeDef*);
void __wrap_HAL_ADC_IRQHandler(ADC_HandleTypeDef* h) {
  const uint32_t t = cycles(); __real_HAL_ADC_IRQHandler(h); adc_irq_cycles = adc_irq_cycles + (cycles() - t); adc_irqs = adc_irqs + 1;
}
void __wrap__ZN8SPIClass5beginE13SPIDeviceMode(void*, int) {}
void __wrap__ZN8SPIClass16beginTransactionE11SPISettings(void*, SPISettings) {}
void __wrap__ZN8SPIClass14endTransactionEv(void*) {}
uint16_t __wrap__ZN8SPIClass10transfer16Etb(void*, uint16_t, bool) { return 0x1234; }
uint8_t __wrap__ZN7TwoWire15endTransmissionEh(void*, uint8_t) { return 0; }
uint8_t __wrap__ZN7TwoWire11requestFromEhh(void*, uint8_t, uint8_t n) { return n; }
}
#endif

ADC_HandleTypeDef* _get_adc_handles();                 // the library's: ADCs already set up...
extern int last_pin[];                                  // ...and last pin read by _readRegularADCVoltage()
uint32_t _getADCChannelFromPinMap(PinName pin);
static void forgetAdc() { for (int k = 0; k < 5; k++) { _get_adc_handles()[k] = {}; last_pin[k] = -1; } }

// ================================================================ 1. timers, ADC, I2C, serial port
#if F103  // PC7 and PC8 are not on the other chip
static void checksTimerChoice() {  // calculation only: no pin is touched
  int pins[3] = {PC6, PC7, PC8};
  PinMap* t[3] = {NP, NP, NP};
  const int score = stm32_findBestTimerCombination(3, pins, t);
  if (score < 0 || t[0] == NP) { logp.println("info timer for PC6, PC7, PC8: pins not on this chip"); return; }
  check("timer chosen for PC6, PC7, PC8 (8: has a repetition counter, 3: has not)", stm32_getTimerNumber((TIM_TypeDef*)t[0]->peripheral), 8, 8);
}
#endif

static void checksAnalog() {
  analogReadResolution(12);
  int pin = BUS_PIN;
#if F103
  const int pins[6] = {PC0, PC1, PC2, PC3, PC4, PC5};  // inputs of the board, whatever they measure: the one with the most volts
  uint32_t most = 0;
  for (int p : pins) { analogRead(p); uint32_t v = 0; for (int k = 0; k < 16; k++) v += analogRead(p); if (v > most && v < 16 * 4000) { most = v; pin = p; } }
#endif
  float ref = 0;
  for (int k = 0; k < 200; k++) ref += analogRead(pin) * (3.3f / 4096.0f) / 200;
  info("in-line sensor: volts on its pin, read by analogRead() in 12 bits", ref);
  InlineCurrentSense cs(1.0f, 1.0f, pin, pin); cs.init(); cs.offset_ia = cs.offset_ib = 0; cs.gain_a = cs.gain_b = 1;
  float got = 0;
  for (int k = 0; k < 200; k++) got += cs.getPhaseCurrents().a / 200;
  check("in-line sensor after analogReadResolution(12): current read / real", got / ref, 0.9f, 1.1f);
  analogReadResolution(10);
  got = 0;
  for (int k = 0; k < 200; k++) got += cs.getPhaseCurrents().a / 200;
  check("in-line sensor with the 10 bits of the core: current read / real", got / ref, 0.9f, 1.1f);

  const float before = _readRegularADCVoltage(pin);
  check("_readRegularADCVoltage() / real", before / ref, 0.3f, 1.3f);  // short sampling time on a high impedance
  analogRead(OTHER_PIN);
  float after = 0;
  for (int k = 0; k < 20; k++) after += _readRegularADCVoltage(pin) / 20;
  check("_readRegularADCVoltage() after an analogRead() / real", after / ref, 0.3f, 1.3f);
}

static uint32_t i2cSpeed() {
#if F103
  return I2C1->CCR;
#else
  return I2C1->TIMINGR;
#endif
}
static void checksWire() {  // order of the lines of an example, the library is the same
  TwoWire w(I2C_SDA, I2C_SCL); MagneticSensorI2C s(AS5600_I2C);
  w.begin(); w.setClock(100000); const uint32_t slow = i2cSpeed(); w.setClock(400000); const uint32_t fast = i2cSpeed(); w.end();
  w.setClock(400000); s.init(&w); const uint32_t old_order = i2cSpeed();
  w.setClock(400000); const uint32_t new_order = i2cSpeed(); w.end();
  logp.print("info I2C example, clock set before init() (example of dev): "); logp.println(old_order == slow ? "100 kHz" : old_order == fast ? "400 kHz" : "?");
  check("I2C example, clock set after init() (corrected example): 1 = 400 kHz", new_order == fast && fast != slow, 1, 1);
}

// a serial port at 115200 baud that receives all the time: both directions take their real time, 64 bytes wait at most
class BusyPort : public Stream {
 public:
  const char* line; uint32_t t0, taken = 0, stop_us;
  BusyPort(const char* l, uint32_t us) : line(l), t0(micros()), stop_us(us) {}
  int available() override {
    const uint32_t len = strlen(line), t = min((uint32_t)(micros() - t0), stop_us), came = t / 87;
    while (came - taken > 63) taken += len;  // lost, by whole commands
    return came - taken;
  }
  int read() override { return available() > 0 ? line[taken++ % strlen(line)] : -1; }
  int peek() override { return line[taken % strlen(line)]; }
  void flush() {}
  size_t write(uint8_t) override { const uint32_t t = micros(); while (micros() - t < 87) {} return 1; }
  using Print::write;
};

// ---- fakes ----
class FakeDriver : public BLDCDriver {
 public:
  FakeDriver() { voltage_power_supply = voltage_limit = 12; dc_a = dc_b = dc_c = 0; initialized = true; }
  int init() override { return 1; }
  void enable() override {}
  void disable() override {}
  void setPwm(float a, float b, float c) override { dc_a = a; dc_b = b; dc_c = c; }
  void setPhaseState(PhaseState, PhaseState, PhaseState) override {}
};
class EnablePins : public BLDCDriver3PWM {  // setPhaseState() is the library's, its three enable pins are one free pin
 public:
  EnablePins() : BLDCDriver3PWM(HALL_B, HALL_B, HALL_B, HALL_A, HALL_A, HALL_A) { voltage_power_supply = voltage_limit = 12; dc_a = dc_b = dc_c = 0; initialized = true; }
  int init() override { return 1; }
  void enable() override {}
  void disable() override {}
  void setPwm(float a, float b, float c) override { dc_a = a; dc_b = b; dc_c = c; }
};
// the measured phases, for the versions of the library that know them
template <class T> static auto setPhases(T& c, int) -> decltype(c.phases, void()) { c.phases = T::measuredPhases(c.pinA, c.pinB, c.pinC); }
template <class T> static void setPhases(T&, long) {}
class FakeSense : public CurrentSense {
 public:
  PhaseCurrent_s i = {0.5f, 0.2f, -0.7f};
  FakeSense() { pinA = 0; pinB = 1; pinC = 2; gain_a = gain_b = gain_c = 1; offset_ia = offset_ib = offset_ic = 0; initialized = true; driver_type = DriverType::BLDC; setPhases(*this, 0); }
  int init() override { return 1; }
  PhaseCurrent_s getPhaseCurrents() override { return i; }
};
struct FakeAngle : Sensor {
  using Sensor::init;
  float a = 0;
  float getSensorAngle() override { return a; }
};
struct Rig {
  FakeDriver drv; FakeSense cs; FakeAngle ang; BLDCMotor m;
  Rig(BLDCDriver* other = nullptr) : m(7, 1.0f, 100.0f, 0.001f) {
    BLDCDriver* d = other ? other : &drv;
    cs.linkDriver(d); m.linkDriver(d); m.linkSensor(&ang); ang.init();
    m.voltage_limit = 6; m.current_limit = 2; m.velocity_limit = 20; m.foc_modulation = FOCModulationType::SpaceVectorPWM;
    m.init(); m.linkCurrentSense(&cs); m.enable();
    m.zero_electric_angle = 0; m.sensor_direction = Direction::CW; m.motor_status = FOCMotorStatus::motor_ready;
  }
};
static FOCMotor* commanded; static Commander* commander;
static void onMotor(char* t) { commander->motor(commanded, t); }

static void checksCommander() {
  Rig r; Commander c; commander = &c; commanded = &r.m; c.add('M', onMotor);
  BusyPort p("MLU\n", 1500000);  // asks for a limit: the answer is longer than the question
  uint32_t longest = 0; const uint32_t t0 = millis();
  while (millis() - t0 < 1700) { const uint32_t t = micros(); c.run(p, '\n'); longest = max(longest, (uint32_t)(micros() - t)); }
  check("Commander, questions without a pause for 1.5 s: longest run() [ms]", longest / 1000.0f, 0, 100);
}

// ---- low-side current sense on a timer without repetition counter. The "sensor" changes at the middle of each slope of the timer: low
// (0 V) for the conversion made at the top of the count (low sides on), high for the one made at 0: a high reading = wrong side ----
static uint32_t seed = 1;
static uint32_t rnd(uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) % n; }
#ifndef SIM_BOARD
static volatile uint8_t at_top = 0, at_bottom = 1;  // is the sensor high?
static uint32_t ram_vectors[N_VECTORS] __attribute__((aligned(512)));
static void sensor(bool high) {
#if F103  // the first injected conversion reads the internal reference (1.2 V) in place of its pin. Not with an output driving the pin:
          // the ADC of the GD32F103 then reads 0 V
  ADC1->JSQR = (ADC1->JSQR & ~ADC_JSQR_JSQ3) | ((high ? 17u : 2u) << ADC_JSQR_JSQ3_Pos);
#else     // the DAC, through OPAMP1, on PA2
  DAC3->DHR12R1 = high ? 3103 : 0;
#endif
}
static bool late = false;  // F103: a new channel is used one conversion later (measured by channelDelay())
static void slope() {
  MOTOR_TIM->SR = F103 ? ~TIM_SR_CC1IF : ~TIM_SR_CC4IF;
  sensor(((MOTOR_TIM->CR1 & TIM_CR1_DIR) != 0) != late ? at_bottom : at_top);  // DIR 1: counts down
}
#if F103
static void channelDelay() {  // timer stopped, conversions started by software: does the result follow the channel just written?
  NVIC_DisableIRQ(ADC1_2_IRQn); MOTOR_TIM->CR1 &= ~TIM_CR1_CEN; delay(1);
  const uint32_t cr2 = ADC1->CR2;
  ADC1->CR2 = cr2 | ADC_CR2_JEXTSEL | ADC_CR2_JEXTTRIG;
  int now = 0, before = 0; bool was = false;
  for (int k = 0; k < 200; k++) {
    const bool h = rnd(2); sensor(h); delayMicroseconds(5);
    ADC1->SR = ~ADC_SR_JEOC; ADC1->CR2 |= ADC_CR2_JSWSTART;
    for (const uint32_t t = micros(); !(ADC1->SR & ADC_SR_JEOC) && micros() - t < 100;) {}
    const bool read = ADC1->JDR1 > 500;  // 0.4 V
    now += read == h; before += k && read == was; was = h;
  }
  late = before > now;
  info("channel written before a conversion: results of 200 that follow it", now);
  info("channel written before a conversion: results of 199 that follow the one written before", before);
  sensor(false); ADC1->CR2 = cr2; ADC1->SR = ~ADC_SR_JEOC; NVIC_ClearPendingIRQ(ADC1_2_IRQn);
  MOTOR_TIM->CR1 |= TIM_CR1_CEN; NVIC_EnableIRQ(ADC1_2_IRQn);
}
#endif
static void startSignal() {
#if F103
  ADC1->CR2 |= ADC_CR2_TSVREFE;
  ADC1->SMPR1 = (ADC1->SMPR1 & ~ADC_SMPR1_SMP17) | (6u << ADC_SMPR1_SMP17_Pos);  // 71.5 cycles: 6.7 us
  channelDelay();
#else
  RCC->AHB2ENR |= RCC_AHB2ENR_DAC3EN;
  RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
  delay(1);
  DAC3->MCR = (3u << DAC_MCR_MODE1_Pos) | DAC_MCR_HFSEL_1;
  DAC3->CR = DAC_CR_EN1;
  OPAMP1->CSR = (3u << OPAMP_CSR_VPSEL_Pos) | (3u << OPAMP_CSR_VMSEL_Pos);
  OPAMP1->CSR |= OPAMP_CSR_OPAMPxEN;
#endif
  memcpy(ram_vectors, (void*)SCB->VTOR, sizeof ram_vectors);
  ram_vectors[16 + MOTOR_TIM_IRQ] = (uint32_t)slope;
  __disable_irq(); SCB->VTOR = (uint32_t)ram_vectors; __DSB(); __enable_irq();
  MOTOR_TIM->CR1 |= TIM_CR1_CMS;  // compare flags on both slopes
#if F103
  MOTOR_TIM->CCR1 = MOTOR_TIM->ARR / 2; MOTOR_TIM->SR = ~TIM_SR_CC1IF; MOTOR_TIM->DIER |= TIM_DIER_CC1IE;
#else
  MOTOR_TIM->CCR4 = MOTOR_TIM->ARR / 2; MOTOR_TIM->SR = ~TIM_SR_CC4IF; MOTOR_TIM->DIER |= TIM_DIER_CC4IE;
#endif
  NVIC_SetPriority(MOTOR_TIM_IRQ, 1);
  NVIC_EnableIRQ(MOTOR_TIM_IRQ);
}
static void stopSignal() {
  NVIC_DisableIRQ(MOTOR_TIM_IRQ); sensor(false); MOTOR_TIM->DIER &= ~(TIM_DIER_CC1IE | TIM_DIER_CC4IE); NVIC_DisableIRQ(ADC1_2_IRQn); MOTOR_TIM->CR1 &= ~TIM_CR1_CEN;
}

#if F103
static StepperDriver2PWM low_drv(PB8, PB11, PB9, PB11);  // TIM4 channels 3 and 4
static LowsideCurrentSense low_cs(1.0f, 1.0f, PA2, PA3);
static void duty(float v) { low_drv.setPwm(v, 12 - v); }
static bool high() { return low_cs.getPhaseCurrents().a > 0.4f; }
#else
static BLDCDriver3PWM low_drv(PA0, PA1, PA2);
static LowsideCurrentSense low_cs(1.0f, 1.0f, PA0, PA1, PA2);
static void duty(float v) { low_drv.setPwm(v, 6, 12 - v); }
static bool high() { return low_cs.getPhaseCurrents().c > 1.2f; }
#endif
static void controls(const char* name, uint8_t top, uint8_t bottom, int lo, int hi) {
  at_top = top; at_bottom = bottom; delay(3);
  int n = 0;
  for (int k = 0; k < 1000; k++) { delayMicroseconds(97); n += high(); }
  check(name, n, lo, hi);
}
template <typename F> static float cost(F f);
static void timeRow(const char* name, float c);

static void checksLowSide() {
  forgetAdc();
  low_drv.voltage_power_supply = 12; low_drv.pwm_frequency = 25000;
  bool ok = low_drv.init();
  low_cs.linkDriver(&low_drv); low_drv.enable();
  ok = ok && low_cs.init();
  check("low side sensing on a timer without repetition counter: init()", ok, 1, 1);
  if (!ok) return;
  low_cs.offset_ia = low_cs.offset_ib = low_cs.offset_ic = 0;
  low_cs.gain_a = low_cs.gain_b = low_cs.gain_c = 1;
  startSignal(); duty(6); delay(5);
  controls("low side sensing, sensor always low: readings of 1000 that are high", 0, 0, 0, 0);
  controls("low side sensing, sensor always high: readings of 1000 that are high", 1, 1, 1000, 1000);
  for (int way = 0; way < 2; way++) {
    at_top = 0; at_bottom = 1; duty(6); delay(3);
    const int n = 20000; int wrong = 0, flips = 0; bool was = high();
    for (int i = 0; i < n; i++) {
      delayMicroseconds(90 + rnd(80));
      const bool h = high(); wrong += h; flips += h != was; was = h;
      if (way) { for (volatile uint32_t k = rnd(300); k; k = k - 1) {} duty(5 + (i % 3)); }
    }
    check(way ? "low side sensing, duty cycles written at any instant: wrong readings of 20000" : "low side sensing, no duty cycle written: wrong readings of 20000", wrong, 0, 0);
    if (way) info("  changes of side", flips);
  }
  adc_irqs = adc_irq_cycles = 0; delay(200);
  const uint32_t n = adc_irqs, c = adc_irq_cycles;
  info("ADC interrupts per second", n * 5.0f);
  if (n) timeRow("ADC interrupt of the low side sensing", (float)c / n);
  timeRow("LowsideCurrentSense::getPhaseCurrents()", cost([](int) { low_cs.getPhaseCurrents(); }));
  stopSignal();
}
#endif

// ================================================================ 2. time of each function
#ifndef SIM_BOARD
static volatile float sink;
template <typename F> static float cost(F f) {
  f(0);
  uint32_t sum = 0;
  for (int k = 0; k < 256; k++) { noInterrupts(); const uint32_t t = cycles(); f(k); sum += cycles() - t; interrupts(); }
  return sum / 256.0f;
}
static void timeRow(const char* name, float c) { logp.print("time "); logp.print(name); logp.print(" = "); logp.println(c, 1); }
class FakeWire : public TwoWire {
 public:
  FakeWire() : TwoWire(I2C_SDA, I2C_SCL) {}
  int read() override { return 0x55; }
};
static HallSensor hall(HALL_A, HALL_B, HALL_C, 15);
static void level(int pin, bool up) { if (up) pinMode(pin, INPUT_PULLUP); else { pinMode(pin, OUTPUT); digitalWrite(pin, LOW); } }

static void times() {
  info("CPU clock [MHz]", SystemCoreClock / 1e6f);
  timeRow("nothing (cost of the measure)", cost([](int k) { sink = k; }));
  timeRow("_sqrt()", cost([](int k) { sink = _sqrt(0.01f + k); }));
  timeRow("_sin()", cost([](int k) { sink = _sin(k * 0.0245f); }));
  timeRow("_sincos()", cost([](int k) { float s, c; _sincos(k * 0.0245f, &s, &c); sink = s + c; }));
  timeRow("_atan2()", cost([](int k) { sink = _atan2(k - 100.0f, 57.0f); }));
  { LowPassFilter f(0.005f); timeRow("LowPassFilter", cost([&](int k) { sink = f(k); })); }
  { PIDController p(1, 10, 0, 0, 10); timeRow("PIDController", cost([&](int k) { sink = p(k * 0.01f); })); }
  { FakeAngle a; a.init(); timeRow("Sensor::update()", cost([&](int k) { a.a = k * 0.0245f; a.update(); })); }
  { FakeSense cs;
    timeRow("getABCurrents(), 3 sensors", cost([&](int) { sink = cs.getABCurrents(cs.i).alpha; }));
    timeRow("getDCCurrent()", cost([&](int k) { sink = cs.getDCCurrent(0.01f + k * 0.0245f); }));
    timeRow("getFOCCurrents()", cost([&](int k) { sink = cs.getFOCCurrents(k * 0.0245f).q; }));
    cs.pinC = NOT_SET; cs.i.c = 0; setPhases(cs, 0);
    timeRow("getABCurrents(), 2 sensors", cost([&](int) { sink = cs.getABCurrents(cs.i).alpha; })); }
  { static const char* const N[5] = {"setPhaseVoltage(), sine", "setPhaseVoltage(), SVPWM", "setPhaseVoltage(), trapezoid 120", "setPhaseVoltage(), trapezoid 150", "setPhaseVoltage(), trapezoid 120 not centred"};
    static const FOCModulationType M[5] = {FOCModulationType::SinePWM, FOCModulationType::SpaceVectorPWM, FOCModulationType::Trapezoid_120, FOCModulationType::Trapezoid_150, FOCModulationType::Trapezoid_120};
    for (int j = 0; j < 5; j++) { Rig r; r.m.foc_modulation = M[j]; r.m.modulation_centered = j < 4; timeRow(N[j], cost([&](int k) { r.m.setPhaseVoltage(3, 0, k * 0.0245f); })); } }
  { static const char* const N[4] = {"loopFOC(), voltage", "loopFOC(), dc_current", "loopFOC(), foc_current", "loopFOC(), estimated_current"};
    for (int mode = 0; mode < 4; mode++) {
      Rig r; r.m.controller = MotionControlType::torque; r.m.torque_controller = (TorqueControlType)mode; r.m.current_sp = 0.5f;
      timeRow(N[mode], cost([&](int k) { r.ang.a = k * 0.0245f; r.m.loopFOC(); }));
    } }
  { pinMode(HALL_A, OUTPUT); EnablePins d; Rig r(&d); r.m.controller = MotionControlType::torque; r.m.torque_controller = TorqueControlType::voltage; r.m.current_sp = 0.5f;
    timeRow("loopFOC(), voltage, 3PWM driver with 3 enable pins", cost([&](int k) { r.ang.a = k * 0.0245f; r.m.loopFOC(); })); }
  { static const char* const N[4] = {"move(), velocity", "move(), angle", "move(), velocity open loop", "move(), angle open loop"};
    static const MotionControlType C[4] = {MotionControlType::velocity, MotionControlType::angle, MotionControlType::velocity_openloop, MotionControlType::angle_openloop};
    for (int j = 0; j < 4; j++) {
      Rig r; r.m.torque_controller = TorqueControlType::foc_current; r.m.controller = C[j];
      timeRow(N[j], cost([&](int k) { r.ang.a = k * 0.0245f; r.m.move(j == 3 ? 1000.0f : 5.0f); }));
    } }
  { Rig r; r.m.torque_controller = TorqueControlType::foc_current; r.m.controller = MotionControlType::velocity;
    timeRow("whole loop: loopFOC() and move(), foc_current, velocity", cost([&](int k) { r.ang.a = k * 0.0245f; r.m.loopFOC(); r.m.move(5); })); }
  { Rig r; r.m.torque_controller = TorqueControlType::estimated_current; r.m.controller = MotionControlType::velocity_openloop;
    timeRow("loopFOC(), estimated_current, open loop", cost([&](int) { r.m.loopFOC(); })); }
  { Rig r; r.m.torque_controller = TorqueControlType::dc_current; r.m.monitor_port = &nullp; r.m.monitor_downsample = 1; r.m.monitor_variables = _MON_CURR_Q;
    timeRow("monitor(), one current, text thrown away", cost([&](int) { r.m.monitor(); })); }
  { Commander c; BusyPort p("M\n", 0); timeRow("Commander::run(), nothing received", cost([&](int) { c.run(p, '\n'); })); }
  { static SPIClass spi; MagneticSensorSPI s(AS5147_SPI, HALL_C); s.init(&spi); timeRow("MagneticSensorSPI, without the transfer", cost([&](int) { s.update(); })); }
  { static FakeWire w; MagneticSensorI2C s(MT6701_I2C); s.init(&w); timeRow("MagneticSensorI2C, without the transfer", cost([&](int) { s.update(); })); w.end(); }
  { Rig r; r.m.Ualpha = 1; r.m.Ubeta = 0.5f; MXLEMMINGObserverSensor o(r.m); o.init();
    timeRow("MXLEMMINGObserverSensor::update()", cost([&](int k) { r.cs.i = {0.5f + 0.001f * k, 0.2f, -0.7f - 0.001f * k}; o.update(); }));
    SmoothingSensor s((Sensor&)r.ang, r.m); timeRow("SmoothingSensor::update()", cost([&](int k) { r.ang.a = k * 0.0245f; s.update(); })); }
  { static const int SEQ[6] = {1, 5, 4, 6, 2, 3};
    hall.init(); level(HALL_A, false); level(HALL_B, false); level(HALL_C, true); delay(1); hall.update();
    uint32_t sum = 0;
    for (int k = 1; k <= 120; k++) {
      const int st = SEQ[k % 6], ch = st ^ SEQ[(k + 5) % 6];
      noInterrupts(); level(HALL_A, st & 4); level(HALL_B, st & 2); level(HALL_C, st & 1); delayMicroseconds(200);
      const uint32_t t = cycles();
      if (ch & 4) hall.handleA(); else if (ch & 2) hall.handleB(); else hall.handleC();
      sum += cycles() - t; interrupts();
    }
    timeRow("HallSensor, interrupt of an edge", sum / 120.0f);
    timeRow("HallSensor::update(), without interrupts", cost([](int) { hall.update(); }));
    level(HALL_A, true); level(HALL_B, false); level(HALL_C, true); hall.update(); delay(100);
    level(HALL_C, false); hall.update(); delay(100); level(HALL_B, true); hall.update();  // the last edge took 100 ms: a speed is calculated
    timeRow("HallSensor::getVelocity()", cost([](int) { sink = hall.getVelocity(); })); }
  { analogReadResolution(10); InlineCurrentSense cs(1.0f, 1.0f, BUS_PIN, OTHER_PIN); cs.init();
    timeRow("InlineCurrentSense::getPhaseCurrents(), 2 sensors", cost([&](int) { sink = cs.getPhaseCurrents().a; }));
    forgetAdc(); _readRegularADCVoltage(BUS_PIN);
    timeRow("_readRegularADCVoltage()", cost([](int) { sink = _readRegularADCVoltage(BUS_PIN); })); }
}
#endif

#if F103 && !defined(SIM_BOARD)
// ---- gate pins (main supply off): a motor on TIM8, then the software 6PWM of src/phasecheck ----
static void checksTim8() {
  static BLDCDriver6PWM d(PC6, PA7, PC7, PB0, PC8, PB1);
  static LowsideCurrentSense cs(1.0f, 1.0f, PA2, PA3);
  d.voltage_power_supply = 12; d.pwm_frequency = 25000;
  bool ok = d.init();
  check("6PWM driver on TIM8: init()", ok, 1, 1);
  cs.linkDriver(&d); ok = ok && cs.init();
  check("low side sensing with the motor on TIM8: init()", ok, 1, 1);
  if (ok) {
    ADC_TypeDef* adc = ((Stm32CurrentSenseParams*)cs.params)->adc_handle->Instance;
    int n = 0;
#ifdef SIMPLEFOC_STM32_ADC_INTERRUPT
    for (int k = 0; k < 1000; k++) { const uint32_t was = adc_irqs; delayMicroseconds(97); n += adc_irqs != was; }
#else
    for (int k = 0; k < 1000; k++) { adc->SR = ~ADC_SR_JEOC; delayMicroseconds(97); n += (adc->SR & ADC_SR_JEOC) != 0; }
#endif
    info("low side sensing with the motor on TIM8: number of its ADC", adc == ADC1 ? 1 : adc == ADC2 ? 2 : 3);
    check("low side sensing with the motor on TIM8: new conversion every 97 us, of 1000", n, 1000, 1000);
  }
  d.disable(); TIM8->BDTR &= ~TIM_BDTR_MOE; TIM8->CR1 &= ~TIM_CR1_CEN;
}
extern int numTimersUsed, numMotorsUsed;  // of the library
static void timesSix() {
  numTimersUsed = numMotorsUsed = 0;  // the motors of the checks above are stopped: their timers are free again
  static BLDCDriver6PWM d(PA8, PA9, PC6, PC7, PB8, PB9);
  d.voltage_power_supply = 12; d.pwm_frequency = 16000; d.dead_zone = 0.01335f;
  if (!d.init()) { logp.println("info software 6PWM: init() failed"); return; }
  d.enable(); d.setPhaseState(PHASE_ON, PHASE_ON, PHASE_ON);
  timeRow("BLDCDriver6PWM::setPwm(), software 6PWM", cost([](int k) { d.setPwm(4 + k * 0.01f, 6, 7); }));
  d.disable();
  for (int p : {PA8, PA9, PC6, PC7, PB8, PB9}) pinMode(p, INPUT);
}
#endif

static void checksEncoder() {  // last: it keeps the timer 4
  static STM32HWEncoder e(20000, PB6, PB7);  // 80000 counts per turn
  e.init();
  check("STM32HWEncoder, 80000 counts per turn on a 16-bit timer: accepted", e.initialized, 0, 0);
  if (e.initialized) info("  the counter starts again after this number of counts", TIM4->ARR + 1.0f);
}

void setup() {
#ifdef SELF_HOLD_PIN
  pinMode(SELF_HOLD_PIN, OUTPUT); digitalWrite(SELF_HOLD_PIN, HIGH);
#endif
#if F103
  __HAL_RCC_ADC_CONFIG(RCC_ADCPCLK2_DIV6);  // 10.7 MHz: the variant leaves the ADC above its limit
#endif
#ifdef FIXCHECK_SERIAL
  Serial.setRx(PB4); Serial.setTx(PB3);  // ST-Link of the ESC1
#endif
#if defined(FIXCHECK_SERIAL) || defined(SIM_BOARD)
  Serial.begin(115200);
#endif
#ifdef SIM_BOARD
  sim_analog = [](int, int, double) { return F103 ? 0.1 : 0.375; };
#endif
  delay(3000);  // a probe that has just written the flash stops the cycle counter when it leaves
#ifndef SIM_BOARD
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);
  *(volatile uint32_t*)0xE0001000 |= 1u;
#endif
  logp.print("fixcheck, library "); logp.println(FIXCHECK_LIB);
  const float bus = analogRead(BUS_PIN) * 3.3f / 1024 * BUS_GAIN;
  info("bus voltage [V]", bus);
  if (bus > 6) { logp.println("BAD  main supply on: nothing is tried"); logp.println("TOTAL stopped"); logp.println("END"); fixcheck_magic = FIXCHECK_MAGIC; return; }
#if F103
  checksTimerChoice();
#endif
  checksAnalog(); checksWire(); checksCommander();
#ifndef SIM_BOARD
  times(); checksLowSide();
#if F103
  checksTim8(); timesSix();
#endif
#endif
  checksEncoder();
  logp.print("TOTAL ok "); logp.print(n_ok); logp.print(", BAD "); logp.println(n_bad);
  fixcheck_magic = FIXCHECK_MAGIC;
#if F103
  logp.println("info ADC channel of PA0 asked (no answer: the program stops here)");
  const float ch = _getADCChannelFromPinMap(PA_0);
  check("ADC channel of PA0", ch, 0, 0);
#endif
  logp.println("END");
#ifdef SIM_BOARD
  sim_end();
#endif
}

void loop() {
#ifdef FIXCHECK_SERIAL
  Serial.write((const uint8_t*)fixcheck_log, fixcheck_len);
#endif
  delay(5000);
}
