/**
 * Time of BLDCMotor::setPhaseVoltage() of the pinned library with its dead-time compensation off and on, sine PWM and SVPWM
 * (Candas1/simplefoc-work#7). One env per library version: linear ramp (dtcost_ramp_*), U * i / (|i| + a) (dtcost_formula_*).
 * NO PERIPHERAL: the driver below only keeps the three voltages, no PWM, ADC or pin is configured, the motor cannot move.
 * Results in the global `dt_cost`, read by tools/dtcost_read.py.
 */
#include <Arduino.h>
#include <SimpleFOC.h>

static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }  // DWT_CYCCNT

class NoDriver : public BLDCDriver {
 public:
  float a = 0, b = 0, c = 0;
  int init() override { initialized = true; return 1; }
  void enable() override {}
  void disable() override {}
  void setPwm(float Ua, float Ub, float Uc) override { a = Ua; b = Ub; c = Uc; }
  void setPhaseState(PhaseState, PhaseState, PhaseState) override {}
};

#define DTCOST_MAGIC 0x31DC0D70u
struct Results {
  uint32_t magic, state, cpu_hz, n;  // state 1: running, 5: done; n: calls per case
  uint32_t cyc[4][3];                // mean / min / max [cycles]: sine off, sine on, SVPWM off, SVPWM on
  float sum[4];                      // sum of |Ua| + |Ub| + |Uc| of the case, tells two library versions apart
} dt_cost;

static NoDriver driver;
static BLDCMotor motor(15);

void setup() {
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);  // DEMCR.TRCENA
  *(volatile uint32_t*)0xE0001004 = 0;
  *(volatile uint32_t*)0xE0001000 |= 1u;          // DWT_CYCCNT on
  Results& r = dt_cost;
  r.magic = DTCOST_MAGIC; r.state = 1; r.cpu_hz = SystemCoreClock;
  uint32_t empty = 0xFFFFFFFFu;
  for (int i = 0; i < 32; i++) { const uint32_t t0 = cycles(), t = cycles() - t0; if (t < empty) empty = t; }
  driver.voltage_power_supply = driver.voltage_limit = 26;
  motor.driver = &driver;
  motor.torque_controller = TorqueControlType::foc_current;
  motor.motor_status = FOCMotorStatus::motor_ready;
  motor.deadtime_comp_threshold = 0.13f;
  const int A = 64;
  static const float current[4] = {0.05f, 0.4f, 1.0f, -0.4f};
  r.n = A * 4;
  for (int k = 0; k < 4; k++) {
    motor.foc_modulation = k < 2 ? FOCModulationType::SinePWM : FOCModulationType::SpaceVectorPWM;
    motor.deadtime_compensation = k & 1 ? 0.43f : 0;
    uint32_t total = 0, lo = 0xFFFFFFFFu, hi = 0;
    for (int j = 0; j < 4; j++) for (int i = 0; i < A; i++) {
      motor.deadtime_comp_current.q = current[j]; motor.deadtime_comp_current.d = 0.02f;
      const float angle = (i + 0.37f) * (_2PI / A);
      noInterrupts();
      const uint32_t t0 = cycles();
      motor.setPhaseVoltage(0.7f, 0.05f, angle);
      const uint32_t t = cycles() - t0 - empty;
      interrupts();
      total += t; if (t < lo) lo = t; if (t > hi) hi = t;
      r.sum[k] += fabsf(driver.a) + fabsf(driver.b) + fabsf(driver.c);
    }
    r.cyc[k][0] = total / r.n; r.cyc[k][1] = lo; r.cyc[k][2] = hi;
  }
  r.state = 5;
}

void loop() {}
