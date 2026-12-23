/**
 * Cost on the target of simplefoc/Arduino-FOC#529 (_sign, _round, _constrain as functions). NO PERIPHERAL: the driver,
 * the current sense and the sensor are objects in memory (no PWM, no ADC, no pin): the motor cannot move, safe with the
 * main supply on or off. The library code measured is the real one (BLDCMotor, FOCMotor, PIDController).
 * One env per library version (platformio.ini, macros529_*), same sketch; tools/macros529_read.py compares them.
 * Cycles: DWT, interrupts off, call included, same inputs for every version. Results in the global `m529`.
 */
#include <Arduino.h>
#include <SimpleFOC.h>
#include <string.h>
#include "sign_variants.h"
#ifdef BOARD_STM32F103_SPLIT
#include "board_stm32f103_split.h"
#endif

#define M529_MAGIC 0x5E2F0529u
#define N_CASES 32
#define N_IN 256

struct M529 {
  uint32_t magic, state, cpu_hz, n_cases;   // state 1: done
  uint32_t mean[N_CASES], mn[N_CASES];      // same order as CASES in tools/macros529_read.py
  int32_t sign[4][6];                       // library, two tests, zero + signbit, bits: -2.5, -0.1, -0.0, 0, 0.1, 2.5
  float nan_constrained;                    // _constrain(NAN, -1, 1)
};
extern "C" { volatile M529 m529; }

static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }
static uint32_t empty_cost;
static uint32_t case_n;
static volatile float sink;

template <typename F>
static void measure(F fn) {  // first call not counted: flash buffer cold
  uint32_t sum = 0, best = 0xFFFFFFFFu;
  for (int k = -1; k < N_IN; k++) {
    int i = k < 0 ? 0 : k;
    __disable_irq();
    uint32_t t0 = cycles();
    fn(i);
    uint32_t t = cycles() - t0 - empty_cost;
    __enable_irq();
    if (k < 0) continue;
    sum += t;
    if (t < best) best = t;
  }
  m529.mean[case_n] = (sum + N_IN / 2) / N_IN;
  m529.mn[case_n] = best;
  case_n++;
}

// BLDCDriver6PWM::setPwm() without the last call, which writes the timer
class MemoryDriver : public BLDCDriver {
 public:
  int init() override { initialized = true; return 1; }
  void enable() override {}
  void disable() override {}
  void setPhaseState(PhaseState, PhaseState, PhaseState) override {}
  void setPwm(float Ua, float Ub, float Uc) override {
    Ua = _constrain(Ua, 0, voltage_limit);
    Ub = _constrain(Ub, 0, voltage_limit);
    Uc = _constrain(Uc, 0, voltage_limit);
    dc_a = _constrain(Ua / voltage_power_supply, 0.0f , 1.0f );
    dc_b = _constrain(Ub / voltage_power_supply, 0.0f , 1.0f );
    dc_c = _constrain(Uc / voltage_power_supply, 0.0f , 1.0f );
  }
};
class MemoryCurrentSense : public CurrentSense {
 public:
  PhaseCurrent_s in = {0.31f, -0.12f, -0.19f};
  int init() override { initialized = true; return 1; }
  PhaseCurrent_s getPhaseCurrents() override { return in; }
};
class MemorySensor : public Sensor {
 public:
  float angle = 0.5f;
  void init() override { Sensor::init(); }  // public
  float getSensorAngle() override {
    angle += 0.002f;
    if (angle > _2PI) angle -= _2PI;
    return angle;
  }
};

static MemoryDriver driver;
static MemoryCurrentSense cs;
static MemorySensor sensor;
static BLDCMotor motor(15);
static PIDController pid(0.5f, 10.0f, 0.0f, 0.0f, 1.0f);
static float in[N_IN];

static void foc(TorqueControlType torque, FOCModulationType modulation) {
  motor.foc_modulation = modulation;
  motor.updateTorqueControlType(torque);
  motor.current_sp = 0.3f;
  measure([](int) { motor.loopFOC(); });
}
static void motion(MotionControlType type, float target) {
  motor.updateMotionControlType(type);
  static float t;
  t = target;
  measure([](int) { motor.move(t); });
}

