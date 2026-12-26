// The integer firmware (src/intfoc) and its floating point reference (float_ref.h) on the simulated hoverboard motor
// and gen 1 board (model of Arduino-FOC-sim, values of the F103 6427 bench, test_native/benchfw/simfw.cpp), same
// scenarios, at the board's rate: currents and halls sampled at the start of a PWM period, compare values applied at
// the start of the next one. Prints one line per scenario and controller; `csv=<dir>` also writes the traces.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>
#include "plant.h"
#include "float_ref.h"
using namespace ifoc;

static PlantParams boardF103(bool noise) {
  PlantParams p;
  p.vbus = 26; p.cbus = 0; p.fpwm = 16000; p.td = 0.625e-6; p.tsw = 0.2e-6; p.coss = 3e-9; p.vf = 0.8; p.rds = 0.008;
  p.R = 0.19; p.Ld = 0.358e-3; p.Lq = 0.430e-3; p.ed = 0.162; p.eq = 0.317; p.fe = 2170; p.feq = 880;
  p.kv = 17.17; p.pp = 15; p.J = 0.0057; p.tc = 0.177; p.B = 0.00289; p.cog = 0.004; p.ncog = 1;
  p.hoff = -1.1; p.hea = 0.5; p.heb = -0.4; p.hec = -0.4; p.hda = 0.3; p.hdb = 0.25; p.hdc = 0.05;
  p.noise = noise ? 0.063 : 0; p.hjit = noise ? 1.0 : 0;      // real amps; hall edge jitter [deg]
  p.offa = p.offb = noise ? -0.01 : 0;                         // offsets appearing after the calibration
  p.th0 = 20 * M_PI / 180;
  p.rec_dt = 0;
  return p;
}

// ideal hall table of the model: edges at 30 + 60 k electrical degrees, code bits A = 4 (on from 30 to 210 deg),
// B = 2 (270 to 90), C = 1 (150 to 330)
static void hallTable(int32_t lower[8]) {
  for (int c = 0; c < 8; c++) lower[c] = HALL_UNUSED;
  for (int k = 0; k < 6; k++) {
    const double mid = 60 + 60 * k;
    auto on = [&](double start) { double x = std::fmod(mid - start + 720, 360); return x < 180; };
    const int code = (on(30) ? 4 : 0) | (on(270) ? 2 : 0) | (on(150) ? 1 : 0);
    lower[code] = (int32_t)((30 + 60 * k) * 65536 / 360);
  }
}

static Settings boardSettings() {
  Settings s;  // defaults: gen 1 board, 16 kHz, 26 V, R_ds_on 10.8 / 11.4 mOhm x 2.5 on a 3.3 V 12 bit ADC
  hallTable(s.hall_lower);
  // current loop of the bench firmware: bandwidth 100 Hz x (L, R) of the motor
  s.cur_kp_mV_per_A = 250;
  s.cur_ki_V_per_As = 120;
  // speed loop of the bench at low speed (Candas1/simplefoc-work#67: 0.2 A per rad/s, 0.3 A per rad)
  s.speed_kp_mA_per_rad_s = 200;
  s.speed_ki_mA_per_rad = 300;
  return s;
}

struct Sample { double t, w, iq, id, imax; int cmp[3]; };
struct Run {
  std::vector<Sample> tr;
  uint8_t fault = 0;
  bool ok = true;
};

// what the scenario does at each period: gets the time and a controller-independent set of actions
struct Actions {
  std::function<void(Mode)> mode;
  std::function<void(int, int)> current_mA, voltage_mV;
  std::function<void(int)> speed_mrad_s;
  Plant* plant;
};
struct Scenario {
  std::string name;
  double tend;
  Settings set;
  bool noise;
  double w0 = 0;            // imposed wheel speed [rad/s] (huge inertia), 0: free wheel
  bool locked = false;      // rotor held
  std::function<int(double t, int code)> hall;  // what the board reads instead of the hall code (wiring faults)
  std::function<void(double t, Actions&)> at;   // called every period
};

