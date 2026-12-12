// simplefoc-work #56: _atan2(0, 0) returns NaN. Host reproduction with the real SimpleFOC sources (BLDCMotor loop,
// Sensor, filters, PID) and the drivers' LinearHall / MXLEMMINGObserverSensor, a dummy driver and current sense.
//   ./build.sh <Arduino-FOC checkout> <Arduino-FOC-drivers checkout> && ./nan_test
#include <stdio.h>
#include <cfloat>
#define protected public  // test only: read the PID integral and the sensor states
#include <math.h>
#include "BLDCMotor.h"
#include "common/base_classes/BLDCDriver.h"
#include "common/base_classes/CurrentSense.h"
#include "encoders/linearhall/LinearHall.h"
#include "encoders/MXLEMMING_observer/MXLEMMINGObserverSensor.h"

// --- time and Arduino stubs: time advances only through the loop below (and delay())
static unsigned long now_us = 1000;
unsigned long micros() { return now_us; }
unsigned long millis() { return now_us / 1000; }
void delay(unsigned long ms) { now_us += ms * 1000; }
void delayMicroseconds(unsigned int us) { now_us += us; }
void pinMode(int, int) {}
void digitalWrite(int, int) {}
int digitalRead(int) { return 0; }
void attachInterrupt(int, void (*)(), int) {}
int analogRead(int) { return 0; }
static Stream serial_stub;
Stream& Serial = serial_stub;

// --- linear hall signals: constant (sensors at rest or not powered) or a rotating field
static bool hall_rotating = false;
static float hall_el = 0;  // electrical angle of the field
static int hall_rest_a = 2048, hall_rest_b = 2048;
void ReadLinearHalls(int, int, int* a, int* b) {
  if (!hall_rotating) { *a = hall_rest_a; *b = hall_rest_b; return; }
  *a = 2048 + (int)lroundf(800 * sinf(hall_el));  // 90 deg spacing: atan2(a, b) = el
  *b = 2048 + (int)lroundf(800 * cosf(hall_el));
}

class DummyDriver : public BLDCDriver {
 public:
  float last[3] = {0, 0, 0};
  int init() override { initialized = true; return 1; }
  void enable() override {}
  void disable() override {}
  void setPwm(float Ua, float Ub, float Uc) override { last[0] = Ua; last[1] = Ub; last[2] = Uc; }
  void setPhaseState(PhaseState, PhaseState, PhaseState) override {}
};

class DummyCS : public CurrentSense {
 public:
  float ia = 0, ib = 0, ic = 0;
  int init() override { initialized = true; return 1; }
  PhaseCurrent_s getPhaseCurrents() override { return {ia, ib, ic}; }
};

static const char* nan_or(float x) { static char b[8][32]; static int k; k = (k + 1) & 7; if (isnan(x)) return "NaN"; snprintf(b[k], 32, "%.4f", x); return b[k]; }

static void setup_motor(BLDCMotor& m, DummyDriver& d) {
  d.voltage_power_supply = 12;
  d.voltage_limit = 12;
  d.init();
  m.linkDriver(&d);
  m.voltage_limit = 2;
  m.velocity_limit = 20;
  m.sensor_direction = Direction::CW;  // skip the alignment (no movement needed)
  m.zero_electric_angle = 0;
}

static void test_atan2() {
  printf("== _atan2\n");
  float cases[][2] = {{0, 0}, {-0.0f, 0}, {0, -0.0f}, {1e-30f, 0}, {0, 1e-30f}, {FLT_MIN, FLT_MIN}, {1e-45f, 1e-45f}};
  for (auto& c : cases) printf("  _atan2(%g, %g) = %s   (atan2f %g)\n", c[0], c[1], nan_or(_atan2(c[0], c[1])), atan2f(c[0], c[1]));
}

// motor loop: 1 kHz, `steps` loops; prints a few states
static void run(BLDCMotor& m, int steps, const char* tag, float w_el = 0) {
  for (int i = 0; i < steps; i++) {
    now_us += 1000;
    hall_el += w_el * 1e-3f;
    m.loopFOC();
    m.move();
  }
  DummyDriver* d = (DummyDriver*)m.driver;
  printf("  [status %d enabled %d target %.2f current_sp %s P %.2f limit %.2f]\n", (int)m.motor_status, (int)m.enabled, m.target, nan_or(m.current_sp), m.PID_velocity.P, m.PID_velocity.limit);
  printf("  %-34s shaft_angle %s  shaft_velocity %s  el_angle %s  Uq %s  PID_vel.integral %s  Ua %s\n", tag,
         nan_or(m.shaft_angle), nan_or(m.shaft_velocity), nan_or(m.electrical_angle), nan_or(m.voltage.q),
         nan_or(m.PID_velocity.integral_prev), nan_or(d->last[0]));
}

