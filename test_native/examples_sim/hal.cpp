// Hardware of an unmodified SimpleFOC example, simulated: Arduino pins, PWM (3PWM / 6PWM), interrupts, Serial and
// time are bound to the board and motor model of ../benchsim (plant.cpp). The test file says which pin is which
// signal and which motor to simulate; the sketch itself is compiled as it is in the library.
//
//   ./run <test file>     test file: key=value lines (wiring, model), "@<s> <serial line>" (input at that time),
//                         "expect <t0> <t1> speed|speed_sd <lo> <hi>" (true speed in rad/s over [t0, t1], mean or
//                         standard deviation); times counted from the end of setup()
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <PciManager.h>
#include "plant.h"
#include "drivers/hardware_api.h"
#include "current_sense/hardware_api.h"
#include <map>
#include <vector>
#include <string>
#include <fstream>
#include <sstream>
#include <cmath>

HardwareSerial Serial;
SPIClass SPI;
TwoWire Wire;
PciManagerClass PciManager;

void setup();  // the sketch
void loop();

static Plant* g_plant = nullptr;
static std::map<std::string, double> cfg;
static double C(const char* k, double d) { auto it = cfg.find(k); return it == cfg.end() ? d : it->second; }
static int P(const char* k) { return (int)C(k, -1000); }
static std::string g_log;
static bool g_echo = true;

void sim_out(const char* x) {
  g_log += x;
  if (g_echo) fputs(x, stdout);
}

// ---------------------------------------------------------------- time
unsigned long micros() { return g_plant ? (unsigned long)(g_plant->time() * 1e6) : 0; }
unsigned long millis() { return micros() / 1000; }
static void advance(double s);
void delay(unsigned long ms) { advance(ms * 1e-3); }
void delayMicroseconds(unsigned int us) { advance(us * 1e-6); }
void yield() {}

// ---------------------------------------------------------------- pins
static std::map<int, void (*)()> g_isr;
static std::map<int, int> g_out;
void pinMode(int, int) {}
void digitalWrite(int pin, int v) {
  g_out[pin] = v;
  if (g_plant && pin == P("pin_en")) g_plant->setEnabled(v != 0);
}
int digitalRead(int pin) {
  if (!g_plant) return 0;
  int c = g_plant->hallCode();
  if (pin == P("pin_hall_a")) return c >> 2 & 1;
  if (pin == P("pin_hall_b")) return c >> 1 & 1;
  if (pin == P("pin_hall_c")) return c & 1;
  if (pin == P("pin_enc_a")) return g_plant->encA();
  if (pin == P("pin_enc_b")) return g_plant->encB();
  auto it = g_out.find(pin);
  return it == g_out.end() ? 0 : it->second;
}
int analogRead(int) { return 0; }
void analogWrite(int, int) {}
void analogReadResolution(int) {}
void analogWriteResolution(int) {}
void attachInterrupt(int irq, void (*isr)(), int) { g_isr[irq] = isr; }
void detachInterrupt(int irq) { g_isr.erase(irq); }
unsigned long pulseIn(int, int, unsigned long) { return 0; }
long random(long a, long b) { return b ? a + rand() % (b - a) : rand() % a; }
void randomSeed(unsigned long s) { srand((unsigned)s); }

static std::vector<PciListener*> g_pci;
void PciManagerClass::registerListener(PciListener* l) { g_pci.push_back(l); }

static void pinEdge(int pin) {
  auto it = g_isr.find(pin);
  if (it != g_isr.end() && it->second) it->second();
  for (auto* l : g_pci) if (l->pciPin == pin) l->pciHandleChange(digitalRead(pin));
}
static void hallEdge(int k) { pinEdge(k == 0 ? P("pin_hall_a") : k == 1 ? P("pin_hall_b") : P("pin_hall_c")); }
static void encEdge(int k) { pinEdge(k == 0 ? P("pin_enc_a") : P("pin_enc_b")); }

// ---------------------------------------------------------------- SimpleFOC hardware_api (overrides the weak generic ones)
struct SimPwm { long freq; };
static SimPwm g_pwm;
static void* configure(long f) {
  if (!f || f == NOT_SET) f = (long)C("pwm", 25000);
  g_pwm = {f};
  g_plant->configure((double)f, 0);  // 3PWM: the driver chip makes its own dead time, not modelled (td 0)
  return &g_pwm;
}
void* _configure3PWM(long f, const int, const int, const int) { return configure(f); }
void _writeDutyCycle3PWM(float a, float b, float c, void*) {
  g_plant->setDuty(a, b, c);
  if (P("pin_en") < 0) g_plant->setEnabled(true);  // no enable pin: always switching
}

