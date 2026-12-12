// Virtual bench: the real SimpleFOC sources (BLDCMotor, FOCMotor, PID, LPF, current sense base class) compiled
// for the PC and run against a model of the GD32F130 split board (plant.cpp). Same motor/driver setup as
// lib/testbench/src/bench.cpp (GD32 env). See README.md.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <map>
#include <string>
#include <vector>
#include <new>
#include <utility>
#include "plant.h"
#include "BLDCMotor.h"
#include "common/base_classes/BLDCDriver.h"
#include "common/base_classes/CurrentSense.h"
#include "common/base_classes/Sensor.h"
#include "communication/SimpleFOCDebug.h"
#include "sensors/HallSensor.h"
#include "encoders/smoothing/SmoothingSensor.h"
#undef min  // Arduino macros, std::min/max below
#undef max

// ---------------------------------------------------------------- Arduino time from the plant
static Stream serial_;
Stream& Serial = serial_;
void pinMode(int, int) {}
void digitalWrite(int, int) {}
int analogRead(int) { return 0; }
static Plant* g_plant = nullptr;
unsigned long micros() { return g_plant ? (unsigned long)(g_plant->time() * 1e6) : 0; }
unsigned long millis() { return micros() / 1000; }
void delay(unsigned long ms) { if (g_plant) g_plant->advance(ms * 1e-3); }
void delayMicroseconds(unsigned int us) { if (g_plant) g_plant->advance(us * 1e-6); }

// ---------------------------------------------------------------- hall pins: read the plant, edges call the ISRs
enum { HALL_A_PIN = 1, HALL_B_PIN = 2, HALL_C_PIN = 3 };  // stand-ins for PB11, PF1, PC14
static void (*g_isr[4])() = {nullptr, nullptr, nullptr, nullptr};
int digitalRead(int pin) {
  if (!g_plant || pin < HALL_A_PIN || pin > HALL_C_PIN) return 0;
  return (g_plant->hallCode() >> (HALL_C_PIN - pin)) & 1;
}
void attachInterrupt(int irq, void (*isr)(), int) { if (irq >= 0 && irq < 4) g_isr[irq] = isr; }
static void hallEdge(int k) { if (g_isr[k + 1]) g_isr[k + 1](); }  // interrupt at the exact edge time
static HallSensor* g_hall = nullptr;
static void hallA() { g_hall->handleA(); }
static void hallB() { g_hall->handleB(); }
static void hallC() { g_hall->handleC(); }

// ---------------------------------------------------------------- driver, current sense, ideal sensor
class SimDriver : public BLDCDriver {
 public:
  Plant* p;
  explicit SimDriver(Plant* pl) : p(pl) {}
  int init() override { initialized = true; if (!_isset(voltage_limit) || voltage_limit <= 0 || voltage_limit > voltage_power_supply) voltage_limit = voltage_power_supply; return 1; }
  void enable() override { p->setEnabled(true); setPwm(0, 0, 0); }
  void disable() override { setPwm(0, 0, 0); p->setEnabled(false); }
  void setPwm(float Ua, float Ub, float Uc) override {
    Ua = _constrain(Ua, 0.0f, voltage_limit); Ub = _constrain(Ub, 0.0f, voltage_limit); Uc = _constrain(Uc, 0.0f, voltage_limit);
    dc_a = _constrain(Ua / voltage_power_supply, 0.0f, 1.0f);
    dc_b = _constrain(Ub / voltage_power_supply, 0.0f, 1.0f);
    dc_c = _constrain(Uc / voltage_power_supply, 0.0f, 1.0f);
    p->setDuty(dc_a, dc_b, dc_c);
  }
  void setPhaseState(PhaseState, PhaseState, PhaseState) override {}
};

class SimCurrentSense : public CurrentSense {
 public:
  Plant* p;
  explicit SimCurrentSense(Plant* pl) : p(pl) {}
  int init() override { initialized = true; return 1; }
  PhaseCurrent_s getPhaseCurrents() override { return {(float)p->adc_a, (float)p->adc_b, 0.0f}; }  // 2 phases
};