static uint8_t faultOf(const Controller& c) { return c.fault; }
static uint8_t faultOf(const FloatFoc&) { return 0; }

template <class C> static Run run(const Scenario& sc, C& ctl, bool is_int) {
  Run r;
  PlantParams pp = boardF103(sc.noise);
  if (sc.w0 != 0) pp.J = 1e4;
  pp.locked = sc.locked;
  Plant plant(pp);
  plant.setEnabled(true);
  plant.setDuty(.5, .5, .5);
  if (!ctl.configure(sc.set)) { r.ok = false; return r; }
  const Settings& s = sc.set;
  const double ts = 1.0 / s.control_hz;
  const double code_per_amp_a = 1e6 / s.adc_uA_per_code_a, code_per_amp_b = 1e6 / s.adc_uA_per_code_b;
  Actions act;
  act.mode = [&](Mode m) { ctl.setMode(m); };
  act.current_mA = [&](int q, int d) { ctl.setCurrent_mA(q, d); };
  act.voltage_mV = [&](int q, int d) { ctl.setVoltage_mV(q, d); };
  act.speed_mrad_s = [&](int w) { ctl.setSpeed_mrad_s(w); };
  act.plant = &plant;
  plant.advance(ts);
  ctl.enable(plant.hallCode());
  int32_t cmp[3] = {s.pwm_period / 2, s.pwm_period / 2, s.pwm_period / 2};
  double t_ready = -1;
  for (long k = 0; k < (long)((sc.tend + 1) / ts); k++) {
    // start of a period: the ADC samples (inside advance), the halls are read at the same instant
    int code = plant.hallCode();
    plant.advance(ts);
    auto adc = [](double amps, double code_per_amp) {
      long c = std::lround(2048 + amps * code_per_amp);
      return (int)(c < 0 ? 0 : c > 4095 ? 4095 : c);
    };
    const int adc_a = adc(plant.adc_a, code_per_amp_a), adc_b = adc(plant.adc_b, code_per_amp_b);
    const double t = t_ready < 0 ? -1 : plant.time() - t_ready;
    if (t >= 0 && sc.w0 != 0 && t < 0.1) plant.w = sc.w0 * t / 0.1;  // imposed speed reached in 0.1 s
    if (t >= 0 && sc.at) sc.at(t, act);
    if (t >= 0 && sc.hall) code = sc.hall(t, code);
    const bool on = ctl.fastStep(adc_a, adc_b, code, (decltype(&cmp[0]))cmp);
    if (t_ready < 0 && ctl.ready()) {  // zero of the currents measured at rest: the scenario starts here
      t_ready = plant.time();
    }
    if (t >= sc.tend) break;
    plant.setEnabled(on);
    plant.setDuty((double)cmp[0] / s.pwm_period, (double)cmp[1] / s.pwm_period, (double)cmp[2] / s.pwm_period);
    if (t >= 0) {
      Sample x;
      double ia, ib, ic;
      plant.phaseCurrents(ia, ib, ic);
      x.t = t; x.w = plant.w; x.iq = plant.iq; x.id = plant.id; x.imax = std::fmax(std::fabs(ia), std::fmax(std::fabs(ib), std::fabs(ic)));
      for (int j = 0; j < 3; j++) x.cmp[j] = cmp[j];
      r.tr.push_back(x);
    }
  }
  r.fault = faultOf(ctl);
  if (r.fault && !sc.locked && !sc.hall) std::printf("%-22s fault %d\n", sc.name.c_str(), r.fault);
  (void)is_int;
  return r;
}

// ---------------------------------------------------------------- measures

