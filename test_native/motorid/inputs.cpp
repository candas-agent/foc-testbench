// src/motorid with inputs missing or fixed by hand, and constants already known (Candas1/simplefoc-work#139). Same wheel and board as
// bench.cpp, 8 runs per case (noise, start angle, place of the bump). For each constant: rms error [%] (worst) and how it was found:
// = given, V to multiply by the bus voltage (done here with the true value), - not found.
// ./inputs [case number]
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include "plant.h"
#include "../../src/motorid/motor_id.h"

struct Setup { PlantParams p; mid_config c = {}; bool vbus_read = false; };
static const double TS = 62.5e-6, VREF = 26;


static PlantParams board() {
  PlantParams p;
  p.vbus = VREF; p.cbus = 0; p.fpwm = 16000; p.td = 0.625e-6; p.tsw = 0.2e-6; p.coss = 3e-9; p.vf = 0.8; p.rds = 0.008;
  p.R = 0.19; p.Ld = 0.358e-3; p.Lq = 0.430e-3; p.ed = 0.162; p.eq = 0.317; p.fe = 2170; p.feq = 880;
  p.kv = 17.17; p.pp = 15; p.J = 0.0057; p.tc = 0.177; p.B = 0.00289; p.cog = 0.004; p.ncog = 1;
  p.hoff = -1.1; p.hea = 0.5; p.heb = -0.4; p.hec = -0.4; p.hda = 0.3; p.hdb = 0.25; p.hdc = 0.05;
  p.noise = 0.063; p.hjit = 1.0; p.offa = p.offb = 0; p.rec_dt = 0;
  return p;
}
static void halls(int32_t lower[8]) {
  for (int c = 0; c < 8; c++) lower[c] = -1;
  for (int k = 0; k < 6; k++) {
    auto on = [&](double start) { return std::fmod(60 + 60 * k - start + 720, 360) < 180; };
    lower[(on(30) ? 1 : 0) | (on(270) ? 2 : 0) | (on(150) ? 4 : 0)] = (int32_t)((30 + 60 * k) * 65536 / 360);
  }
}
static void run(const char* name, std::function<void(Setup&)> change) {
  double sq[MID_VALUES] = {0}, worst[MID_VALUES] = {0}, peak = 0, fast = 0, time = 0, volts = 0; int how[MID_VALUES] = {0}, ok = 0, last = 0; const int N = 8;
  for (int q = 0; q < N; q++) {
    Setup s; s.p = board(); PlantParams& p = s.p; p.seed = 100 + q; p.cogph = q * 1.3;
    mid_config& c = s.c; c.kp = 2.0106 / VREF * 64 * 4096; c.ki = .0487 / VREF * 64 * 4096; c.level = 3 * 512; c.trip = 8 * 512; c.late = 32768; halls(c.hall_lower);
    c.pole_pairs = 15; c.vbus = VREF; c.volt_held = 2.5 / VREF * 32768; c.volt_rest = 1.16 / VREF * 32768; change(s);
    Plant plant(p); plant.th = .4 + q * .61; plant.setEnabled(true); plant.setDuty(.5, .5, .5);
    auto read = [](double x, double lsb) { return lsb * std::lround(x / lsb); };
    uint32_t rs = 1 + q; auto gauss = [&]() { double x = -6; for (int n = 0; n < 12; n++) { rs = rs * 1664525u + 1013904223u; x += rs / 4294967296.; } return x; };
    double z[2] = {0, 0}, var = 0, zb = 0, acc = plant.isup_acc; const int rest = 3200;
    auto bus = [&]() { const double i = (plant.isup_acc - acc) / TS; acc = plant.isup_acc; return read(i + .012 * gauss(), .02); };   // F103: 50 steps per ampere, noise of the real board
    for (int k = 0; k < rest; k++) { plant.advance(TS); const double a = read(plant.adc_a, .03), b = read(plant.adc_b, .03); z[0] += a / rest; z[1] += b / rest; var += (a * a + b * b) / rest / 2; zb += bus() / rest; }
    c.noise = 2 * (var - (z[0] * z[0] + z[1] * z[1]) / 2) * 262144;
    mid_start(&c); int st; long n = 0;
    for (;; n++) {
      const int m = plant.hallCode(); plant.advance(TS); const uint32_t h = (m & 4 ? 1 : 0) | (m & 2 ? 2 : 0) | (m & 1 ? 4 : 0);
      int32_t i[3] = {(int32_t)std::lround((read(plant.adc_a, .03) - z[0]) * 512), (int32_t)std::lround((read(plant.adc_b, .03) - z[1]) * 512), 0}, d[3]; i[2] = -i[0] - i[1];
      if (c.absent & MID_CURRENTS) i[0] = i[1] = i[2] = 99999;      // must not be used
      const double ib = bus() - zb; if (s.vbus_read || c.bus_current) mid_bus(s.vbus_read ? (int32_t)std::lround(read(plant.vb, .0125) / VREF * 32768) : 32768, c.bus_current ? (int32_t)std::lround(ib * 4096) : 0);
      st = mid_period(i, c.absent & MID_HALLS ? 0 : h, d); mid_poll(); if (st != MID_BUSY) break;
      plant.setDuty(d[0] / 32768., d[1] / 32768., d[2] / 32768.);
      double x[3]; plant.phaseCurrents(x[0], x[1], x[2]); for (double y : x) peak = std::fmax(peak, std::fabs(y)); fast = std::fmax(fast, std::fabs(plant.w));
    }
    time += n * TS / N; mid_result r; if (st == MID_DONE) st = mid_finish(TS, &r); if (st != MID_DONE) { last = st; continue; }
    ok++; volts += r.vbus;
    const double R = p.R + p.rds, t[MID_VALUES] = {R, p.Lq, p.Ld, 60 / (2 * M_PI) / std::sqrt(3) / p.kv / p.pp, .87e-6, p.J, p.tc, p.B};
    const float f[MID_VALUES] = {r.r, r.lq, r.ld, r.flux, r.dead, r.inertia, r.dry, r.viscous};
    for (int v = 0; v < MID_VALUES; v++) {
      how[v] = r.how[v]; double e = f[v]; if (how[v] == MID_PER_VOLT) e *= VREF;
      e = 100 * (e / t[v] - 1); sq[v] += e * e; worst[v] = std::fmax(worst[v], std::fabs(e));
    }
  }
  std::printf("%-34s", name); if (!ok) { std::printf(" stopped: %d\n", last); return; }
  for (int v = 0; v < MID_VALUES; v++) { char t[40]; if (how[v] == MID_NO) std::snprintf(t, 40, "-"); else if (how[v] == MID_GIVEN) std::snprintf(t, 40, "="); else std::snprintf(t, 40, "%.1f (%.0f)%s", std::sqrt(sq[v] / ok), worst[v], how[v] == MID_PER_VOLT ? "V" : ""); std::printf(" %11s", t); }
  std::printf(" | %d/8 %.2f s %.1f A %.0f rad/s, bus %.2f V\n", ok, time, peak, fast, volts / ok);
}
int main(int argc, char** argv) {
  const int only = argc > 1 ? std::atoi(argv[1]) : -1; int n = 0;
  auto go = [&](const char* name, std::function<void(Setup&)> f) { if (only < 0 || only == n) run(name, f); n++; };
  auto soft = [](Setup& s) { s.p.cbus = 1000e-6; s.p.rsup = .5; s.p.isink = 1e3; };       // battery with long wires
  if (only <= 0) { std::printf("%-34s", ""); for (const char* v : {"R", "Lq", "Ld", "KV", "dead time", "inertia", "dry", "viscous"}) std::printf(" %11s", v); std::printf("\n"); }
  go("all measured", [](Setup&) {});
  go("bus fixed by hand, 4 % wrong", [](Setup& s) { s.p.vbus = 25; });
  go("bus moves (0.5 ohm), by hand", soft);
  go("bus moves (0.5 ohm), measured", [&](Setup& s) { soft(s); s.vbus_read = true; });
  go("no bus voltage", [](Setup& s) { s.c.vbus = 0; });
  go("no bus voltage, KV known", [](Setup& s) { s.c.vbus = 0; s.c.known.flux = 60 / (2 * M_PI) / std::sqrt(3) / 17.17 / 15; });
  go("no bus voltage, R known", [](Setup& s) { s.c.vbus = 0; s.c.known.r = .198; });
  go("no Halls", [](Setup& s) { s.c.absent = MID_HALLS; });
  go("R known", [](Setup& s) { s.c.known.r = .198; });
  go("KV known", [](Setup& s) { s.c.known.flux = 60 / (2 * M_PI) / std::sqrt(3) / 17.17 / 15; });
  go("R, L, dead time known", [](Setup& s) { s.c.known.r = .198; s.c.known.lq = .43e-3; s.c.known.ld = .358e-3; s.c.known.dead = .87e-6; });
  go("all electrical known", [](Setup& s) { s.c.known.r = .198; s.c.known.lq = .43e-3; s.c.known.ld = .358e-3; s.c.known.dead = .87e-6; s.c.known.flux = 60 / (2 * M_PI) / std::sqrt(3) / 17.17 / 15; });
  go("no current", [](Setup& s) { s.c.absent = MID_CURRENTS; });
  go("no current, R known", [](Setup& s) { s.c.absent = MID_CURRENTS; s.c.known.r = .198; });
  go("no current, R, dead time known", [](Setup& s) { s.c.absent = MID_CURRENTS; s.c.known.r = .198; s.c.known.dead = .87e-6; });
  go("no current, no bus voltage", [](Setup& s) { s.c.absent = MID_CURRENTS; s.c.vbus = 0; });
  go("bus current only", [](Setup& s) { s.c.absent = MID_CURRENTS; s.c.bus_current = 1; });
  go("bus current only, no Halls", [](Setup& s) { s.c.absent = MID_CURRENTS | MID_HALLS; s.c.bus_current = 1; });
  go("no current, no Halls", [](Setup& s) { s.c.absent = MID_CURRENTS | MID_HALLS; });
  for (double limit : {1., 1.5, 2., 2.5, 3., 4., 5., 7., 10.}) { char t[40]; std::snprintf(t, 40, "current limit %.1f A", limit); go(t, [&](Setup& s) { mid_limit(&s.c, limit); s.c.volt_held = (.2 * limit + .6) * 2 / VREF * 32768; }); }
}