class SimSensor : public Sensor {  // ideal encoder on the rotor
 public:
  Plant* p;
  explicit SimSensor(Plant* pl) : p(pl) {}
  float getSensorAngle() override { float a = std::fmod((float)p->mechAngle(), _2PI); return a < 0 ? a + _2PI : a; }
};

// constructs an object in zeroed memory, like a global of the firmware (freed by the OS at exit: a few per run)
template <class T, class... A> T* zeroNew(A&&... a) {
  void* m = calloc(1, sizeof(T));
  return new (m) T(std::forward<A>(a)...);
}

// ---------------------------------------------------------------- configuration
typedef std::map<std::string, double> Cfg;
static Cfg defaults() {
  return {{"mode", 0}, {"mt", 0}, {"wref", 0.5}, {"olv", 1.2}, {"target", 1}, {"tsim", 3}, {"loop_us", 250},
          {"comp", 0}, {"thr", 0.2}, {"dm", 0}, {"de", 0}, {"cmax", 1.5}, {"ilim", 2}, {"vlim", 4}, {"bw", 100},
          {"tl", 0}, {"tload", 0}, {"seed", 12345}, {"noise", 0.20}, {"R", 0.48}, {"tsw", 0.75e-6}, {"coss", 5e-9},
          {"vf", 0.8}, {"vbus", 25.8}, {"cbus", 0}, {"rsup", 0.1}, {"isink", 0}, {"isrc", 0}, {"quiet", 1}, {"rec", 0},
          {"sensor", 1}, {"zero", 2.09}, {"hoff", 0}, {"hea", 0}, {"heb", 0}, {"hec", 0}, {"hda", 0}, {"hdb", 0}, {"hdc", 0}, {"hhyst", 0},
          {"vp", 0.5}, {"vi", 10}, {"vtf", 0.005}, {"mds", 0}, {"th0", 20}, {"cog", 0}, {"ncog", 270}, {"cogph", 0}, {"tc", 0.05}, {"ts", 0}, {"vs", 0.05}, {"offa", 0}, {"offb", 0}, {"gaina", 0}, {"gainb", 0}, {"tstat", -1}, {"J", 0.01}, {"B", 0.002},
          {"lsat", 0}, {"isat", 10}, {"h5", 0}, {"h7", 0}, {"tset", 0}};
}
// sensor (modes 1, 2): 1 halls + SmoothingSensor as on the bench, 0 ideal encoder
// mode: 0 velocity open loop, 1 velocity closed loop, 2 torque closed loop, 3 calibration, 4 static vector
// mt: 0 voltage, 2 foc_current (bench MT command)

struct Result {
  double cal_R = NAN, cal_U = NAN, stat_i = NAN, f1 = NAN, thd = NAN, z = NAN, vm = NAN, w = NAN, iq = NAN;
  double wsd = NAN, west = NAN, westsd = NAN, stopped = NAN, aerr = NAN, aerrsd = NAN;  // closed loop statistics
  long edges = 0;
  // hall edge metrics of the bench tools (lowspeed_campaign.py, stall_sectors.py): stall = edge interval > 3x
  // nominal; mean time spent in each hall state / nominal (index = hall code 1..6)
  int stalls = -1; double cv = NAN, sector[8] = {NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN};
  double ud = NAN, uq = NAN, idm = NAN, iqm = NAN;  // means over the last 40 %
  int periods = 0;
};

