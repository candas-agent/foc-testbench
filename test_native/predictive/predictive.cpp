// Predictive (deadbeat) current control against the current PI of SimpleFOC, on the motor and inverter model of
// Arduino-FOC-sim. The library classes are the real ones (BLDCMotor, PIDController, LowPassFilter, HallSensor,
// SmoothingSensor); only loopFOC() is replaced for the variants the library does not have. Simulation only, see README.md.
//   ./predictive key=value ...      prints one line of key=value results; trace=<file> writes the true state
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <map>
#include <string>
#include <vector>
#include "plant.h"
#include "BLDCMotor.h"
#include "common/base_classes/BLDCDriver.h"
#include "common/base_classes/CurrentSense.h"
#include "common/base_classes/Sensor.h"
#include "sensors/HallSensor.h"
#include "encoders/smoothing/SmoothingSensor.h"
#undef min
#undef max

static Stream serial_;
Stream& Serial = serial_;
static Plant* plant = nullptr;
void pinMode(int, int) {}
void digitalWrite(int, int) {}
int analogRead(int) { return 0; }
unsigned long micros() { return plant ? (unsigned long)(plant->time() * 1e6) : 0; }
unsigned long millis() { return micros() / 1000; }
static bool running = false;  // the waits of the start-up are skipped
void delay(unsigned long ms) { if (running) plant->advance(ms * 1e-3); }
void delayMicroseconds(unsigned int us) { if (running) plant->advance(us * 1e-6); }
int digitalRead(int pin) { return plant && pin >= 1 && pin <= 3 ? plant->hallCode() >> (3 - pin) & 1 : 0; }
void attachInterrupt(int, void (*)(), int) {}
static HallSensor* hall = nullptr;
static void hallEdge(int k) { if (k == 0) hall->handleA(); else if (k == 1) hall->handleB(); else hall->handleC(); }

// the duties are kept here and given to the inverter once the calculation time has passed (main loop)
struct Driver : BLDCDriver {
  float extra[3] = {0, 0, 0};  // dead time compensation of each phase [V]
  int init() override { initialized = true; return 1; }
  void enable() override {}
  void disable() override {}
  void setPwm(float a, float b, float c) override {
    auto duty = [&](float u) { return _constrain(u / voltage_power_supply, 0.0f, 1.0f); };
    dc_a = duty(a + extra[0]); dc_b = duty(b + extra[1]); dc_c = duty(c + extra[2]);
  }
  void setPhaseState(PhaseState, PhaseState, PhaseState) override {}
};
struct Sense : CurrentSense {
  float lsb = 0;  // size of one ADC step [A]
  int init() override { initialized = true; return 1; }
  float q(double i) { return lsb > 0 ? lsb * std::round(i / lsb) : i; }
  PhaseCurrent_s getPhaseCurrents() override { return {q(plant->adc_a), q(plant->adc_b), 0.0f}; }
};
struct Encoder : Sensor {
  void begin() { init(); }
  double counts = 0;  // steps per turn (0: exact angle)
  float getSensorAngle() override {
    double a = std::fmod(plant->mechAngle(), 2 * M_PI);
    if (a < 0) a += 2 * M_PI;
    return counts > 0 ? std::floor(a / (2 * M_PI) * counts) * 2 * M_PI / counts : a;
  }
};

enum Control { LIBRARY_PI, LIBRARY_PI_FF, ADVANCED_PI, DEADBEAT, DEADBEAT_OBSERVER };
struct Motor : BLDCMotor {
  using BLDCMotor::BLDCMotor;
  int control = LIBRARY_PI;
  // what the controller believes about the motor and its timing
  float R = 0, Ld = 0, Lq = 0, flux = 0;  // flux: of the magnets, phase peak [Wb]
  float period = 0, latency = 0;          // control period; time from the current sample to the new voltage [s]
  float comp = 0, comp_i = .3;            // dead time: voltage added to each phase, current at which half of it is added
  float share = 1;                        // deadbeat: share of the error removed at each period
  float learn = 0;                        // deadbeat: gain of the estimator of the voltage nobody modelled
  float voltage_max = 0;