struct Stat { double mean = 0, sd = 0; };
static Stat stat(const Run& r, double t0, double t1, double Sample::*f) {
  double s = 0, s2 = 0; long n = 0;
  for (const Sample& x : r.tr) if (x.t >= t0 && x.t < t1) { s += x.*f; s2 += (x.*f) * (x.*f); n++; }
  Stat st;
  if (n) { st.mean = s / n; st.sd = std::sqrt(std::fmax(0.0, s2 / n - st.mean * st.mean)); }
  return st;
}
static double maxOf(const Run& r, double t0, double t1, double Sample::*f) {
  double m = 0;
  for (const Sample& x : r.tr) if (x.t >= t0 && x.t < t1) m = std::fmax(m, std::fabs(x.*f));
  return m;
}
// first time after t0 at which f crosses `level` (going from `from`), -1: never
static double crossing(const Run& r, double t0, double Sample::*f, double from, double level) {
  for (const Sample& x : r.tr) if (x.t >= t0 && (level > from ? x.*f >= level : x.*f <= level)) return x.t - t0;
  return -1;
}

struct Measure { std::string name; double v_int, v_float, tol_abs, tol_rel; };
static std::vector<Measure> g_measures;
static int g_fail = 0;
static void measure(const std::string& sc, const std::string& what, double vi, double vf, double tol_abs, double tol_rel) {
  const double d = std::fabs(vi - vf), tol = tol_abs + tol_rel * std::fabs(vf);
  const bool ok = d <= tol;
  if (!ok) g_fail++;
  std::printf("%-22s %-26s %10.4f %10.4f %9.4f  %s\n", sc.c_str(), what.c_str(), vi, vf, vi - vf, ok ? "ok" : "DIFFERENT");
  g_measures.push_back({sc + " " + what, vi, vf, tol_abs, tol_rel});
}
static void check(const std::string& sc, const std::string& what, bool ok, double value) {
  if (!ok) g_fail++;
  std::printf("%-22s %-26s %10.4f %10s %9s  %s\n", sc.c_str(), what.c_str(), value, "", "", ok ? "ok" : "FAILED");
}

static std::string g_csv;
static void writeCsv(const std::string& name, const Run& a, const Run& b) {
  if (g_csv.empty()) return;
  FILE* f = std::fopen((g_csv + "/" + name + ".csv").c_str(), "w");
  if (!f) return;
  std::fprintf(f, "t,w_int,iq_int,id_int,w_float,iq_float,id_float\n");
  for (size_t i = 0; i < a.tr.size() && i < b.tr.size(); i += 4)
    std::fprintf(f, "%.6f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f\n", a.tr[i].t, a.tr[i].w, a.tr[i].iq, a.tr[i].id, b.tr[i].w, b.tr[i].iq, b.tr[i].id);
  std::fclose(f);
}

struct Pair { Run i, f; };
static Pair both(const Scenario& sc) {
  Controller ci;
  FloatFoc cf;
  Pair p{run(sc, ci, true), run(sc, cf, false)};
  if (!p.i.ok || !p.f.ok) { std::printf("%-22s settings refused\n", sc.name.c_str()); g_fail++; }
  writeCsv(sc.name, p.i, p.f);
  return p;
}

// ---------------------------------------------------------------- scenarios

