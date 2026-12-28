// Calculations of the library on a grid of inputs, one CRC32 of all the result bits per function: the same code runs on a
// board (src/armbits/armbits_main.cpp) and on an ARM Linux machine (tools/armbits_host.py), the CRCs must be equal.
// Compute only: the driver is a fake one, no pin and no timer is used.
#pragma once
#include <BLDCMotor.h>
#include <common/base_classes/CurrentSense.h>
#include <common/foc_utils.h>
#include <common/lowpass_filter.h>
#include <common/pid.h>
#include <string.h>

struct Crc {
  uint32_t c = 0xFFFFFFFFu;
  uint32_t n = 0;
  void add(float v) {
    uint32_t b;
    memcpy(&b, &v, 4);
    if (v != v) b = 0x7FC00000u;  // the sign of a NaN means nothing
    c ^= b;
    for (int k = 0; k < 32; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
    n++;
  }
};

class FakeDriver : public BLDCDriver {
 public:
  float a = 0, b = 0, c = 0;
  int init() override { initialized = true; return 1; }
  void enable() override {}
  void disable() override {}
  void setPwm(float Ua, float Ub, float Uc) override { a = Ua; b = Ub; c = Uc; }
  void setPhaseState(PhaseState, PhaseState, PhaseState) override {}
};

class FakeSense : public CurrentSense {
 public:
  PhaseCurrent_s now = {0, 0, 0};
  FakeSense() { driver_type = DriverType::BLDC; }
  int init() override { return 1; }
  PhaseCurrent_s getPhaseCurrents() override { return now; }
};

// inputs: products of an integer and a constant, exact or rounded once, the same everywhere
static volatile float STEP_ANGLE = 0.0123f, STEP_V = 0.37f, STEP_BIG = 97.0f;

// report(name, crc, number of results)
template <class R> void armbits(R report) {
  { Crc s, c; for (int k = 0; k < 4000; k++) { const float a = k * STEP_ANGLE; s.add(_sin(a)); c.add(_cos(a)); } report("sin", s); report("cos", c); }
  { Crc s, c; for (int k = 1; k < 2000; k++) { const float a = -k * STEP_ANGLE; s.add(_sin(a)); c.add(_cos(a)); } report("sin_negative", s); report("cos_negative", c); }
  { Crc r; for (int i = -40; i <= 40; i++) for (int j = -40; j <= 40; j++) r.add(_atan2(i * STEP_V, j * STEP_V)); report("atan2", r); }
  { Crc r; for (int k = 0; k < 4000; k++) r.add(_sqrt(k * STEP_V)); report("sqrt", r); }
  { Crc r; for (int k = -3000; k < 3000; k++) { r.add(_normalizeAngle(k * STEP_ANGLE)); r.add(_normalizeAngle(k * STEP_BIG)); } report("normalizeAngle", r); }
  { Crc r; for (int k = -2000; k < 2000; k++) r.add(_electricalAngle(k * STEP_ANGLE, 7)); report("electricalAngle", r); }
  {
    PIDController pid(0.8f, 12.0f, 0.001f, 900.0f, 5.0f, 0.0005f);
    Crc r;
    for (int k = 0; k < 4000; k++) r.add(pid(_sin(k * STEP_ANGLE) * 4.0f));
    report("pid", r);
  }
  {
    LowPassFilter lpf(0.004f, 0.0005f);
    Crc r;
    for (int k = 0; k < 4000; k++) r.add(lpf((k / 50) % 2 ? 3.3f : -1.1f));
    report("low_pass", r);
  }
  {
    static FakeSense cs;
    Crc dq, dc;
    for (int k = 0; k < 2000; k++) {
      const float th = k * STEP_ANGLE;
      cs.now = {_cos(th), -0.5f * _cos(th), 0.3f * _sin(th)};
      const DQCurrent_s i = cs.getFOCCurrents(th);
      dq.add(i.d);
      dq.add(i.q);
      dc.add(cs.getDCCurrent(th));
    }
    report("park", dq);
    report("dc_current", dc);
  }
  static FakeDriver driver;
  static BLDCMotor motor(7);
  driver.voltage_power_supply = 12;
  driver.voltage_limit = 8;
  driver.init();
  motor.linkDriver(&driver);
  const struct { FOCModulationType type; const char* name; } modes[] = {
      {FOCModulationType::SinePWM, "sine_pwm"}, {FOCModulationType::SpaceVectorPWM, "space_vector_pwm"},
      {FOCModulationType::Trapezoid_120, "trapezoid_120"}, {FOCModulationType::Trapezoid_150, "trapezoid_150"}};
  for (const auto& m : modes) {
    motor.foc_modulation = m.type;
    Crc r;
    for (int k = -500; k < 1500; k++) {
      motor.setPhaseVoltage((k % 13) * STEP_V, (k % 7) * STEP_V, k * STEP_ANGLE);
      r.add(driver.a);
      r.add(driver.b);
      r.add(driver.c);
    }
    report(m.name, r);
  }
}
