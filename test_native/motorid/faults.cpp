// src/motorid on a motor or a board with a fault (Candas1/simplefoc-work#139): what it returns and what could give the alarm.
// The motor model of Arduino-FOC-sim has three equal phases, so this file has its own: 27 coils (9 in series per phase) in front of
// 30 magnets, each coil with its own flux, own resistance and inductance per phase, open phase, shorted coil (its current brakes the
// wheel). Dead time and noise as the F103 board; no eddy currents, no slow edges. 8 runs per case.
// Alarm: runs of 8 stopped (trip, failed, blind) + alone: hard limits on the checks; against past values: a constant moved by more than
// 10 % (R, L), 2 % (KV), 6 % (inertia), 15 % (dry), 50 % (viscous).
// ./faults [case number]
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include "../../src/motorid/motor_id.h"

struct Fault {
  double r[3] = {.198, .198, .198}, l = .4e-3, flux = .02141, j = .0057, tc = .177, b = .00289, bump = .004, hard = 0;   // hard: tight spot over 1/12 turn [N.m]
  double magnet = 1, gain[3] = {1, 1, 1}, hall[3] = {0, 0, 0}; int open = -1, shorted = 0, dead_sensor = -1, hall_cut = -1, swap = 0, stuck_low = -1; double hall_from = 0, fail_at = 1e9; bool given = false, guard = true;
};
static const double TS = 62.5e-6, V = 26, DEAD = .87e-6;
static uint32_t seed; static double gauss() { double x = -6; for (int n = 0; n < 12; n++) { seed = seed * 1664525u + 1013904223u; x += seed / 4294967296.; } return x; }

