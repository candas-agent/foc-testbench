/**
 * Time of the library's loopFOC() on a board without FPU, to compare versions of SimpleFOC (simplefoc-work #134).
 * NO PERIPHERAL: no PWM, ADC or pin is configured, the motor cannot move. The motor, the filters, the controllers,
 * HallSensor::update, LowsideCurrentSense and BLDCDriver6PWM::setPwm are the library's; only the three functions that
 * touch the registers are replaced (linker option --wrap): they read and write variables in RAM.
 * Not counted: look-up of the ADC channel, timer registers, interrupts.
 *  1. cycles of loopFOC and of move(), per case;  2. compare values with fixed inputs and Ts, to compare two versions.
 * Results in the global `lc`, read by tools/loopcost.py.
 */
#include <Arduino.h>
#include <SimpleFOC.h>

#define LC_MAGIC 0x5E2F1341u
#define ARR 2000
#define VBUS 26.0f
#define N_IN 256
#define N_TRACE 1024
enum Case { C_FOC, C_FOC_DIFFERENT, C_FOC_3CS, C_FOC_SINE, C_DC, C_ESTIMATED, C_VOLTAGE, C_MOVE_VELOCITY, C_MOVE_ANGLE, N_CASES };

struct Results {
  uint32_t magic, state, cpu_hz, n_cases;
  uint32_t cycles[N_CASES][3];              // mean, min, max
  uint16_t trace[2][N_TRACE][3];            // compare values: same d and q settings, then different ones
} lc;

static volatile int32_t adc[4];             // what the injected ADC registers would hold
static volatile uint32_t ccr[3], arr = ARR - 1;
static const float ADC_CONV = 3.3f / 4096.0f;

extern "C" {
__attribute__((noinline)) void __wrap__Z19_writeDutyCycle6PWMfffP10PhaseStatePv(float a, float b, float c, PhaseState* s, void*) {
  uint32_t d1 = a * (arr + 1), d2 = b * (arr + 1), d3 = c * (arr + 1);
  if (s[0] == PhaseState::PHASE_OFF) d1 = 0;
  if (s[1] == PhaseState::PHASE_OFF) d2 = 0;
  if (s[2] == PhaseState::PHASE_OFF) d3 = 0;
  ccr[0] = d1; ccr[1] = d2; ccr[2] = d3;
}
__attribute__((noinline)) float __wrap__Z22_readADCVoltageLowSideiPKv(int pin, const void*) { return adc[pin] * ADC_CONV; }
__attribute__((noinline)) void __wrap__Z30_startADC3PinConversionLowSidev() {}
}

static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }
static uint32_t empty_cost;

BLDCDriver6PWM driver(1, 2, 3, 4, 5, 6);
LowsideCurrentSense cs2(0.0108f, -2.5f, 1, 2), cs3(0.0108f, -2.5f, 1, 2, 3);

struct RamHall : HallSensor {               // the edges that the pins would have given
  RamHall() : HallSensor(1, 2, 3, 15) {}
  long edge_ts = 0, edge_diff = 35000;
  float getVelocity() override {
    if ((long)(_micros() - edge_ts) > edge_diff * 2) return 0;
    return direction * (_2PI / (float)cpr) / (edge_diff / 1000000.0f);
  }
} hall;
BLDCMotor motor(15);
static int32_t in_adc[N_IN][3];

static void fixedTime() {
  motor.PID_current_q.Ts = motor.PID_current_d.Ts = motor.LPF_current_q.Ts = motor.LPF_current_d.Ts = 354e-6f;
}
static void settings(bool different) {
  const float bw = 100;                     // [Hz], as on the bench
  motor.PID_current_q = PIDController(0.4e-3f * _2PI * bw, 0.17f * _2PI * bw, 0, NOT_SET, motor.voltage_limit);
  motor.PID_current_d = motor.PID_current_q;
  motor.LPF_current_q = LowPassFilter(1 / (_2PI * bw * 5));
  motor.LPF_current_d = motor.LPF_current_q;
#ifdef LOOPCOST_FIXED_TS                    // sampling time given by the user, library not modified: no clock read in the controllers
  fixedTime();
  motor.PID_velocity.Ts = motor.LPF_velocity.Ts = motor.P_angle.Ts = motor.LPF_angle.Ts = 354e-6f;
#endif
  if (!different) return;
  motor.PID_current_d.P *= 0.7f; motor.PID_current_d.I *= 1.3f;
  motor.PID_current_q.D = 1e-6f; motor.PID_current_d.D = 2e-6f;
  motor.PID_current_q.output_ramp = 20000; motor.PID_current_d.output_ramp = 10000;
  motor.LPF_current_d.Tf *= 2;
}
static void input(int i) {
  i %= N_IN;
  hall.electric_sector = i % 6;
  hall.electric_rotations = 40 + i / 6;
  for (int k = 0; k < 3; k++) adc[k + 1] = in_adc[i][k];
}

