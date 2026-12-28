// See build.sh. Prints one line per check, and a table of the closed loop runs. Exit code 1 if a check fails.
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
#include "plant.h"
#include "SimpleFOC.h"
#include "encoders/smoothing/SmoothingSensor.h"
#include "fast_units.h"
#include "fast_hall_sensor.h"
#include "fast_motor.h"
#undef min
#undef max

static Stream serial_stub;
Stream& Serial = serial_stub;
static Plant* plant = nullptr;
static double clock_us = 0;                   // without a plant
void pinMode(int, int) {}
void digitalWrite(int, int) {}
int analogRead(int) { return 0; }
unsigned long micros() { return (unsigned long)(plant ? plant->time() * 1e6 : clock_us); }
unsigned long millis() { return micros() / 1000; }
void delay(unsigned long) {}
void delayMicroseconds(unsigned int) {}
int digitalRead(int pin) { return plant ? (plant->hallCode() >> (3 - pin)) & 1 : 0; }
void attachInterrupt(int, void (*)(), int) {}

static int failures = 0;
static void check(const char* what, bool ok, double value) {
  if (!ok) failures++;
  std::printf("%-74s %12.5g  %s\n", what, value, ok ? "ok" : "FAILED");
}
static uint32_t seed = 1;
static float rnd(float lo, float hi) {
  seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
  return lo + (hi - lo) * (seed >> 8) / 16777216.0f;
}

// ---------- the board
static const int PERIOD = 2000;
static const float CONV = 3.3f / 4096;
struct Driver : BLDCDriver, fastfoc::TicksOutput {
  int32_t t[3] = {0, 0, 0};
  int32_t top = PERIOD;
  Driver() { voltage_power_supply = voltage_limit = 26; pwm_frequency = 16000; initialized = true; }
  int init() override { return 1; }
  void enable() override { on = true; }
  void disable() override { on = false; }
  bool on = false;
  void setPhaseState(PhaseState, PhaseState, PhaseState) override {}
  void setPwm(float a, float b, float c) override {   // library: whole ticks
    const float u[3] = {a, b, c};
    for (int k = 0; k < 3; k++) t[k] = (int32_t)(PERIOD * _constrain(_constrain(u[k], 0.0f, voltage_limit) / voltage_power_supply, 0.0f, 1.0f));
  }
  bool ticksReady() const override { return true; }
  int32_t periodTicks() const override { return PERIOD; }
  void refreshLimits() override { top = (int32_t)(PERIOD * voltage_limit / voltage_power_supply); }
  void setTicks(int32_t a, int32_t b, int32_t c) override {
    const int32_t u[3] = {a, b, c};
    for (int k = 0; k < 3; k++) t[k] = u[k] < 0 ? 0 : u[k] > top ? top : u[k];
  }
};
struct Sense : CurrentSense, fastfoc::RawCurrents {
  int32_t code[2] = {2048, 2048};
  float used[4] = {};
  Sense() { gain_a = -37.0f; gain_b = -35.1f; gain_c = 1; offset_ia = 2041.4f * CONV; offset_ib = 2052.7f * CONV; offset_ic = 0;
            pinA = 1; pinB = 2; pinC = _NC; initialized = true; skip_align = true; params = this; }
  int init() override { return 1; }
  PhaseCurrent_s getPhaseCurrents() override { return {(code[0] * CONV - offset_ia) * gain_a, (code[1] * CONV - offset_ib) * gain_b, 0.0f}; }
  bool rawReady() const override { return true; }
  void readRaw16(int32_t* a, int32_t* b) const override {
    *a = code[0] * 16 - (int32_t)(offset_ia / CONV * 16 + 0.5f); *b = code[1] * 16 - (int32_t)(offset_ib / CONV * 16 + 0.5f);
  }
  float ampsPerRaw16(int p) const override { return CONV / 16 * (p ? gain_b : gain_a); }
  bool refreshCalibration() override {
    const float now[4] = {offset_ia, offset_ib, gain_a, gain_b};
    if (!memcmp(now, used, sizeof now)) return false;
    memcpy(used, now, sizeof now);
    return true;
  }
  void setAmps(double a, double b, double offset = 0) {  // 12 bit ADC
    auto c = [](double x) { const long r = std::lround(x); return (int32_t)(r < 0 ? 0 : r > 4095 ? 4095 : r); };
    code[0] = c((a + offset) / (CONV * gain_a) + 2041.4); code[1] = c((b + offset) / (CONV * gain_b) + 2052.7);
  }
};
// the interrupt of the current readings
static void (*isr)(void*) = nullptr;
static void* isr_arg = nullptr;
static bool isr_possible = false;
bool _attachLowSideCallback(void*, void (*f)(void*), void* a) { if (!isr_possible) return false; isr = f; isr_arg = a; return true; }
void _holdLowSideCallback(void*, bool) {}
uint32_t _lowSideCallbackOverruns(void*) { return 0; }