// THD of ia folded over the last whole electrical periods (same as the page and tools/fold_compare style)
static void fold(const std::vector<PlantSample>& r, double fe, double frac, Result& o) {
  if (r.empty() || fe <= 0) return;
  double T = 1 / fe, t1 = r.back().t;
  int np = (int)std::floor(t1 * (1 - frac) / T);
  if (np < 1) return;
  double t0 = t1 - np * T;
  const int B = 360;
  std::vector<double> acc(B, 0), cnt(B, 0);
  for (auto& s : r) if (s.t >= t0) { int b = std::min(B - 1, (int)(std::fmod((s.t - t0) / T, 1.0) * B)); acc[b] += s.ia; cnt[b]++; }
  for (int i = 0; i < B; i++) acc[i] = cnt[i] ? acc[i] / cnt[i] : 0;
  auto H = [&](int n) { double c = 0, s = 0; for (int i = 0; i < B; i++) { c += acc[i] * std::cos(2 * M_PI * n * i / B); s += acc[i] * std::sin(2 * M_PI * n * i / B); } return 2 * std::hypot(c, s) / B; };
  double f1 = H(1), h = 0, pk = 0; int zc = 0;
  for (int n = 2; n <= 30; n++) h += H(n) * H(n);
  for (double v : acc) pk = std::max(pk, std::fabs(v));
  for (double v : acc) if (std::fabs(v) < 0.1 * pk) zc++;
  o.f1 = f1; o.thd = f1 > 1e-3 ? std::sqrt(h) / f1 * 100 : NAN; o.z = 100.0 * zc / B; o.periods = np;
}