struct Wheel {
  Fault f; double i[3] = {0, 0, 0}, ic = 0, th, w = 0, phase; uint32_t noise0 = 0;
  // back-EMF per rad/s (electrical) of phase k, coil by coil: one magnet weaker than the others takes flux from the coils in front of it
  double emf(int k, double thm) const {
    const double e = -std::sin(15 * thm - k * 2 * M_PI / 3); if (f.magnet == 1) return f.flux * e;
    double s = 0; for (int g = 0; g < 3; g++) for (int c = -1; c < 2; c++) {               // three groups of three neighbour coils
      double d = std::remainder(thm - (g * 9 + k * 3 + c) * 2 * M_PI / 27, 2 * M_PI) / (2 * M_PI / 30); s += 1 - (std::fabs(d) < 1 ? (1 - f.magnet) * std::pow(std::cos(d * M_PI / 2), 2) : 0); }
    return f.flux * e * s / 9;
  }
  void step(const double d[3], double t) {
    const int N = 10; const double h = TS / N;
    for (int n = 0; n < N; n++) {
      double e[3], v[3], te = 0, star = 0; int on = 0; const double we = w * 15, left = 1 - f.shorted / 9.;
      for (int k = 0; k < 3; k++) { e[k] = emf(k, th) * (k == 0 ? left : 1); v[k] = V * (k == f.stuck_low && t > f.fail_at ? 0 : (d[k] <= 0 ? 0 : d[k] - DEAD / TS * std::tanh(i[k] / .1))) - (f.r[k] * (k == 0 ? left : 1)) * i[k] - e[k] * we; }
      const int cut = t > f.fail_at || f.fail_at > 1e8 ? f.open : -1;
      for (int k = 0; k < 3; k++) if (k != cut) { star += v[k]; on++; }
      star /= on; for (int k = 0; k < 3; k++) { if (k == cut) i[k] = 0; else i[k] += h / (f.l * (k == 0 ? left : 1)) * (v[k] - star); }
      const double sum = (i[0] + i[1] + i[2]) / on; for (int k = 0; k < 3; k++) if (k != cut) i[k] -= sum;
      for (int k = 0; k < 3; k++) te += 15 * e[k] * i[k];
      if (f.shorted) { const double part = f.shorted / 9., ec = emf(0, th) * part; ic += h / (f.l * part) * (-ec * we - f.r[0] * part * ic); te += 15 * ec * ic; }
      te += f.bump * std::sin(th + phase); double fr = f.tc; if (f.hard > 0 && std::fabs(std::remainder(th - phase, 2 * M_PI)) < M_PI / 12) fr += f.hard;
      const double net = te - f.b * w; if (std::fabs(w) < 1e-3 && std::fabs(net) <= fr) w = 0; else { const double nw = w + h / f.j * (net - fr * (w != 0 ? (w > 0 ? 1 : -1) : (net > 0 ? 1 : -1))); w = nw * w < 0 ? 0 : nw; }
      th += w * h;
    }
  }
  uint32_t halls(double t) {                                          // A on from 0 to 180 degrees...
    uint32_t c = 0; for (int k = 0; k < 3; k++) {                       // each edge has its own error, 1 degree rms
      const double x = 15 * th - k * 2 * M_PI / 3 + f.hall[k] * M_PI / 180; const uint32_t keep = seed; seed = noise0 + (uint32_t)(int)std::lround(x / M_PI) * 7919u + k * 104729u; gauss();
      const double e = gauss() * M_PI / 180; seed = keep; if (std::sin(x + e) > 0) c |= 1 << k; }
    if (f.swap) c = (c & 1) << 1 | (c >> 1 & 1) | (c & 4);
    if (f.hall_cut >= 0 && t >= f.hall_from) c &= ~(1u << f.hall_cut);
    return c;
  }
};
enum { NV = 14 };
struct Out { int st; double time, peak, v[NV]; };
static Out once(const Fault& f, int q) {
  seed = 1 + q * 77; Wheel w; w.f = f; w.th = (.4 + q * .61) / 15; w.phase = q * 1.3; w.noise0 = q * 1000003u;
  static const int32_t lower[8] = {-1, 10923, 32768, 21845, 54613, 0, 43691, -1};
  mid_config c = {}; c.kp = 2.0106 / 26 * 64 * 4096; c.ki = .0487 / 26 * 64 * 4096; c.level = 1536; c.trip = 4096; c.late = 32768; c.noise = 1.5 * (.063 * .063 + 7.5e-5) * 262144; c.pole_pairs = 15; c.vbus = 26; c.volt_held = f.guard ? 2.5 / 26 * 32768 : 0;
  for (int k = 0; k < 8; k++) c.hall_lower[k] = lower[k];
  if (f.given) { c.known.r = .198; c.known.lq = c.known.ld = .4e-3; c.known.dead = DEAD; }
  mid_start(&c); double now[3] = {.5, .5, .5}, peak = 0; int st; long n = 0;
  for (;; n++) {
    int32_t i[3], d[3]; for (int k = 0; k < 3; k++) { const double x = (k == f.dead_sensor ? 0 : f.gain[k] * w.i[k]) + .063 * gauss(); i[k] = std::lround(.03 * std::lround(x / .03) * 512); }
    i[2] = -i[0] - i[1];                                             // two sensors, as the F103
    const uint32_t h = w.halls(n * TS); st = mid_period(i, h, d); mid_poll(); if (st != MID_BUSY) break;
    w.step(now, n * TS); for (int k = 0; k < 3; k++) { now[k] = d[k] / 32768.; peak = std::fmax(peak, std::fabs(w.i[k])); }
  }
  mid_result r = {}; if (st == MID_DONE) st = mid_finish(TS, &r);
  auto spread = [](const float* x) { return *std::max_element(x, x + 3) - *std::min_element(x, x + 3); };
  Out o = {st, n * TS, peak, {r.r, r.lq * 1e3, r.ld * 1e3, 60 / (2 * M_PI) / std::sqrt(3) / 15 / r.flux, r.inertia * 1e3, r.dry, r.viscous * 1e3, r.bump * 1e3, r.left * 1e3, r.uneven, spread(r.phase) * 1e6, spread(r.hall), r.r_turning, r.used}};
  return o;
}
int main(int argc, char** argv) {
  const int only = argc > 1 ? std::atoi(argv[1]) : -1; int n = 0;
  auto go = [&](const char* name, std::function<void(Fault&)> set) {
    const int me = n++; if (only >= 0 && only != me) return; Fault f; set(f); double m[NV] = {0}, peak = 0, t[8]; int self = 0, past = 0, ok = 0, trip = 0, fail = 0, blind = 0;
    for (int q = 0; q < 8; q++) { Out o = once(f, q); peak = std::fmax(peak, o.peak); t[q] = o.time; if (o.st == MID_DONE) { ok++;
        const double* v = o.v; self += v[13] < .2 || v[9] > 3 || v[11] > 3 || v[10] > .35;                                // checks that need no reference
        static const double good[7] = {.198, .4, .4, 17.17, 5.7, .177, 2.89}, by[7] = {.1, .1, .1, .02, .06, .15, .5}; bool off = false;
        for (int k = 0; k < 7; k++) if (std::fabs(v[k] / good[k] - 1) > by[k]) off = true;
        past += off;                                                                                                      // against the values of the same wheel when it was good
         for (int k = 0; k < NV; k++) m[k] += o.v[k]; } else if (o.st == MID_TRIP) trip++; else if (o.st == MID_BLIND) blind++; else fail++; }
    std::printf("%-30s ", name); if (ok) { for (int k = 0; k < NV; k++) std::printf(k == 0 ? "%6.3f" : k == 5 ? " %6.3f" : " %6.2f", m[k] / ok); } else std::printf("%-97s", "  nothing returned");
    std::printf(" | done %d trip %d failed %d blind %d, %.2f s, peak %.1f A | alarm: alone %d, against past values %d\n", ok, trip, fail, blind, t[0], peak, self, past);
  };
  if (only <= 0) std::printf("%-30s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s\n%-30s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s\n", "", "R", "Lq", "Ld", "KV", "J e-3", "dry", "visc", "bump", "left", "uneven", "dead", "Halls", "R turn", "used", "", "ohm", "mH", "mH", "", "kg.m2", "N.m", "mN.m.s", "mN.m", "mV", "deg", "gap us", "gapdeg", "ohm", "");
  go("healthy", [](Fault&) {});
  go("healthy, short test", [](Fault& f) { f.given = true; });
  go("one coil of 27 shorted", [](Fault& f) { f.shorted = 1; });
  go("all magnets 10 % weaker", [](Fault& f) { f.flux *= .9; });
  go("one magnet of 30 lost", [](Fault& f) { f.magnet = 0; });
  go("stiff bearing, friction x2", [](Fault& f) { f.tc *= 2; });
  go("tight spot, 1/12 turn, 0.1 N.m", [](Fault& f) { f.hard = .1; });
  go("bad contact, B +0.1 ohm", [](Fault& f) { f.r[1] += .1; });
  go("bad contact, C +0.1 ohm", [](Fault& f) { f.r[2] += .1; });
  go("bad contact, A +0.1 ohm", [](Fault& f) { f.r[0] += .1; });
  go("phase A open", [](Fault& f) { f.open = 0; });
  go("phase B open", [](Fault& f) { f.open = 1; });
  go("phase C open", [](Fault& f) { f.open = 2; });
  go("phase B opens while turning", [](Fault& f) { f.open = 1; f.fail_at = 2.5; });
  go("leg C stuck low", [](Fault& f) { f.stuck_low = 2; f.fail_at = 0; });
  go("Hall B cut", [](Fault& f) { f.hall_cut = 1; });
  go("Hall B cut while turning", [](Fault& f) { f.hall_cut = 1; f.hall_from = 2.5; });
  go("Halls A and B swapped", [](Fault& f) { f.swap = 1; });
  go("Hall B 10 degrees off", [](Fault& f) { f.hall[1] = 10; });
  go("current sensor A dead", [](Fault& f) { f.dead_sensor = 0; });
  go("current sensor B dead", [](Fault& f) { f.dead_sensor = 1; });
  go("sensor A dead, no voltage check", [](Fault& f) { f.dead_sensor = 0; f.guard = false; });
  go("current sensor A reads 20 % low", [](Fault& f) { f.gain[0] = .8; });
  go("both current sensors 20 % low", [](Fault& f) { f.gain[0] = f.gain[1] = .8; });
}