// ---------------------------------------------------------------- simulation
static double g_next_print = 0;
struct Sample { double t, w; };
static std::vector<Sample> g_samples;
static double g_last_sample = -1;
static void advance(double s) {
  if (!g_plant) return;
  const double h = 10e-6;
  double end = g_plant->time() + s;
  while (g_plant->time() < end - 1e-12) {
    g_plant->advance(std::min(h, end - g_plant->time()));
    if (g_plant->time() - g_last_sample >= 1e-3) { g_samples.push_back({g_plant->time(), g_plant->w}); g_last_sample = g_plant->time(); }
  }
}

int main(int argc, char** argv) {
  if (argc < 2) { fprintf(stderr, "usage: %s <test file> [quiet]\n", argv[0]); return 2; }
  g_echo = argc < 3;
  std::ifstream f(argv[1]);
  if (!f) { fprintf(stderr, "cannot read %s\n", argv[1]); return 2; }
  struct Cmd { double t; std::string line; };
  struct Expect { double t0, t1, lo, hi; std::string what; };
  std::vector<Cmd> cmds;
  std::vector<Expect> expects;
  std::string ln;
  while (std::getline(f, ln)) {
    if (ln.empty() || ln[0] == '#') continue;
    if (ln[0] == '@') { size_t sp = ln.find(' '); cmds.push_back({atof(ln.c_str() + 1), sp == std::string::npos ? "" : ln.substr(sp + 1)}); continue; }
    if (ln.rfind("expect ", 0) == 0) {
      std::istringstream ss(ln.substr(7)); Expect e; ss >> e.t0 >> e.t1 >> e.what >> e.lo >> e.hi; expects.push_back(e); continue;
    }
    size_t eq = ln.find('=');
    if (eq != std::string::npos) cfg[ln.substr(0, eq)] = atof(ln.c_str() + eq + 1);
  }
  PlantParams pp;
  pp.vbus = C("vbus", 12); pp.R = C("R", 5); pp.Ld = pp.Lq = C("L", 2e-3); pp.kv = C("kv", 100); pp.pp = (int)C("pp", 11);
  pp.J = C("J", 2e-5); pp.tc = C("tc", 0.002); pp.B = C("B", 1e-5); pp.noise = C("noise", 0); pp.tsw = 0; pp.td = 0;
  pp.th0 = C("th0", 20) * M_PI / 180; pp.ppr = C("ppr", 0); pp.fpwm = C("pwm", 25000);
  g_plant = new Plant(pp);
  g_plant->onHall = hallEdge;
  g_plant->onEnc = encEdge;
  const double loop_s = C("loop_us", 100) * 1e-6, tsim = C("tsim", 5);
  setup();
  const double t0 = g_plant->time();  // scenario times count from here
  if (g_echo) printf("[setup() done at %.3f s]\n", t0);
  for (auto& c : cmds) c.t += t0;
  for (auto& e : expects) { e.t0 += t0; e.t1 += t0; }
  g_next_print = t0;
  size_t ci = 0;
  while (g_plant->time() < t0 + tsim) {
    while (ci < cmds.size() && cmds[ci].t <= g_plant->time()) {
      for (char c : cmds[ci].line) Serial.in.push_back(c);
      Serial.in.push_back('\n');
      if (g_echo) printf("[%.3f s] > %s\n", g_plant->time() - t0, cmds[ci].line.c_str());
      ci++;
    }
    loop();
    advance(loop_s);
    if (g_plant->time() >= g_next_print) {
      if (g_echo) printf("[%.3f s] true speed %.3f rad/s\n", g_plant->time() - t0, g_plant->w);
      g_next_print += C("print_s", 0.5);
    }
  }
  int fail = 0;
  for (auto& e : expects) {
    double s = 0, s2 = 0; int n = 0;
    for (auto& x : g_samples) if (x.t >= e.t0 && x.t <= e.t1) { s += x.w; s2 += x.w * x.w; n++; }
    double m = n ? s / n : NAN, sd = n ? std::sqrt(std::max(0.0, s2 / n - m * m)) : NAN;
    double v = e.what == "speed" ? m : e.what == "speed_sd" ? sd : NAN;
    bool ok = n && v >= e.lo && v <= e.hi;
    printf("%s  %s %.2f-%.2f s: %.3f (expected %g .. %g)\n", ok ? "PASS" : "FAIL", e.what.c_str(), e.t0 - t0, e.t1 - t0, v, e.lo, e.hi);
    fail += !ok;
  }
  return fail ? 1 : 0;
}