// q current step 0.5 -> 3 A at 0.3 s, wheel turning at an imposed speed
static void currentStep(double w0, bool noise) {
  Scenario sc;
  char nm[40]; std::snprintf(nm, sizeof nm, "current_w%g%s", w0, noise ? "" : "_clean");
  sc.name = nm; sc.tend = 0.75; sc.set = boardSettings(); sc.noise = noise; sc.w0 = w0;
  sc.at = [](double t, Actions& a) { a.mode(MODE_CURRENT); a.current_mA(t < 0.3 ? 500 : 3000, 0); };
  Pair p = both(sc);
  const double i0 = 0.5;
  auto m = [&](const Run& r, int what) {
    const Stat q = stat(r, 0.45, 0.6, &Sample::iq), d = stat(r, 0.45, 0.6, &Sample::id);
    switch (what) {
      case 0: return q.mean;
      case 1: return d.mean;
      case 2: return q.sd;
      case 3: return 1e3 * crossing(r, 0.3, &Sample::iq, i0, i0 + 0.9 * (q.mean - i0));
      default: {
        double mx = 0;
        for (const Sample& x : r.tr) if (x.t >= 0.3 && x.t < 0.45) mx = std::fmax(mx, x.iq);
        return 100 * (mx - q.mean) / (q.mean - i0);
      }
    }
  };
  measure(nm, "iq mean [A]", m(p.i, 0), m(p.f, 0), 0.02, 0.01);
  measure(nm, "id mean [A]", m(p.i, 1), m(p.f, 1), 0.03, 0.05);
  measure(nm, "iq ripple sd [A]", m(p.i, 2), m(p.f, 2), 0.01, 0.10);
  measure(nm, "rise to 90 % [ms]", m(p.i, 3), m(p.f, 3), 0.3, 0.10);
  measure(nm, "overshoot [%]", m(p.i, 4), m(p.f, 4), 3, 0.10);
  if (!noise) {  // same inputs at first: the compare values must stay within a tick or two
    int worst = 0;
    for (size_t k = 0; k < p.i.tr.size() && p.i.tr[k].t < 0.02; k++)
      for (int j = 0; j < 3; j++) worst = std::max(worst, std::abs(p.i.tr[k].cmp[j] - p.f.tr[k].cmp[j]));
    check(nm, "compare gap, 20 ms [ticks]", worst <= 3, worst);
  }
}

// speed control with the halls
static void speedHold(double w, bool noise) {
  Scenario sc;
  char nm[40]; std::snprintf(nm, sizeof nm, "speed_%g%s", w, noise ? "" : "_clean");
  sc.name = nm; sc.tend = 4; sc.set = boardSettings(); sc.noise = noise;
  const int target = (int)(w * 1000);
  sc.at = [target](double, Actions& a) { a.mode(MODE_SPEED); a.speed_mrad_s(target); };
  Pair p = both(sc);
  auto sw = [](const Run& r) { return stat(r, 2.5, 4, &Sample::w); };
  measure(nm, "speed mean [rad/s]", sw(p.i).mean, sw(p.f).mean, 0.01, 0.005);
  measure(nm, "speed ripple sd [rad/s]", sw(p.i).sd, sw(p.f).sd, 0.01, 0.15);
  measure(nm, "iq mean [A]", stat(p.i, 2.5, 4, &Sample::iq).mean, stat(p.f, 2.5, 4, &Sample::iq).mean, 0.02, 0.03);
  measure(nm, "time to 90 % [s]", crossing(p.i, 0, &Sample::w, 0, 0.9 * w), crossing(p.f, 0, &Sample::w, 0, 0.9 * w), 0.02, 0.10);
}

// +5 -> -5 rad/s
static void reversal() {
  Scenario sc;
  sc.name = "reversal_5"; sc.tend = 4; sc.set = boardSettings(); sc.noise = true;
  sc.at = [](double t, Actions& a) { a.mode(MODE_SPEED); a.speed_mrad_s(t < 2 ? 5000 : -5000); };
  Pair p = both(sc);
  measure(sc.name, "time to -4.5 rad/s [s]", crossing(p.i, 2, &Sample::w, 5, -4.5), crossing(p.f, 2, &Sample::w, 5, -4.5), 0.02, 0.10);
  measure(sc.name, "largest phase current [A]", maxOf(p.i, 2, 4, &Sample::imax), maxOf(p.f, 2, 4, &Sample::imax), 0.3, 0.05);
  measure(sc.name, "final speed [rad/s]", stat(p.i, 3.5, 4, &Sample::w).mean, stat(p.f, 3.5, 4, &Sample::w).mean, 0.02, 0.01);
}