static Result run(const Cfg& c, FILE* trace = nullptr) {
  auto g = [&](const char* k) { return c.at(k); };
  int mode = (int)g("mode");
  PlantParams pp;
  pp.R = g("R"); pp.tsw = g("tsw"); pp.coss = g("coss"); pp.vf = g("vf"); pp.vbus = g("vbus"); pp.noise = g("noise");
  pp.cbus = g("cbus"); pp.rsup = g("rsup"); pp.isink = g("isink"); pp.isrc = g("isrc");
  pp.lsat = g("lsat"); pp.isat = g("isat"); pp.h5 = g("h5"); pp.h7 = g("h7"); pp.tset = g("tset");
  pp.seed = (uint32_t)g("seed"); pp.tl = g("tl"); pp.tload = g("tload"); pp.locked = mode >= 3;
  pp.rec_dt = 1.0 / pp.fpwm / 4;
  pp.hoff = g("hoff"); pp.hea = g("hea"); pp.heb = g("heb"); pp.hec = g("hec"); pp.hhyst = g("hhyst");
  pp.hda = g("hda"); pp.hdb = g("hdb"); pp.hdc = g("hdc");
  pp.th0 = g("th0") * M_PI / 180;
  pp.cog = g("cog"); pp.ncog = g("ncog"); pp.cogph = g("cogph"); pp.tc = g("tc"); pp.ts = g("ts"); pp.vs = g("vs");
  pp.J = g("J"); pp.B = g("B"); pp.offa = g("offa"); pp.offb = g("offb"); pp.gaina = g("gaina"); pp.gainb = g("gainb");
  Plant plant(pp);
  g_plant = &plant;

  // ---- bench.cpp setup (GD32 env)
  // the firmware objects are globals: zero-initialised before their constructor runs (some members, e.g. the
  // electrical angle used by the first open loop loopFOC, are not set by the constructors). Same here.
  BLDCMotor& motor = *zeroNew<BLDCMotor>(15, 0.1664f, 17.0f, 0.00036858f, 0.00036858f);
  SimDriver& driver = *zeroNew<SimDriver>(&plant);
  SimCurrentSense& cs = *zeroNew<SimCurrentSense>(&plant);
  SimSensor& sensor = *zeroNew<SimSensor>(&plant);
  HallSensor& hall = *zeroNew<HallSensor>((int)HALL_A_PIN, (int)HALL_B_PIN, (int)HALL_C_PIN, 15);
  SmoothingSensor& smooth = *zeroNew<SmoothingSensor>(hall, motor);
  g_hall = &hall;
  for (auto& f : g_isr) f = nullptr;
  plant.onHall = hallEdge;
  const bool use_hall = g("sensor") != 0;
  Serial.quiet = g("quiet") != 0;
  SimpleFOCDebug::enable(&Serial);
  driver.voltage_power_supply = 26.0f;  // SUPPLY_VOLTAGE (the real bus is pp.vbus)
  driver.pwm_frequency = 16000;
  driver.voltage_limit = 26.0f * 0.95f;  // DRIVER_VOLTAGE_LIMIT_RATIO
  driver.init();
  motor.linkDriver(&driver);
  cs.linkDriver(&driver);
  cs.init();
  cs.skip_align = true;
  motor.linkCurrentSense(&cs);
  motor.voltage_sensor_align = 1.5f;  // ALIGN_VOLTAGE (GD32)
  motor.voltage_limit = (float)g("vlim");
  motor.current_limit = (float)g("ilim");
  motor.velocity_limit = 10.0f;
  motor.foc_modulation = FOCModulationType::SpaceVectorPWM;
  motor.torque_controller = TorqueControlType::voltage;
  motor.controller = MotionControlType::velocity_openloop;
  motor.LPF_current_q.Tf = 0.002f;  // CURRENT_LPF_TF (overwritten by tuneCurrentController below, as on the bench)
  motor.LPF_current_d.Tf = 0.002f;
  motor.deadtime_compensation = 0;
  motor.deadtime_comp_threshold = (float)g("thr");
  motor.deadtime_comp_use_measured = (int8_t)g("dm");
  if ((mode == 1 || mode == 2) && use_hall) {  // bench.cpp: known alignment, initFOC does not move the motor
    hall.init();
    hall.enableInterrupts(hallA, hallB, hallC);
    motor.linkSensor(&smooth);
    motor.zero_electric_angle = (float)g("zero");  // SENSOR_ZERO_ANGLE
    motor.sensor_direction = Direction::CCW;       // SENSOR_DIRECTION
  } else if (mode == 1 || mode == 2) { motor.linkSensor(&sensor); motor.zero_electric_angle = 0; motor.sensor_direction = Direction::CW; }
  motor.PID_velocity.P = (float)g("vp"); motor.PID_velocity.I = (float)g("vi"); motor.LPF_velocity.Tf = (float)g("vtf");
  motor.motion_downsample = (unsigned)g("mds");
  motor.init();
  motor.tuneCurrentController((float)g("bw"));
  motor.initFOC();
  motor.disable();

  Result o;
  if (mode == 3) {  // DC calibration, rotor locked
    motor.enable();  // bench DC command: the motor is enabled for the calibration
    Serial.log.clear();
    float u = motor.calibrateDeadtimeCompensation((float)g("cmax"));
    o.cal_U = u;
    auto k = Serial.log.find("Est. R: ");  // the library only prints the fitted R
    if (k != std::string::npos) o.cal_R = atof(Serial.log.c_str() + k + 8);
    if (trace) {
      fprintf(trace, "t,ia,ib,ic,id,iq\n");
      for (size_t i = 0; i < plant.rec.size(); i += 40) { auto& q = plant.rec[i]; fprintf(trace, "%.5f,%.4f,%.4f,%.4f,%.4f,%.4f\n", q.t, q.ia, q.ib, q.ic, q.id, q.iq); }
    }
    motor.disable();
    g_plant = nullptr;
    return o;
  }
  motor.torque_controller = g("mt") == 2 ? TorqueControlType::foc_current : TorqueControlType::voltage;
  float target = 0;
  if (mode == 0) { motor.controller = MotionControlType::velocity_openloop; target = (float)g("wref"); }
  else if (mode == 1) { motor.controller = MotionControlType::velocity; target = (float)g("wref"); }
  else if (mode == 2) { motor.controller = MotionControlType::torque; target = (float)g("target"); }
  else { motor.controller = MotionControlType::velocity_openloop; target = 0; }
  motor.deadtime_compensation = (float)g("comp");
  auto updateVoltageLimit = [&]() {  // bench.cpp updateVoltageLimit()
    if (motor.controller == MotionControlType::velocity_openloop && motor.torque_controller == TorqueControlType::voltage) {
      float v = (float)g("olv");
      if (g("de") != 0) v -= (4.0f / _PI) * motor.deadtime_compensation;
      motor.updateVoltageLimit(v > 0 ? v : 0);
    } else motor.updateVoltageLimit((float)g("vlim"));
  };
  updateVoltageLimit();
  motor.enable();
  const double T = g("tsim"), dt = g("loop_us") * 1e-6, t_start = plant.time();
  const double t_stat = g("tstat") >= 0 ? g("tstat") : 0.6 * T;
  double vm = 0; long nvm = 0, e0 = plant.hall_edges;
  double sud = 0, suq = 0, sid = 0, siq = 0, ws = 0, ws2 = 0, es = 0, es2 = 0, ns = 0, nstop = 0, aes = 0, aes2 = 0;
  while (plant.time() - t_start < T) {
    updateVoltageLimit();
    motor.loopFOC();
    motor.move(plant.time() - t_start >= 5e-3 ? target : 0);
    if (plant.time() - t_start > t_stat) {
      vm += std::hypot(motor.voltage.q, motor.voltage.d); nvm++;
      sud += motor.voltage.d; suq += motor.voltage.q; sid += plant.id; siq += plant.iq;
      if (motor.sensor) {  // speed (true and estimated) and electrical angle error, sampled every loop
        double wt = plant.w, we = motor.shaft_velocity;
        double ae = std::remainder((double)motor.electrical_angle - std::fmod(plant.th, 2 * M_PI), 2 * M_PI);
        ws += wt; ws2 += wt * wt; es += we; es2 += we * we; aes += ae; aes2 += ae * ae; ns++;
        if (std::fabs(wt) < 0.05) nstop++;
      }
    }
    plant.advance(dt);
  }
  o.edges = plant.hall_edges - e0;
  if (motor.sensor && target != 0 && mode == 1) {
    const double nominal = (2 * M_PI / 90) / std::fabs(target);
    double acc[8] = {0}, n[8] = {0}, si = 0, si2 = 0; int ni = 0, st = 0;
    for (size_t i = 0; i + 1 < plant.edges.size(); i++) {
      if (plant.edges[i].t < t_start + t_stat) continue;
      double d = (plant.edges[i + 1].t - plant.edges[i].t) / nominal;
      int c = plant.edges[i].code;
      acc[c] += d; n[c]++; si += d; si2 += d * d; ni++; st += d > 3;
    }
    o.stalls = st;
    if (ni > 1) { double m = si / ni; o.cv = std::sqrt(std::max(0.0, si2 / ni - m * m)) / m * 100; }
    for (int c = 1; c <= 6; c++) o.sector[c] = n[c] ? acc[c] / n[c] : NAN;
  }
  if (nvm) { o.ud = sud / nvm; o.uq = suq / nvm; o.idm = sid / nvm; o.iqm = siq / nvm; }
  if (ns > 0) {
    auto sd = [&](double s, double s2) { return std::sqrt(std::max(0.0, s2 / ns - (s / ns) * (s / ns))); };
    o.wsd = sd(ws, ws2); o.west = es / ns; o.westsd = sd(es, es2); o.stopped = 100 * nstop / ns;
    o.aerr = aes / ns * 180 / M_PI; o.aerrsd = sd(aes, aes2) * 180 / M_PI;
  }
  motor.disable();
  g_plant = nullptr;
  o.vm = nvm ? vm / nvm : NAN;
  // trim the record to the run and fold
  std::vector<PlantSample> r;
  for (auto& s : plant.rec) if (s.t >= t_start) { PlantSample q = s; q.t -= (float)t_start; r.push_back(q); }
  double w = 0; int nw = 0;
  for (auto& s : r) if (s.t > 0.6 * T) { w += s.w; nw++; }
  o.w = nw ? w / nw : NAN;
  // static vector: uq = olv at angle 0, i.e. phases B and C driven (bench: "2.1 V between the two driven phases")
  if (mode == 4) { double s = 0; int n = 0; for (auto& q : r) if (q.t > 0.6 * T) { s += q.ib; n++; } o.stat_i = n ? s / n : NAN; }
  else {
    double fe = mode == 0 ? 15 * g("wref") / (2 * M_PI) : std::fabs(o.w) * 15 / (2 * M_PI);
    fold(r, fe, mode == 0 ? 0.35 : 0.4, o);
  }
  if (trace) {
    fprintf(trace, "t,ia,ib,ic,id,iq,w,theta,te\n");
    int step = std::max(1, (int)g("rec"));
    for (size_t i = 0; i < r.size(); i += step) { auto& s = r[i]; fprintf(trace, "%.6f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f\n", s.t, s.ia, s.ib, s.ic, s.id, s.iq, s.w, s.th, s.te); }
  }
  return o;
}