static const float TS = 62.5e-6f;
static void tune(BLDCMotor& m) {
  m.PID_current_q = PIDController(0.25f, 120, 0, NOT_SET, 15); m.PID_current_d = m.PID_current_q;
  m.LPF_current_q = LowPassFilter(318e-6f); m.LPF_current_d = m.LPF_current_q;
  m.PID_current_q.Ts = m.PID_current_d.Ts = m.LPF_current_q.Ts = m.LPF_current_d.Ts = TS;
}
static void common(BLDCMotor& m, Driver& d, Sense& c, Sensor& s) {
  m.linkDriver(&d); c.linkDriver(&d); m.linkCurrentSense(&c); m.linkSensor(&s);
  m.foc_modulation = FOCModulationType::SpaceVectorPWM;
  m.torque_controller = TorqueControlType::foc_current;
  m.controller = MotionControlType::torque;
  m.sensor_direction = Direction::CCW; m.zero_electric_angle = 2.0943951f;
  m.voltage_limit = 15; m.current_limit = 4; m.velocity_limit = 1000; m.motion_downsample = 0; m.target = 0;
  tune(m);
}

// ---------- same inputs given to both: compare values
struct Worst { int ticks = 0; double sum2 = 0; long n = 0, integer = 0; };
static Worst sameInputs(bool integral, bool different, TorqueControlType mode, FOCModulationType pwm, int centered, int runs, int steps) {
  Worst w;
  plant = nullptr; isr_possible = false;
  for (int r = 0; r < runs; r++) {
    Driver d[2]; Sense c[2]; FastHallSensor h[2] = {FastHallSensor(1, 2, 3, 15), FastHallSensor(1, 2, 3, 15)};
    BLDCMotor lib(15); FastBLDCMotor fast(15);
    BLDCMotor* m[2] = {&lib, &fast};
    const uint32_t s0 = seed;
    for (int k = 0; k < 2; k++) {
      seed = s0;
      const float supply = rnd(12, 50);
      d[k].voltage_power_supply = supply; d[k].voltage_limit = r % 3 ? supply : supply * rnd(0.5f, 1);
      if (r % 2) { c[k].gain_a = rnd(10, 60); c[k].gain_b = c[k].gain_a * rnd(-1.5f, 1.5f); }
      common(*m[k], d[k], c[k], h[k]);
      h[k].use_interrupt = 1;
      m[k]->torque_controller = mode; m[k]->foc_modulation = pwm; m[k]->modulation_centered = centered;
      m[k]->zero_electric_angle = rnd(0, 6.28f); m[k]->sensor_direction = r % 4 > 1 ? Direction::CW : Direction::CCW;
      m[k]->PID_current_q.P = rnd(0.02f, 1); m[k]->PID_current_q.I = integral ? rnd(5, 400) : 0; m[k]->LPF_current_q.Tf = rnd(0, 2e-3f);
      m[k]->PID_current_d = m[k]->PID_current_q; m[k]->LPF_current_d = m[k]->LPF_current_q;
      if (different) { m[k]->PID_current_d.P *= 0.6f; m[k]->PID_current_d.I *= 1.7f; m[k]->LPF_current_d.Tf *= 0.4f; }
      m[k]->feed_forward_current = {rnd(-1, 1), rnd(-1, 1)}; m[k]->feed_forward_voltage = {rnd(-2, 2), rnd(-2, 2)};
      m[k]->voltage_limit = rnd(4, 15); m[k]->current_limit = rnd(1, 8);
      m[k]->init(); m[k]->initFOC();
    }
    fast.useIntegers(&d[1], &c[1], &h[1]);
    float target = 0;
    for (int i = 0; i < steps; i++) {
      if (i % 64 == 0) target = rnd(-9, 9);
      const float t = _2PI * (i / 200) / 6;            // currents that stay near the target: the integrals do not saturate for long
      const double a = target * 0.9 * std::sin(-t) + rnd(-0.3f, 0.3f), b = target * 0.9 * std::sin(-t + 2.0944) + rnd(-0.3f, 0.3f);
      for (int k = 0; k < 2; k++) {
        c[k].setAmps(a, b);
        h[k].electric_sector = (i / 200) % 6; h[k].electric_rotations = i / 1200;
        m[k]->move(target);                             // the library's loop then changes current_sp: set again each time
        m[k]->loopFOC();
      }
      w.integer += fast.integers();
      for (int p = 0; p < 3; p++) { const int e = std::abs(d[0].t[p] - d[1].t[p]); if (e > w.ticks) w.ticks = e; w.sum2 += (double)e * e; w.n++; }
    }
  }
  return w;
}