  void compensate(float angle) {  // dead time compensation from the current asked, the same for every variant
    for (int x = 0; x < 3; x++) {
      const float i = -current_sp * _sin(_normalizeAngle(angle - x * _2PI / 3));
      ((Driver*)driver)->extra[x] = comp * i / (fabsf(i) + comp_i);
    }
  }
  void loopFOC() override {
    const float speed = shaft_velocity * pole_pairs;
    if (control == LIBRARY_PI_FF) {  // the library adds feed_forward_voltage, the program calculates it
      const float iq = current_sp;
      feed_forward_voltage.q = speed * flux;
      feed_forward_voltage.d = -speed * Lq * iq;
    }
    current_sp = _constrain(current_sp, -current_limit, current_limit);
    if (comp) compensate(electricalAngle() + speed * (latency + period / 2));
    if (control <= LIBRARY_PI_FF) { BLDCMotor::loopFOC(); return; }
    sensor->update();
    electrical_angle = electricalAngle();
    current = current_sense->getFOCCurrents(electrical_angle);
    if (control == ADVANCED_PI) {  // same PI without its filters, + feed forward, voltage turned to where the rotor will be
      voltage.q = PID_current_q(current_sp - current.q) + speed * (flux + Ld * current.d);
      voltage.d = PID_current_d(-current.d) - speed * Lq * current.q;
    } else {
      predictive(speed);
    }
    limit();
    send(electrical_angle + speed * (latency + period / 2));
    // current expected at the next sample: the new voltage has then acted for period - latency, fixed while the rotor turns
    if (control >= DEADBEAT) expected = advance(start, turned(electrical_angle + speed * (latency + period) / 2), speed, period - latency);
  }

 private:
  float Valpha = 0, Vbeta = 0;            // voltage sent last, fixed axes
  DQVoltage_s unknown = {0, 0};           // estimated voltage error (dead time, wrong values)
  DQCurrent_s expected = {0, 0}, start = {0, 0};  // at the next sample; when the new voltage starts
  bool started = false;

  DQCurrent_s advance(DQCurrent_s i, DQVoltage_s v, float speed, float dt) const {
    auto slope = [&](DQCurrent_s x) {
      DQCurrent_s s;
      s.d = (v.d + unknown.d - R * x.d + speed * Lq * x.q) / Ld;
      s.q = (v.q + unknown.q - R * x.q - speed * (Ld * x.d + flux)) / Lq;
      return s;
    };
    DQCurrent_s s = slope(i), half = i;
    half.d += s.d * dt / 2; half.q += s.q * dt / 2;
    s = slope(half);
    i.d += s.d * dt; i.q += s.q * dt;
    return i;
  }
  DQVoltage_s turned(float angle) const {
    const float c = _cos(angle), s = _sin(angle);
    DQVoltage_s v;
    v.d = c * Valpha + s * Vbeta; v.q = -s * Valpha + c * Vbeta;
    return v;
  }
  void predictive(float speed) {
    if (control == DEADBEAT_OBSERVER && started) {
      unknown.d += learn * (current.d - expected.d) * Ld / period;
      unknown.q += learn * (current.q - expected.q) * Lq / period;
    }
    started = true;
    // current when the new voltage starts: the voltage already sent acts until then
    DQCurrent_s i = advance(current, turned(electrical_angle + speed * latency / 2), speed, latency);
    // voltage that brings it to the setpoint one period later
    const float dd = share * (0 - i.d), dq = share * (current_sp - i.q), d = i.d + dd / 2, q = i.q + dq / 2;
    voltage.d = R * d + Ld * dd / period - speed * Lq * q - unknown.d;
    voltage.q = R * q + Lq * dq / period + speed * (Ld * d + flux) - unknown.q;
    limit();
    start = i;
  }
  void limit() {
    const float size = sqrtf(voltage.d * voltage.d + voltage.q * voltage.q);
    if (size > voltage_max) { voltage.d *= voltage_max / size; voltage.q *= voltage_max / size; }
  }
  void send(float angle) {
    const float a = _normalizeAngle(angle), c = _cos(a), s = _sin(a);
    Valpha = c * voltage.d - s * voltage.q; Vbeta = s * voltage.d + c * voltage.q;
    setPhaseVoltage(voltage.q, voltage.d, a);
  }
};