void setup() {
#ifdef SELF_HOLD_PIN
  pinMode(SELF_HOLD_PIN, OUTPUT);     // F103 mainboard: power latch
  digitalWrite(SELF_HOLD_PIN, HIGH);
#endif
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);  // DEMCR.TRCENA
  *(volatile uint32_t*)0xE0001000 |= 1u;          // DWT_CYCCNT on
  m529.cpu_hz = SystemCoreClock;
  empty_cost = 0xFFFFFFFFu;
  for (int i = 0; i < 32; i++) { uint32_t t0 = cycles(); uint32_t t = cycles() - t0; if (t < empty_cost) empty_cost = t; }

  // 0-15: _sign library, two tests, zero + signbit, bits x (negative, zero, positive); then _constrain, _round
  int (*const signs[4])(float) = {signLibrary, signTwoTests, signZeroSignbit, signBits};
  static int (*volatile sign_fn)(float);
  static const float probe[6] = {-2.5f, -0.1f, -0.0f, 0.0f, 0.1f, 2.5f};
  for (int v = 0; v < 4; v++) {
    sign_fn = signs[v];
    for (int s = -1; s <= 1; s++) {
      for (int i = 0; i < N_IN; i++) in[i] = s * (0.01f + 0.037f * i);
      measure([](int i) { sink = sign_fn(in[i]); });
    }
    for (int i = 0; i < 6; i++) m529.sign[v][i] = signs[v](probe[i]);
  }
  for (int s = -1; s <= 1; s++) {  // below the low limit, inside, above the high limit
    for (int i = 0; i < N_IN; i++) in[i] = s * 2.0f + 0.003f * (i - 128);
    measure([](int i) { sink = constrainLibrary(in[i], -1.0f, 1.0f); });
  }
  for (int i = 0; i < N_IN; i++) in[i] = 0.37f * (i - 128);
  measure([](int i) { sink = roundLibrary(in[i]); });
  volatile float not_a_number = NAN;
  m529.nan_constrained = constrainLibrary(not_a_number, -1.0f, 1.0f);

  // 16: PID, 17: setPwm
  for (int i = 0; i < N_IN; i++) in[i] = 0.01f * (i - 128);
  measure([](int i) { sink = pid(in[i]); });
  driver.voltage_power_supply = 24;
  driver.voltage_limit = 12;
  driver.init();
  cs.init();
  measure([](int i) { driver.setPwm(6.0f + in[i], 6.0f, 6.0f - in[i]); });

  // the motor as after init() and initFOC(), without the alignment
  motor.linkDriver(&driver);
  cs.linkDriver(&driver);
  motor.linkCurrentSense(&cs);
  motor.linkSensor(&sensor);
  sensor.init();
  motor.voltage_limit = 6;
  motor.current_limit = 2;
  motor.velocity_limit = 20;
  motor.sensor_direction = Direction::CW;
  motor.zero_electric_angle = 1.0f;
  motor.enabled = 1;
  motor.motor_status = FOCMotorStatus::motor_ready;
  motor.updateVelocityLimit(motor.velocity_limit);
  motor.controller = MotionControlType::torque;

  // 18-21: loopFOC()
  foc(TorqueControlType::voltage, FOCModulationType::SinePWM);
  foc(TorqueControlType::voltage, FOCModulationType::SpaceVectorPWM);
  foc(TorqueControlType::foc_current, FOCModulationType::SinePWM);
  foc(TorqueControlType::foc_current, FOCModulationType::SpaceVectorPWM);
  // 22-26: move()
  motion(MotionControlType::torque, 0.3f);
  motion(MotionControlType::velocity, 5.0f);
  motion(MotionControlType::angle, 3.0f);
  motor.shaft_angle = 0;
  motion(MotionControlType::angle_openloop, 1000.0f);   // turns towards a far target: _sign > 0
  motor.shaft_angle = 0;
  motion(MotionControlType::angle_openloop, -1000.0f);  // _sign < 0

  m529.n_cases = case_n;
  m529.magic = M529_MAGIC;
  m529.state = 1;
}

void loop() {}