static void run(int c, bool move) {
  uint32_t sum = 0, lo = 0xFFFFFFFFu, hi = 0;
  const int n = 8 * N_IN;
  for (int i = -32; i < n; i++) {           // the first loops are not counted
    input(i + 32);
    hall.edge_ts = _micros();
    if (move) motor.loopFOC(); else motor.current_sp = 0.8f;
    const uint32_t t0 = cycles();
    if (move) motor.move(); else motor.loopFOC();
    const uint32_t t = cycles() - t0 - empty_cost;
    if (i < 0) continue;
    sum += t; if (t < lo) lo = t; if (t > hi) hi = t;
  }
  lc.cycles[c][0] = sum / n; lc.cycles[c][1] = lo; lc.cycles[c][2] = hi;
}

void setup() {
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);  // DEMCR.TRCENA
  *(volatile uint32_t*)0xE0001004 = 0;
  *(volatile uint32_t*)0xE0001000 |= 1u;          // DWT_CYCCNT on
  lc.magic = LC_MAGIC; lc.cpu_hz = SystemCoreClock; lc.n_cases = N_CASES;
  empty_cost = 0xFFFFFFFFu;
  for (int i = 0; i < 32; i++) { const uint32_t t0 = cycles(), t = cycles() - t0; if (t < empty_cost) empty_cost = t; }

  uint32_t g = 1;
  for (int i = 0; i < N_IN; i++) {          // 0.8 A on q at the angle of input(i), with a few codes of noise
    const float el = -(float)(i % 6) * _PI_3 - 2.09f;
    for (int k = 0; k < 3; k++) {
      g ^= g << 13; g ^= g >> 17; g ^= g << 5;
      in_adc[i][k] = 2048 + (int32_t)(0.8f * sinf(el - k * _120_D2R) * 0.0108f * 2.5f / ADC_CONV) + (int32_t)(g >> 8) % 5 - 2;
    }
  }
  driver.voltage_power_supply = driver.voltage_limit = VBUS;   // init() is not called: it would configure the timer
  driver.initialized = true;
  driver.setPhaseState(PhaseState::PHASE_ON, PhaseState::PHASE_ON, PhaseState::PHASE_ON);
  for (LowsideCurrentSense* c : {&cs2, &cs3}) {
    c->offset_ia = c->offset_ib = c->offset_ic = 2048 * ADC_CONV;
    c->linkDriver(&driver);
    c->initialized = true;
  }
  hall.direction = Direction::CW;
  hall.use_interrupt = true;                // update() copies the state, reads no pin
  motor.linkDriver(&driver); motor.linkSensor(&hall); motor.linkCurrentSense(&cs2);
  motor.foc_modulation = FOCModulationType::SpaceVectorPWM;
  motor.sensor_direction = Direction::CCW;
  motor.zero_electric_angle = 2.09f;
  motor.voltage_limit = VBUS / _SQRT3;
  motor.current_limit = 2;
  motor.PID_velocity.limit = motor.current_limit;
  motor.phase_resistance = 0.155f; motor.KV_rating = 17; motor.axis_inductance = {0.36e-3f, 0.43e-3f};
  motor.controller = MotionControlType::torque;
  motor.motor_status = FOCMotorStatus::motor_ready;
  motor.enabled = 1;                        // a variable: enable() is not called

  lc.state = 1;
  motor.torque_controller = TorqueControlType::foc_current;
  settings(false); run(C_FOC, false);
  settings(true); run(C_FOC_DIFFERENT, false);
  settings(false); motor.linkCurrentSense(&cs3); run(C_FOC_3CS, false); motor.linkCurrentSense(&cs2);
  settings(false); motor.foc_modulation = FOCModulationType::SinePWM; run(C_FOC_SINE, false);
  motor.foc_modulation = FOCModulationType::SpaceVectorPWM;
  settings(false); motor.torque_controller = TorqueControlType::dc_current; run(C_DC, false);
  settings(false); motor.torque_controller = TorqueControlType::estimated_current; run(C_ESTIMATED, false);
  settings(false); motor.torque_controller = TorqueControlType::voltage; run(C_VOLTAGE, false);
  motor.torque_controller = TorqueControlType::foc_current;
  settings(false); motor.controller = MotionControlType::velocity; motor.target = 2; run(C_MOVE_VELOCITY, true);
  settings(false); motor.controller = MotionControlType::angle; motor.target = 1; run(C_MOVE_ANGLE, true);

  lc.state = 2;
  motor.controller = MotionControlType::torque;
  for (int d = 0; d < 2; d++) {
    settings(d);
    fixedTime();
    for (int i = 0; i < N_TRACE; i++) {
      input(i);
      motor.current_sp = i & 256 ? -0.5f : 0.8f;
      motor.loopFOC();
      for (int k = 0; k < 3; k++) lc.trace[d][i][k] = ccr[k];
    }
  }
  lc.state = 5;
}

void loop() {}