int main(int argc, char** argv) {
  std::map<std::string, double> c = {
    // motor and board
    {"R", .155}, {"Ld", .358e-3}, {"Lq", .43e-3}, {"kv", 17.17}, {"pp", 15}, {"J", .0057}, {"tc", .177}, {"B", .00289}, {"cog", 0}, {"ncog", 1}, {"cogph", 0},
    {"cog2", 0}, {"ncog2", 1}, {"cogph2", 0}, {"cog3", 0}, {"ncog3", 1}, {"cogph3", 0}, {"rds", .008}, {"vbus", 26}, {"fpwm", 16000}, {"td", .625e-6}, {"tsw", .2e-6},
    {"coss", 3e-9}, {"noise", 0}, {"lsb", 0}, {"hea", 0}, {"heb", 0}, {"hec", 0}, {"hjit", 0}, {"lsat", 0}, {"isat", 10}, {"seed", 1}, {"th0", 20}, {"w0", 0},
    // loop: period, time from the start of loopFOC to the writing of the duties; phase against the PWM
    {"loop_us", 500}, {"calc_us", 200}, {"phase_us", 1},
    // controller; kR, kL, kflux: believed / true value
    {"control", 0}, {"bw", 100}, {"share", 1}, {"comp", 0}, {"comp_i", .3}, {"learn", .1}, {"kR", 1}, {"kL", 1}, {"kflux", 1}, {"latency_us", -1}, {"ilim", 20},
    // test: 0 current steps (iq from i0 to i1 at t1), 1 speed (w1 from t=0, load tl at t1)
    {"test", 0}, {"i0", 0}, {"i1", 3}, {"t1", .02}, {"tsim", .05}, {"hall", 0}, {"counts", 0}, {"w1", 10}, {"tl", 0}, {"vp", .5}, {"vi", 5}, {"vtf", .005}, {"ramp", 0}};
  FILE* trace = nullptr;
  for (int k = 1; k < argc; k++) {
    std::string s = argv[k]; const size_t e = s.find('=');
    if (s.compare(0, e, "trace") == 0) { trace = fopen(s.c_str() + e + 1, "w"); continue; }
    if (!c.count(s.substr(0, e))) { fprintf(stderr, "unknown key %s\n", argv[k]); return 2; }
    c[s.substr(0, e)] = atof(s.c_str() + e + 1);
  }
  PlantParams p;
  p.R = c["R"]; p.Ld = c["Ld"]; p.Lq = c["Lq"]; p.kv = c["kv"]; p.pp = c["pp"]; p.J = c["J"]; p.tc = c["tc"]; p.B = c["B"];
  p.cog = c["cog"]; p.ncog = c["ncog"]; p.cogph = c["cogph"]; p.cog2 = c["cog2"]; p.ncog2 = c["ncog2"]; p.cogph2 = c["cogph2"];
  p.cog3 = c["cog3"]; p.ncog3 = c["ncog3"]; p.cogph3 = c["cogph3"]; p.rds = c["rds"]; p.vbus = c["vbus"]; p.fpwm = c["fpwm"]; p.td = c["td"]; p.tsw = c["tsw"];
  p.coss = c["coss"]; p.noise = c["noise"]; p.hea = c["hea"]; p.heb = c["heb"]; p.hec = c["hec"]; p.hjit = c["hjit"]; p.lsat = c["lsat"]; p.isat = c["isat"];
  p.seed = (uint32_t)c["seed"]; p.th0 = c["th0"] * M_PI / 180; p.tl = 0; p.hdiv = 24;
  const bool speed_test = c["test"] == 1;
  Plant model(p); plant = &model;
  model.w = c["w0"];

  Driver driver; driver.voltage_power_supply = driver.voltage_limit = c["vbus"]; driver.init();
  Sense sense; sense.lsb = c["lsb"]; sense.linkDriver(&driver); sense.init();
  const double flux = 60 / (2 * M_PI * std::sqrt(3.) * p.kv * p.pp), R = (p.R + p.rds) * c["kR"];
  Motor motor((int)p.pp, R, p.kv, p.Lq * c["kL"]);
  Encoder encoder; encoder.counts = c["counts"];
  HallSensor halls(1, 2, 3, p.pp); SmoothingSensor smooth(halls, motor); hall = &halls;
  if (c["hall"]) { halls.init(); halls.use_interrupt = true; halls.handleA(); halls.handleB(); halls.handleC(); model.onHall = hallEdge; motor.linkSensor(&smooth); }
  else { encoder.begin(); motor.linkSensor(&encoder); }
  motor.linkDriver(&driver); motor.linkCurrentSense(&sense);
  motor.foc_modulation = FOCModulationType::SpaceVectorPWM;
  motor.voltage_max = c["vbus"] / std::sqrt(3.); motor.voltage_limit = motor.voltage_max; motor.current_limit = c["ilim"];
  motor.controller = speed_test ? MotionControlType::velocity : MotionControlType::torque;
  motor.torque_controller = TorqueControlType::foc_current;
  motor.LPF_velocity.Tf = c["vtf"]; motor.PID_velocity.P = c["vp"]; motor.PID_velocity.I = c["vi"]; motor.PID_velocity.limit = c["ilim"]; motor.PID_velocity.output_ramp = c["ramp"];
  motor.control = (int)c["control"]; motor.share = c["share"]; motor.learn = c["learn"]; motor.comp = c["comp"]; motor.comp_i = c["comp_i"];
  motor.R = R; motor.Ld = p.Ld * c["kL"]; motor.Lq = p.Lq * c["kL"]; motor.flux = flux * c["kflux"];
  motor.axis_inductance = {motor.Ld, motor.Lq};
  motor.init();
  motor.sensor_direction = c["hall"] ? Direction::CCW : Direction::CW; motor.zero_electric_angle = c["hall"] ? _2PI / 3 : 0;
  const double T = c["loop_us"] * 1e-6, calc = c["calc_us"] * 1e-6, Tpwm = 1 / p.fpwm;
  motor.period = T;
  // the new voltage starts at the PWM period after the writing; a loop not locked to the PWM: on average
  const double periods = T / Tpwm;
  const bool locked = std::fabs(periods - std::round(periods)) < 1e-6;
  motor.latency = c["latency_us"] >= 0 ? c["latency_us"] * 1e-6 : locked ? std::ceil((c["phase_us"] * 1e-6 + calc) / Tpwm) * Tpwm : calc + Tpwm;
  if (motor.tuneCurrentController(c["bw"])) { printf("tune=refused\n"); return 0; }
  motor.PID_current_q.limit = motor.PID_current_d.limit = motor.voltage_max;
  motor.motor_status = FOCMotorStatus::motor_ready; motor.enabled = 1;
  model.setEnabled(true); running = true;
  motor.shaft_velocity = c["w0"];
  if (speed_test) motor.target = c["w1"];

  // true currents at the start of every PWM period: the value without the switching ripple
  struct Point { double t, id, iq, w, im_q; };
  std::vector<Point> rec;
  double next = c["phase_us"] * 1e-6, sample = Tpwm * .001;
  auto until = [&](double t) {
    while (sample < t) { model.advance(sample - model.time()); rec.push_back({model.time(), model.id, model.iq, model.w, motor.current.q}); sample += Tpwm; }
    model.advance(t - model.time());
  };
  while (next < c["tsim"]) {
    until(next);
    const bool after = model.time() >= c["t1"];
    if (!speed_test) motor.target = after ? c["i1"] : c["i0"];
    else if (after) model.P.tl = c["tl"];
    // the setpoint first, so that the change is seen by the same loop in every variant
    motor.move();
    motor.loopFOC();
    until(next + calc);
    model.setDuty(driver.dc_a, driver.dc_b, driver.dc_c);
    next += T;
  }
  if (trace) for (auto& r : rec) fprintf(trace, "%.7f %.5f %.5f %.5f %.5f\n", r.t, r.id, r.iq, r.w, r.im_q);
  double start = 0;
  for (double t = c["phase_us"] * 1e-6; t < c["tsim"]; t += T) if (t >= c["t1"]) { start = t; break; }
  if (!speed_test) {
    const double a = c["i0"], b = c["i1"];
    double rise = NAN, settle = 0, over = 0, idmax = 0, s = 0, sd2 = 0, d2 = 0; int n = 0, nd = 0;
    double tail = c["tsim"] - (c["tsim"] - c["t1"]) * .5, peak = 0;
    for (auto& r : rec) {
      if (r.t < start) continue;
      peak = std::max(peak, std::hypot(r.id, r.iq));
      const double x = (r.iq - a) / (b - a), dt = r.t - start;
      if (std::isnan(rise) && x >= .9) rise = dt;
      if (std::fabs(x - 1) > .1) settle = dt;
      over = std::max(over, x - 1); idmax = std::max(idmax, std::fabs(r.id));
      if (r.t > tail) { s += r.iq; n++; }
    }
    s /= n;
    for (auto& r : rec) if (r.t > tail) { sd2 += (r.iq - s) * (r.iq - s); d2 += r.id * r.id; nd++; }
    printf("rise_us=%.1f settle_us=%.1f over=%.4f idmax=%.3f iq=%.4f iqsd=%.4f idrms=%.4f peak=%.2f w=%.2f\n", rise * 1e6, settle * 1e6, over, idmax, s, std::sqrt(sd2 / n), std::sqrt(d2 / nd), peak, model.w);
  } else {
    double w1 = c["w1"], dip = 0, rec_t = 0, over = 0, e2 = 0, ipk = 0, sd = 0, m = 0, i2 = 0, im = 0, t90 = NAN; int n = 0;
    const double t0 = c["t1"] * .6, t1 = c["t1"];
    for (auto& r : rec) if (r.t > t0 && r.t < t1) { m += r.w; im += r.iq; n++; }
    m /= n; im /= n;
    for (auto& r : rec) {
      if (r.t < t1) { over = std::max(over, r.w / w1 - 1); if (std::isnan(t90) && r.w > .9 * w1) t90 = r.t; }
      if (r.t > t0 && r.t < t1) { sd += (r.w - m) * (r.w - m); i2 += (r.iq - im) * (r.iq - im); }
      if (r.t >= t1) { dip = std::max(dip, w1 - r.w); if (std::fabs(r.w - w1) > .05 * w1) rec_t = r.t - t1; e2 += (r.w - w1) * (r.w - w1) * Tpwm; }
      ipk = std::max(ipk, std::hypot(r.id, r.iq));
    }
    double end = 0; int ne = 0;
    for (auto& r : rec) if (r.t > c["tsim"] - .1 * (c["tsim"] - t1)) { end += std::fabs(r.w - w1); ne++; }
    printf("t90_ms=%.2f over=%.4f mean=%.4f wsd=%.5f iqsd=%.4f dip=%.4f back_ms=%.2f ise=%.6f end=%.4f peak=%.2f\n", t90 * 1e3, over, m, std::sqrt(sd / n), std::sqrt(i2 / n), dip, rec_t * 1e3, e2, end / ne, ipk);
  }
  if (trace) fclose(trace);
}