// current mode from rest, with and without the speed limit
static void torqueStart(int limit_mrad_s) {
  Scenario sc;
  sc.name = limit_mrad_s ? "torque_speed_limit" : "torque_start"; sc.tend = limit_mrad_s ? 3 : 0.6; sc.set = boardSettings(); sc.noise = true;
  sc.set.speed_limit_mrad_s = limit_mrad_s;
  sc.at = [](double, Actions& a) { a.mode(MODE_CURRENT); a.current_mA(2000, 0); };
  Pair p = both(sc);
  const double t1 = sc.tend;
  measure(sc.name, "speed at the end [rad/s]", stat(p.i, t1 - 0.1, t1, &Sample::w).mean, stat(p.f, t1 - 0.1, t1, &Sample::w).mean, 0.1, 0.03);
  measure(sc.name, "iq at the end [A]", stat(p.i, t1 - 0.1, t1, &Sample::iq).mean, stat(p.f, t1 - 0.1, t1, &Sample::iq).mean, 0.05, 0.05);
}

// protections of the integer firmware (no reference)
static void protections() {
  {  // rotor held, speed asked: the current stays at its limit, no fault
    Scenario sc;
    sc.name = "locked_rotor"; sc.tend = 5; sc.set = boardSettings(); sc.noise = true; sc.locked = true;
    sc.at = [](double, Actions& a) { a.mode(MODE_SPEED); a.speed_mrad_s(5000); };
    Controller c; Run r = run(sc, c, true);
    const double i = maxOf(r, 4, 5, &Sample::imax);
    check(sc.name, "phase current max [A]", r.fault == 0 && i < 4.0 * 1.15 && i > 3.0, i);
  }
  {  // rotor held, 8 V asked in voltage mode: far above the trip level, outputs off within a few periods
    Scenario sc;
    sc.name = "overcurrent"; sc.tend = 0.2; sc.set = boardSettings(); sc.noise = true; sc.locked = true;
    sc.at = [](double t, Actions& a) { a.mode(MODE_VOLTAGE); a.voltage_mV(t < 0.05 ? 0 : 8000, 0); };
    Controller c; Run r = run(sc, c, true);
    const double i = maxOf(r, 0, 0.2, &Sample::imax);
    check(sc.name, "cut, phase current max [A]", r.fault == FAULT_OVERCURRENT && i < 16, i);
  }
  {  // the three hall wires off while turning (pull-ups: code 7): outputs off after 10 ms
    Scenario sc;
    sc.name = "hall_unplugged"; sc.tend = 3; sc.set = boardSettings(); sc.noise = true;
    sc.at = [](double, Actions& a) { a.mode(MODE_SPEED); a.speed_mrad_s(5000); };
    sc.hall = [](double t, int code) { return t > 2 ? 7 : code; };
    Controller c; Run r = run(sc, c, true);
    const double i = maxOf(r, 2, 3, &Sample::imax);
    check(sc.name, "cut, phase current max [A]", r.fault == FAULT_HALL && i < 6, i);
  }
  {  // a setting out of the integer ranges is refused
    Settings s = boardSettings();
    s.cur_kp_mV_per_A = 2000000000;
    Controller c;
    check("settings", "huge gain refused", !c.configure(s) && (c.fault & FAULT_SETTINGS), 0);
  }
}

int main(int argc, char** argv) {
  for (int i = 1; i < argc; i++) if (!std::strncmp(argv[i], "csv=", 4)) g_csv = argv[i] + 4;
  std::printf("%-22s %-26s %10s %10s %9s\n", "scenario", "measure", "integers", "float", "gap");
  for (double w : {1.0, 10.0, 40.0}) currentStep(w, true);
  currentStep(10, false);
  for (double w : {2.0, 5.0, 20.0}) speedHold(w, true);
  speedHold(5, false);
  reversal();
  torqueStart(0);
  torqueStart(10000);
  protections();
  std::printf("%s\n", g_fail ? "FAILED" : "all within the tolerances");
  return g_fail ? 1 : 0;
}