// ---------- closed loop on the simulated motor
enum Kind { LIB, LIB_SMOOTH, FAST, FAST_SMOOTH };
static const char* KIND[4] = {"library", "library + SmoothingSensor", "integers", "integers + smoothing"};
struct Rig {
  Driver driver; Sense sense;
  FastHallSensor hall{1, 2, 3, 15};
  BLDCMotor* motor; FastBLDCMotor* fast = nullptr;
  SmoothingSensor* smooth = nullptr;
  Plant model;
  int every; long steps = 0; double peak = 0; uint32_t stale = 0;
  static HallSensor* edge_sensor;
  static void edge(int k) { if (k == 0) edge_sensor->handleA(); else if (k == 1) edge_sensor->handleB(); else edge_sensor->handleC(); }
  static PlantParams board(bool noise) {
    PlantParams p;
    p.vbus = 26; p.cbus = 0; p.fpwm = 16000; p.td = 0.625e-6; p.tsw = 0.2e-6; p.coss = 3e-9; p.vf = 0.8; p.rds = 0.008;
    p.R = 0.19; p.Ld = 0.358e-3; p.Lq = 0.430e-3; p.ed = 0.162; p.eq = 0.317; p.fe = 2170; p.feq = 880;
    p.kv = 17.17; p.pp = 15; p.J = 0.0057; p.tc = 0.177; p.B = 0.00289; p.cog = 0.004; p.ncog = 1;
    p.hoff = -1.1; p.hea = 0.5; p.heb = -0.4; p.hec = -0.4; p.hda = 0.3; p.hdb = 0.25; p.hdc = 0.05;
    p.noise = noise ? 0.063 : 0; p.hjit = noise ? 1.0 : 0; p.th0 = 20 * M_PI / 180;
    return p;
  }
  Rig(int kind, int every_, bool interrupt, bool noise = true) : model(board(noise)), every(every_) {
    plant = &model; edge_sensor = &hall; model.onHall = edge; isr = nullptr; isr_possible = interrupt;
    motor = kind >= FAST ? (fast = new FastBLDCMotor(15)) : new BLDCMotor(15);
    hall.init(); hall.use_interrupt = 1;
    if (kind == LIB_SMOOTH) smooth = new SmoothingSensor(hall, *motor);
    common(*motor, driver, sense, smooth ? (Sensor&)*smooth : (Sensor&)hall);
    hall.smooth = kind == FAST_SMOOTH;
    float* ts[4] = {&motor->PID_current_q.Ts, &motor->PID_current_d.Ts, &motor->LPF_current_q.Ts, &motor->LPF_current_d.Ts};
    for (float* x : ts) *x = interrupt ? NOT_SET : every * TS;
    motor->foc_interrupt_every = every;
    motor->PID_velocity = PIDController(0.2f, 0.3f, 0, NOT_SET, 4); motor->LPF_velocity.Tf = 0.02f;
    motor->controller = MotionControlType::velocity;
    if (fast) fast->useIntegers(&driver, &sense, &hall);
    motor->init(); motor->initFOC();
    model.setEnabled(true); model.setDuty(.5, .5, .5);
  }
  ~Rig() { plant = nullptr; isr = nullptr; delete smooth; delete motor; }
  void step(int slow_every = 8) {                      // one PWM period; move() every slow_every periods, as a main loop
    model.advance(TS);
    sense.setAmps(model.adc_a, model.adc_b);
    if (isr) isr(isr_arg);
    else if (steps % every == 0) motor->loopFOC();
    if (steps % slow_every == 0) {
      const int32_t before[3] = {driver.t[0], driver.t[1], driver.t[2]};
      if (isr) { motor->loopFOC(); motor->loopFOC(); }  // calls of the sketch: nothing must happen
      if (memcmp(before, driver.t, sizeof before)) stale++;
      motor->move();
    }
    model.setDuty((double)driver.t[0] / PERIOD, (double)driver.t[1] / PERIOD, (double)driver.t[2] / PERIOD);
    model.setEnabled(motor->enabled);
    double a, b, c; model.phaseCurrents(a, b, c);
    peak = std::fmax(peak, std::fmax(std::fabs(a), std::fmax(std::fabs(b), std::fabs(c))));
    steps++;
  }
  void run(double seconds) { for (long n = std::lround(seconds / TS); n > 0; n--) step(); }
};
HallSensor* Rig::edge_sensor = nullptr;

