// Random scenarios of loopFOC / move / monitor on a fake motor (sensor, currents, clock), to compare two versions of
// SimpleFOC value by value. Prints nothing; the trace goes to the file given as argument, read by compare.py.
//   loopfoc_equiv <trace file> [cases] [first seed]
#include <Arduino.h>
#include <BLDCMotor.h>
#include <StepperMotor.h>
#include <HybridStepperMotor.h>
#include <stdio.h>
#include <stdlib.h>

static unsigned long now_us = 1000;
unsigned long micros() { return now_us; }
unsigned long millis() { return now_us / 1000; }
void delay(unsigned long ms) { now_us += ms * 1000; }
void delayMicroseconds(unsigned int us) { now_us += us; }

static uint32_t g = 1;
static uint32_t rnd() { g ^= g << 13; g ^= g >> 17; g ^= g << 5; return g; }
static bool one(uint32_t n) { return rnd() % n == 0; }
static float urand(float lo, float hi) { return lo + (hi - lo) * (rnd() >> 8) * (1.0f / 16777216.0f); }

static float rotor = 0, noise[3];
struct FakeSensor : Sensor { void init() override { Sensor::init(); } float getSensorAngle() override { return _normalizeAngle(rotor); } };
struct Fake3 : BLDCDriver {
  float u[3] = {};
  int init() override { return initialized = true; }
  void enable() override {}
  void disable() override {}
  void setPwm(float a, float b, float c) override { u[0] = a; u[1] = b; u[2] = c; }
  void setPhaseState(PhaseState, PhaseState, PhaseState) override {}
};
struct Fake2 : StepperDriver {
  float u[2] = {};
  int init() override { return initialized = true; }
  void enable() override {}
  void disable() override {}
  void setPwm(float a, float b) override { u[0] = a; u[1] = b; }
  void setPhaseState(PhaseState, PhaseState) override {}
};
static int n_currents = 3;
struct FakeCs : CurrentSense {
  int init() override { return initialized = true; }
  PhaseCurrent_s getPhaseCurrents() override {
    PhaseCurrent_s p = {noise[0], noise[1], -noise[0] - noise[1] + noise[2] * 0.01f};
    if (n_currents == 2) p.c = 0;
    return p;
  }
};
struct Port : Print {
  double sum = 0;
  void out(const char* x) override { while (*x) sum += *x++; }
};

Stream no_serial;
Stream& Serial = no_serial;

static FILE* out;
struct Rec { int32_t seed, step; float v[12]; uint32_t t[2]; };

static float gain(float lo, float hi) { return one(6) ? 0.0f : urand(lo, hi); }
static float ts() { return one(2) ? NOT_SET : urand(20e-6f, 1e-3f); }
static void settings(FOCMotor& m) {
  PIDController* pids[4] = {&m.PID_current_q, &m.PID_current_d, &m.PID_velocity, &m.P_angle};
  const bool same = one(2);
  for (auto* p : pids) {
    p->P = gain(0, 5); p->I = gain(0, 500); p->D = one(3) ? gain(-0.001f, 0.01f) : 0.0f;
    p->output_ramp = one(3) ? urand(-10, 5000) : NOT_SET;
    p->limit = one(4) ? NOT_SET : urand(0, 20);
    p->Ts = one(5) ? ts() : NOT_SET;
  }
  LowPassFilter* f[4] = {&m.LPF_current_q, &m.LPF_current_d, &m.LPF_velocity, &m.LPF_angle};
  for (auto* p : f) { p->Tf = one(20) ? 0.0f : urand(1e-4f, 0.02f); p->Ts = one(5) ? ts() : NOT_SET; }
  if (same) {
    m.PID_current_d.P = m.PID_current_q.P; m.PID_current_d.I = m.PID_current_q.I; m.PID_current_d.D = m.PID_current_q.D;
    m.PID_current_d.Ts = m.PID_current_q.Ts; m.PID_current_d.output_ramp = m.PID_current_q.output_ramp;
    m.LPF_current_d.Tf = m.LPF_current_q.Tf; m.LPF_current_d.Ts = m.LPF_current_q.Ts;
  }
  m.voltage_limit = urand(0.5f, 12); m.current_limit = urand(0.2f, 5); m.velocity_limit = urand(1, 50);
  m.feed_forward_voltage = {one(3) ? urand(-1, 1) : 0, one(3) ? urand(-1, 1) : 0};
  m.feed_forward_current = {one(3) ? urand(-1, 1) : 0, one(3) ? urand(-1, 1) : 0};
  m.phase_resistance = one(4) ? NOT_SET : urand(0.05f, 5);
  m.KV_rating = one(2) ? NOT_SET : urand(10, 1000);
  m.axis_inductance.q = one(2) ? NOT_SET : urand(1e-5f, 1e-2f);
}