// ---------------------------------------------------------------- bench comparison (docs/test-log.md, 2026-11-18, GD32)
struct Check { const char* name; Cfg over; const char* what; double bench, tol; double Result::*field; };

static int compare(const Cfg& base) {
  const double inf = 1e9;
  std::vector<Check> cs = {
      {"Static vector 1.2 V", {{"mode", 4}, {"olv", 1.2}, {"tsim", 0.15}}, "phase B current [A]", 0.72, 0.15, &Result::stat_i},
      {"Static vector 0.6 V", {{"mode", 4}, {"olv", 0.6}, {"tsim", 0.15}}, "phase B current [A]", 0.0, 1e9, &Result::stat_i},
      {"MT0 1.2 V 0.5 rad/s", {{"mode", 0}, {"olv", 1.2}}, "fundamental [A]", 0.70, 0.15, &Result::f1},
      {"MT0 1.2 V + D0.605 DE1", {{"mode", 0}, {"olv", 1.2}, {"comp", 0.605}, {"de", 1}}, "fundamental [A]", 0.64, 0.20, &Result::f1},
      {"MT0 1.8 V 0.5 rad/s", {{"mode", 0}, {"olv", 1.8}}, "fundamental [A]", 2.05, 0.10, &Result::f1},
      {"MT0 1.8 V + D0.605 DE1", {{"mode", 0}, {"olv", 1.8}, {"comp", 0.605}, {"de", 1}}, "fundamental [A]", 2.02, 0.10, &Result::f1},
      {"MT0 1.8 V 0.5 rad/s", {{"mode", 0}, {"olv", 1.8}}, "THD [%] (info)", 10.0, inf, &Result::thd},
      {"MT0 1.8 V + D0.605 DE1", {{"mode", 0}, {"olv", 1.8}, {"comp", 0.605}, {"de", 1}}, "THD [%] (info)", 2.7, inf, &Result::thd},
      {"MT2 1 A 2 rad/s, loop 1.26 kHz", {{"mode", 0}, {"mt", 2}, {"ilim", 1}, {"wref", 2}, {"loop_us", 796}, {"tsim", 2}}, "|u| [V]", 1.51, 0.15, &Result::vm},
      {"MT2 1 A + D0.605", {{"mode", 0}, {"mt", 2}, {"ilim", 1}, {"wref", 2}, {"loop_us", 796}, {"tsim", 2}, {"comp", 0.605}}, "|u| [V]", 0.83, 0.15, &Result::vm},
      {"MT2 1 A + D0.605", {{"mode", 0}, {"mt", 2}, {"ilim", 1}, {"wref", 2}, {"loop_us", 796}, {"tsim", 2}, {"comp", 0.605}}, "THD [%] (info)", 21.0, inf, &Result::thd},
  };
  int fail = 0;
  printf("%-32s %-20s %8s %15s %5s\n", "test", "quantity", "bench", "sim", "");
  // calibration: the library stops its coarse ramp on a single noisy reading, so the result depends on the noise
  // draw: compare the bench value with the mean +- 2 sd over 10 seeds
  {
    double su = 0, suu = 0, sr = 0, srr = 0; const int n = 10;
    for (int k = 0; k < n; k++) { Cfg c = base; c["mode"] = 3; c["seed"] = 1000 + k; Result r = run(c); su += r.cal_U; suu += r.cal_U * r.cal_U; sr += r.cal_R; srr += r.cal_R * r.cal_R; }
    double mu = su / n, du = std::sqrt(std::max(0.0, suu / n - mu * mu)), mr = sr / n, dr = std::sqrt(std::max(0.0, srr / n - mr * mr));
    bool oku = std::fabs(0.605 - mu) <= 2 * du + 0.03, okr = std::fabs(0.50 - mr) <= 2 * dr + 0.03;
    fail += !oku + !okr;
    printf("%-32s %-20s %8.3f %8.3f +-%5.3f %5s\n", "Calibration DC1.5 (10 draws)", "compensation [V]", 0.605, mu, du, oku ? "ok" : "FAIL");
    printf("%-32s %-20s %8.3f %8.3f +-%5.3f %5s\n", "Calibration DC1.5 (10 draws)", "R estimate [Ohm]", 0.50, mr, dr, okr ? "ok" : "FAIL");
  }
  std::map<std::string, Result> cache;
  for (auto& k : cs) {
    Cfg c = base;
    std::string key;
    for (auto& kv : k.over) { c[kv.first] = kv.second; key += kv.first + "=" + std::to_string(kv.second) + ";"; }
    if (!cache.count(key)) cache[key] = run(c);
    double v = cache[key].*(k.field), err = std::fabs(v / k.bench - 1);
    bool ok = k.tol >= inf || (std::isfinite(v) && err <= k.tol);
    if (k.bench == 0) err = 0;
    if (!ok) fail++;
    printf("%-32s %-20s %8.3f %15.3f %5s\n", k.name, k.what, k.bench, v, k.tol >= inf ? "info" : ok ? "ok" : "FAIL");
    fflush(stdout);
  }
  printf("%s\n", fail ? "MODEL OUT OF TOLERANCE" : "model within tolerance of the bench log");
  return fail ? 1 : 0;
}