// LinearHall initialised with centres equal to the readings (sensors at rest after a centre calibration)
static void test_linearhall_centres(MotionControlType mc) {
  printf("== LinearHall: init(centerA, centerB) = readings, %s mode, target 2\n", mc == MotionControlType::angle ? "angle" : "velocity");
  hall_rotating = false; hall_el = 0;
  LinearHall s(0, 1, 15);
  s.init(hall_rest_a, hall_rest_b);
  BLDCMotor m(15); DummyDriver d; setup_motor(m, d);
  m.controller = mc;
  m.PID_velocity.P = 0.2f; m.PID_velocity.I = 2; m.LPF_velocity.Tf = 0.01f;
  m.linkSensor(&s);
  m.init(); m.initFOC();
  m.target = 2;
  run(m, 50, "signals constant (a = b = 0)");
  hall_rotating = true;
  run(m, 50, "field rotating 1 rad/s (+50 ms)", 15);
  run(m, 1000, "field rotating 1 rad/s (+1 s)", 15);
  if (mc == MotionControlType::angle) printf("    LPF_angle.y_prev %s\n", nan_or(m.LPF_angle.y_prev));
}

// LinearHall::init(motor) while the rotor does not move (driver off, rotor blocked, sensors not powered)
static void test_linearhall_init_motor() {
  printf("== LinearHall: init(motor) with a rotor that does not move\n");
  hall_rotating = false; hall_el = 0;
  LinearHall s(0, 1, 15);
  BLDCMotor m(15); DummyDriver d; setup_motor(m, d);
  m.controller = MotionControlType::velocity;
  m.PID_velocity.P = 0.2f; m.PID_velocity.I = 2; m.LPF_velocity.Tf = 0.01f;
  m.init();
  s.init(&m);
  printf("  centerA %d centerB %d amplitude_ratio %s\n", s.centerA, s.centerB, nan_or(s.amplitude_ratio));
  m.linkSensor(&s);
  m.initFOC();
  m.target = 2;
  run(m, 50, "signals constant");
  hall_rotating = true;
  run(m, 1000, "field rotating 1 rad/s (+1 s)", 15);
  run(m, 1000, "field rotating 1 rad/s (+2 s)", 15);
}

// MXLEMMING: first observer update with U = 0 and I = 0 exactly
static void test_mxlemming(bool zero_first) {
  printf("== MXLEMMING observer, torque mode (voltage), first update %s\n", zero_first ? "U = 0, I = 0" : "I != 0");
  BLDCMotor m(15, 0.17f, 16, 0.0003f); DummyDriver d; setup_motor(m, d);
  DummyCS cs; cs.init(); cs.skip_align = true; m.linkCurrentSense(&cs);
  m.torque_controller = TorqueControlType::voltage;
  m.controller = MotionControlType::torque;
  MXLEMMINGObserverSensor s(m);
  m.linkSensor(&s);
  cs.ia = zero_first ? 0 : 0.01f; cs.ib = zero_first ? 0 : -0.005f; cs.ic = -cs.ia - cs.ib;  // also seen by initFOC's update()
  m.init();
  s.init();
  m.initFOC();
  m.target = 0;
  run(m, 1, "first loop");
  printf("    flux_alpha %s flux_beta %s electrical_angle %s angle_track %s\n", nan_or(s.flux_alpha), nan_or(s.flux_beta),
         nan_or(s.electrical_angle), nan_or(s.angle_track));
  m.target = 0.5f; cs.ia = 0.3f; cs.ib = -0.15f; cs.ic = -0.15f;
  run(m, 1000, "then U and I non zero (+1 s)");
  printf("    flux_alpha %s flux_beta %s electrical_angle %s angle_track %s\n", nan_or(s.flux_alpha), nan_or(s.flux_beta),
         nan_or(s.electrical_angle), nan_or(s.angle_track));
}

int main() {
  test_atan2();
  test_linearhall_centres(MotionControlType::velocity);
  test_linearhall_centres(MotionControlType::angle);
  test_linearhall_init_motor();
  test_mxlemming(true);
  test_mxlemming(false);
}