static void run(int seed) {
  g = 0x9E3779B9u * (seed + 1) | 1;
  for (int i = 0; i < 4; i++) rnd();
  now_us = one(8) ? 0xFFFFFFFFul - rnd() % 200000 : 1000 + rnd() % 1000000;
  rotor = urand(-10, 10);
  const int pp = 1 + rnd() % 20, kind = rnd() % 4;  // 0, 1: BLDC, 2: stepper, 3: hybrid stepper
  n_currents = 2 + rnd() % 2;
  for (float& x : noise) x = urand(-2, 2);
  Fake3 d3; Fake2 d2; FakeSensor s; FakeCs cs; Port port;
  d3.voltage_power_supply = d3.voltage_limit = d2.voltage_power_supply = d2.voltage_limit = urand(5, 40);
  BLDCMotor b(pp); StepperMotor st(pp); HybridStepperMotor h(pp);
  FOCMotor& m = kind < 2 ? (FOCMotor&)b : kind == 2 ? (FOCMotor&)st : (FOCMotor&)h;
  if (kind < 2) b.linkDriver(&d3); else if (kind == 2) st.linkDriver(&d2); else h.linkDriver(&d3);
  if (kind == 2) cs.linkDriver(&d2); else cs.linkDriver(&d3);
  d3.init(); d2.init(); s.init(); cs.init(); cs.skip_align = true;
  m.linkSensor(&s); m.linkCurrentSense(&cs);
  m.sensor_direction = one(2) ? Direction::CW : Direction::CCW;
  m.zero_electric_angle = urand(0, 6.28f);
  m.torque_controller = one(3) ? (TorqueControlType)(rnd() % 4) : TorqueControlType::foc_current;
  m.controller = (MotionControlType)(rnd() % 6);
  m.motion_downsample = one(4) ? rnd() % 4 : 0;
  if (kind != 2) m.foc_modulation = (FOCModulationType)(rnd() % (kind == 3 ? 2 : 4));
  m.modulation_centered = rnd() % 2;
  m.monitor_port = &port; m.monitor_variables = 0x7F; m.monitor_downsample = 1;
  settings(m);
  m.init(); m.initFOC();
  const float speed = urand(-0.05f, 0.05f);
  for (int k = 0; k < 200; k++) {
    now_us += one(100) ? 0 : one(40) ? rnd() % 900000 : 50 + rnd() % 500;
    if (sizeof(now_us) == 8) now_us &= 0xFFFFFFFFul;
    rotor += one(50) ? 0 : speed;
    for (float& x : noise) x = 0.9f * x + urand(-0.3f, 0.3f);
    if (one(60)) m.torque_controller = (TorqueControlType)(rnd() % 4);
    if (one(60)) m.controller = (MotionControlType)(rnd() % 6);
    if (one(80)) settings(m);
    if (one(80) && kind < 2) m.foc_modulation = (FOCModulationType)(rnd() % 4);
    if (one(80)) { m.disable(); now_us += rnd() % 700000; m.enable(); }
    if (one(40)) m.monitor();
    if (one(30)) m.setPhaseVoltage(urand(-3, 3), urand(-3, 3), one(2) ? m.electrical_angle : urand(0, 6.28f));
    if (one(60)) cs.getDCCurrent(m.electrical_angle);
    if (one(100)) now_us += rnd() % 200000;
    m.loopFOC();
    m.move(one(20) ? 0 : urand(-3, 3));
    const float* u = kind == 2 ? d2.u : d3.u;
    Rec r = {seed, k, {m.voltage.q, m.voltage.d, m.current.q, m.current.d, u[0], u[1], kind == 2 ? 0 : u[2], m.current_sp,
                       m.electrical_angle, m.shaft_velocity, m.shaft_angle, (float)port.sum},
             {m.loopfoc_time_us, m.move_time_us}};
    fwrite(&r, sizeof r, 1, out);
  }
}

int main(int argc, char** argv) {
  out = fopen(argv[1], "wb");
  const int n = argc > 2 ? atoi(argv[2]) : 2000, first = argc > 3 ? atoi(argv[3]) : 0;
  for (int i = first; i < first + n; i++) run(i);
  fclose(out);
}