int main(int argc, char** argv) {
  Cfg c = defaults();
  bool cmp = false; const char* out = nullptr;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "compare") { cmp = true; continue; }
    auto e = a.find('=');
    if (e == std::string::npos) { fprintf(stderr, "argument key=value expected: %s\n", argv[i]); return 2; }
    std::string k = a.substr(0, e), v = a.substr(e + 1);
    if (k == "out") { out = argv[i] + e + 1; continue; }
    if (!c.count(k)) { fprintf(stderr, "unknown key %s\n", k.c_str()); return 2; }
    c[k] = atof(v.c_str());
  }
  if (cmp) return compare(c);
  FILE* f = out ? fopen(out, "w") : nullptr;
  Result r = run(c, f);
  if (f) fclose(f);
  printf("w %.3f rad/s, fundamental %.3f A, THD %.2f %%, |i|<10%% %.1f %% (%d periods), |u| %.3f V, cal %.4f V, static %.3f A, cal R %.3f Ohm\n",
         r.w, r.f1, r.thd, r.z, r.periods, r.vm, r.cal_U, r.stat_i, r.cal_R);
  printf("means: ud %.3f uq %.3f V, true id %.3f iq %.3f A\n", r.ud, r.uq, r.idm, r.iqm);
  if (r.stalls >= 0) {
    printf("hall edges: interval cv %.0f %%, stalls (> 3x nominal) %d, mean time per hall state / nominal:", r.cv, r.stalls);
    for (int c : {1, 5, 4, 6, 2, 3}) printf(" %d:%.2f", c, r.sector[c]);
    printf("\n");
  }
  if (std::isfinite(r.wsd))
    printf("closed loop (stats window): true w sd %.3f, stopped %.1f %%, estimated w %.3f sd %.3f, angle error %.1f sd %.1f deg el., %ld hall edges\n",
           r.wsd, r.stopped, r.west, r.westsd, r.aerr, r.aerrsd, r.edges);
  return 0;
}