struct Speed { double mean, ripple, iq_ripple, torque_per_amp, peak; };
static Speed speedRun(int kind, int every, bool interrupt, double w) {
  Rig r(kind, every, interrupt);
  r.motor->target = -w;                                  // 
  r.run(4);
  r.peak = 0;
  double s = 0, s2 = 0, q = 0, q2 = 0, amp = 0; long n = 0;
  for (; n < 32000; n++) {
    r.step();
    s += r.model.w; s2 += r.model.w * r.model.w; q += r.model.iq; q2 += r.model.iq * r.model.iq;
    amp += std::hypot(r.model.iq, r.model.id);
  }
  return {s / n, std::sqrt(std::fmax(0, s2 / n - s * s / n / n)), std::sqrt(std::fmax(0, q2 / n - q * q / n / n)), std::fabs(q) / amp, r.peak};
}

int main() {
  // ---------- units
  {
    fastfoc::FastUnits u; double e_a = 0, e_v = 0, e_r = 0;
    u.set(-CONV / 16 * 37, PERIOD, 26);
    for (int i = 0; i < 100000; i++) {
      const float a = rnd(-30, 30), v = rnd(-26, 26), r = rnd(-1000, 1000);
      e_a = std::fmax(e_a, std::fabs(u.toAmps(u.fromAmps(a)) - a) / u.amps);
      e_v = std::fmax(e_v, std::fabs(u.toVolts(u.fromVolts(v)) - v) / u.volts);
      double d = std::remainder(fastfoc::FastUnits::toRadians(fastfoc::FastUnits::fromRadians(r)) - (double)r, 2 * M_PI);
      e_r = std::fmax(e_r, std::fabs(d) * 65536 / (2 * M_PI));
    }
    check("amperes and back, largest error in units", e_a <= 0.51, e_a);
    check("volts and back, largest error in units", e_v <= 0.51, e_v);
    check("radians and back (up to 160 turns), largest error in units of 0.0055 deg", e_r <= 1.5, e_r);
    double e_g = 0, e_s = 0;
    for (int i = 0; i < 100000; i++) {
      const float g = std::exp(rnd(-9, 8.9f)); fastfoc::Gain k;
      if (!fastfoc::makeGain(g, 14, &k)) { e_g = 1e9; break; }
      const int32_t x = (int32_t)rnd(-49151, 49151);
      e_g = std::fmax(e_g, (std::fabs(k(x) - (double)g * x) - 0.5) / std::fmax(1.0, std::fabs((double)g * x)));
    }
    check("gain times integer, largest relative error", e_g < 1.3e-4, e_g);
    for (int i = 0; i < 65536; i++) e_s = std::fmax(e_s, std::fabs(fastfoc::sineOf(i) / 32768.0 - std::sin(i * 2 * M_PI / 65536)));
    check("sine, largest error", e_s < 2e-4, e_s);
  }
  // ---------- same inputs
  struct { const char* what; bool different; TorqueControlType mode; FOCModulationType pwm; int centered; } cases[] = {
    {"foc_current, SVPWM", false, TorqueControlType::foc_current, FOCModulationType::SpaceVectorPWM, 1},
    {"foc_current, d and q settings different", true, TorqueControlType::foc_current, FOCModulationType::SpaceVectorPWM, 1},
    {"foc_current, sine PWM", false, TorqueControlType::foc_current, FOCModulationType::SinePWM, 1},
    {"foc_current, SVPWM not centred", false, TorqueControlType::foc_current, FOCModulationType::SpaceVectorPWM, 0},
    {"voltage, SVPWM", false, TorqueControlType::voltage, FOCModulationType::SpaceVectorPWM, 1}};
  // the integral adds up the roundings of the inputs, as nothing corrects them here: the rest of the calculation is checked without it
  for (int integral = 0; integral < 2; integral++) for (auto& c : cases) {
    const Worst w = sameInputs(integral, c.different, c.mode, c.pwm, c.centered, 60, 4000);
    char t[120];
    std::snprintf(t, sizeof t, "%s%s: ticks of 2000, worst (rms %.2f)", c.what, integral ? "" : ", no integral", std::sqrt(w.sum2 / w.n));
    check(t, w.ticks <= (integral ? 20 : 2) && w.integer == w.n / 3, w.ticks);
  }
  // ---------- settings changed by Commander while it turns, in the interrupt
  {
    Rig r(FAST_SMOOTH, 1, true);
    Commander command(serial_stub);
    command.add('M', [](char*) {}, "");
    auto send = [&](const char* s) { char b[40]; std::snprintf(b, sizeof b, "%s\n", s); command.motor(r.motor, b); };
    check("interrupt attached by initFOC, sampling time set", r.motor->foc_interrupt_attached && r.motor->PID_current_q.Ts == TS, r.motor->PID_current_q.Ts);
    send("-10"); r.run(2);
    check("integers used", r.fast->integers(), r.fast->integers());
    check("calls of loopFOC in the main loop that changed the outputs", r.stale == 0, r.stale);
    check("speed asked 10 rad/s", std::fabs(r.model.w + 10) < 0.5, r.model.w);
    check("current shown against the model [A]", std::fabs(r.motor->current.q - r.model.iq) < 0.4, r.motor->current.q);
    r.peak = 0; send("QP0.1"); r.run(0.5);
    check("current gain changed by Commander: still integers, peak [A]", r.fast->integers() && r.peak < 3, r.peak);
    r.peak = 0; send("QD0.00001"); r.run(0.01);
    check("derivative added: library's loop, peak [A]", !r.fast->integers() && r.peak < 3, r.peak);
    r.run(0.3);
    send("QD0"); r.run(8 * TS); r.peak = 0; r.run(0.3);
    check("derivative removed: integers again, peak [A]", r.fast->integers() && r.peak < 3, r.peak);
    r.peak = 0; r.driver.voltage_power_supply = 24; r.driver.voltage_limit = 24; r.run(0.3);
    check("supply voltage value changed: integers, peak [A]", r.fast->integers() && r.peak < 3, r.peak);
    r.driver.voltage_power_supply = r.driver.voltage_limit = 26; r.run(0.2);
    r.peak = 0; send("T0"); r.run(0.3);                    // voltage mode
    check("voltage mode: integers", r.fast->integers(), r.peak);
    send("E0"); r.run(0.05);
    const long before = r.steps; r.run(0.01);
    check("disabled: outputs off", !r.motor->enabled && !r.driver.on && r.driver.t[0] == 0 && r.driver.t[1] == 0, r.driver.t[0]);
  }
  // ---------- how often move() must work: speed step, load step, steady speed; loop() calls move() at each PWM period
  std::printf("\nintegers + smoothing in the interrupt, move() at different rates (setMoveRate, fixed sampling time)\n");
  std::printf("%-28s %6s %12s %12s %12s %12s %12s %8s\n", "speed PI", "per s", "rise 90% ms", "overshoot %", "load dip", "ripple 2", "ripple 20", "peak A");
  struct { const char* name; float p, i; } pis[] = {{"bench, P 0.2 I 0.3", 0.2f, 0.3f}, {"stiffer, P 0.4 I 4", 0.4f, 4}, {"much stiffer, P 1 I 20", 1, 20}};
  for (auto& pi : pis) for (float rate : {1000.0f, 2000.0f, 5333.0f}) {
    double ripple[2], rise = 0, top = 0, dip = 0, peak = 0;
    for (int k = 0; k < 2; k++) {
      Rig r(FAST_SMOOTH, 1, true);
      r.motor->PID_velocity.P = pi.p; r.motor->PID_velocity.I = pi.i; r.motor->LPF_velocity.Tf = pi.p > 0.3f ? 0.005f : 0.02f;
      if (!r.fast->setMoveRate(rate)) check("setMoveRate", false, rate);
      const double w = k ? 20 : 2;
      r.motor->target = -2; for (int i = 0; i < 16000; i++) r.step(1);
      r.motor->target = -w;
      if (k) {
        long n = 0; bool reached = false;
        for (; n < 32000; n++) { r.step(1); if (!reached && -r.model.w > 0.9 * 18 + 2) { reached = true; rise = n * TS * 1e3; } top = std::fmax(top, -r.model.w); }
      } else for (int i = 0; i < 32000; i++) r.step(1);
      double s = 0, s2 = 0; const int n = 32000;
      for (int i = 0; i < n; i++) { r.step(1); s += r.model.w; s2 += r.model.w * r.model.w; }
      ripple[k] = std::sqrt(std::fmax(0, s2 / n - s * s / n / n));
      if (k) {
        const double before = -s / n; double low = before;
        r.model.P.tc += 0.5;                               // 0.5 N.m of friction more, at once
        for (int i = 0; i < 16000; i++) { r.step(1); low = std::fmin(low, -r.model.w); }
        dip = before - low; peak = r.peak;
      }
    }
    std::printf("%-28s %6.0f %12.1f %12.1f %12.3f %12.4f %12.4f %8.2f\n", pi.name, rate, rise, 100 * (top - 20) / 20, dip, ripple[0], ripple[1], peak);
  }
  // ---------- closed loop
  std::printf("\nspeed loop on the simulated hub motor, noise and hall errors of the F103 board; torque per ampere: 1 = all the current is useful\n");
  std::printf("%-46s %6s %9s %9s %9s %8s %7s\n", "", "rad/s", "mean", "ripple", "iq ripple", "torque/A", "peak A");
  struct { int kind, every; bool interrupt; const char* name; } runs[] = {
    {LIB, 8, false, "library in loop(), 500 us"}, {LIB, 3, true, "library in the interrupt, 1 of 3 (187.5 us)"},
    {LIB, 1, true, "library in the interrupt, each (62.5 us)*"}, {FAST, 1, true, "integers in the interrupt, 62.5 us"},
    {LIB_SMOOTH, 1, true, "library + SmoothingSensor, 62.5 us*"}, {FAST_SMOOTH, 1, true, "integers + smoothing, 62.5 us"}};
  for (double w : {2.0, 5.0, 20.0, 40.0}) {
    Speed ref{};
    for (auto& x : runs) {
      const Speed s = speedRun(x.kind, x.every, x.interrupt, w);
      std::printf("%-46s %6.0f %9.3f %9.4f %9.4f %8.4f %7.2f\n", x.name, w, s.mean, s.ripple, s.iq_ripple, s.torque_per_amp, s.peak);
      if (x.kind == LIB && x.every == 1) ref = s;
      if (x.kind == FAST) check("  integers against the library, same rate: mean speed difference", std::fabs(s.mean - ref.mean) < 0.02 * w, s.mean - ref.mean);
    }
  }
  std::printf("* too slow for this rate on the F103: simulated only\n%s\n", failures ? "FAILED" : "all checks passed");
  return failures != 0;
}
