// src/motorid/leg_id on the simulated hoverboard motor and gen 1 board: gaps put on purpose between the legs, and what the
// board finds. ./legs [boards] [first]: also boards at random. Sensor gains and zeros are applied here, to the readings; dead times and shifts of a leg are those of the model.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <vector>
#include "plant.h"
#include "../../src/motorid/leg_id.h"
struct Gaps { double g[3] = {1, 1, 1}, z[3] = {0, 0, 0}, dt[3] = {0, 0, 0}, ds[3] = {0, 0, 0}; unsigned sensed = 3; double noise = 0.063, tc = 0.177, amps = 3, th = 1; int seed = 1; bool circuit = false; };
static PlantParams board(const Gaps& g) {
  PlantParams p;
  p.vbus = 26; p.fpwm = 16000; p.td = 0.625e-6; p.tsw = 0.2e-6; p.coss = 3e-9; p.vf = 0.8; p.rds = 0.008;
  p.R = 0.19; p.Ld = 0.358e-3; p.Lq = 0.430e-3; p.ed = 0.162; p.eq = 0.317; p.fe = 2170; p.feq = 880;
  p.kv = 17.17; p.pp = 15; p.J = 0.0057; p.tc = g.tc; p.B = 0.00289; p.cog = 0.004; p.ncog = 1;
  p.noise = g.noise; p.adc3 = true; p.seed = 1000 + g.seed;
  if (g.circuit) { p.R = 0.172; p.tsw = 0.34e-6; p.tasym = 0.305e-6; p.coss = 2.8e-9; p.qboot = 0.09e-6; p.vf = 0.33; }   // second F103 power stage
  p.dta = g.dt[0]; p.dtb = g.dt[1]; p.dtc = g.dt[2]; p.dsa = g.ds[0]; p.dsb = g.ds[1]; p.dsc = g.ds[2];
  return p;
}
static int measure(const Gaps& g, leg_result& r, double& peak) {
  PlantParams p = board(g); Plant plant(p); plant.th = g.th; const double ts = 1 / p.fpwm, lsb = 0.030; int open = -1, st;
  leg_config c; c.kp = 2.0106 / p.vbus * 64 * 4096; c.ki = .0487 / p.vbus * 64 * 4096; c.level = g.amps * 512; c.trip = 8 * 512; c.sensed = g.sensed;
  plant.setEnabled(true); plant.setDuty(.5, .5, .5); leg_start(&c); peak = 0;
  for (;;) {
    plant.advance(ts); const double x[3] = {plant.adc_a, plant.adc_b, plant.adc_c}; int32_t i[3], d[3];
    for (int k = 0; k < 3; k++) i[k] = g.sensed >> k & 1 ? std::lround(lsb * std::lround((x[k] * g.g[k] + g.z[k]) / lsb) * 512) : 0;
    st = leg_period(i, d, &open); if (st != LEG_BUSY) break;
    plant.setPhaseEnable(7 & ~(1 << open)); plant.setDuty(d[0] / 32768., d[1] / 32768., d[2] / 32768.);
    double ph[3]; plant.phaseCurrents(ph[0], ph[1], ph[2]); for (double y : ph) peak = std::max(peak, std::fabs(y));
  }
  return st == LEG_DONE ? leg_finish(p.vbus, ts, &r) : st;
}
static int bad = 0;
static void errors(const Gaps& g, const leg_result& r, double e[4]) {   // gain [%], dead time between legs, shift [us], resistance [%]
  double m = 0, n = 0, md = 0, ms = 0, mr = 0; for (int k = 0; k < 3; k++) { if (g.sensed >> k & 1) { m += g.g[k]; n++; } md += (g.dt[k] - r.dead[k]) / 3; ms += g.ds[k] / 3; mr += r.r[k] / 3; }
  for (int k = 0; k < 4; k++) e[k] = 0;
  for (int k = 0; k < 3; k++) {
    if (g.sensed >> k & 1) e[0] = std::max(e[0], 100 * std::fabs(r.gain[k] / (g.g[k] * n / m) - 1));
    e[1] = std::max(e[1], 1e6 * std::fabs(r.dead[k] - g.dt[k] + md)); e[2] = std::max(e[2], 1e6 * std::fabs(r.shift[k] - (g.ds[k] - ms)));
    e[3] = std::max(e[3], 100 * std::fabs(r.r[k] / mr - 1));
  }
}
static void run(const char* name, const Gaps& g, bool check = true) {
  leg_result r; double peak, e[4]; const int st = measure(g, r, peak); if (st != LEG_DONE) { std::printf("%-28s stopped: %d\n", name, st); bad += check; return; }
  errors(g, r, e);
  std::printf("%-28s gain %.4f %.4f %.4f (error %.2f %%)  R %.3f %.3f %.3f  loss %.2f %.2f %.2f us (error %.3f)  shift %+.2f %+.2f %+.2f (error %.3f)  scatter %.2f  checks %+.3f us %+.2f %%  peak %.1f A\n", name, r.gain[0], r.gain[1], r.gain[2], e[0],
    r.r[0], r.r[1], r.r[2], r.dead[0] * 1e6, r.dead[1] * 1e6, r.dead[2] * 1e6, e[1], r.shift[0] * 1e6, r.shift[1] * 1e6, r.shift[2] * 1e6, e[2], r.scatter * 1e6, r.closure[0] * 1e6, r.closure[1] * 100, peak);
  if (check && (e[0] > .5 || e[1] > .1 || e[2] > .1 || e[3] > 5 || peak > 6)) { bad++; std::printf("  out of limits\n"); }
}
int main(int argc, char** argv) {
  Gaps g; run("equal legs", g);
  g.g[0] = 1.04; run("A reads 4 % more", g); g.g[0] = 1.3; g.g[1] = .9; run("A 1.3, B 0.9", g);
  g = Gaps(); g.dt[1] = .3e-6; run("leg B +0.3 us", g); g = Gaps(); g.dt[2] = .3e-6; run("leg C +0.3 us", g);
  g = Gaps(); g.ds[1] = .2e-6; run("leg B shifted 0.2 us", g);
  g = Gaps(); g.z[0] = .06; g.z[1] = -.04; run("zeros +60 / -40 mA", g);
  g = Gaps(); g.g[0] = 1.1; g.dt[0] = .2e-6; g.dt[2] = -.1e-6; g.ds[1] = .15e-6; g.z[0] = .03; run("all together", g);
  g.sensed = 7; g.g[2] = .93; run("same, three sensors", g); g.circuit = true; run("same, circuit board", g); g.circuit = false;
  g = Gaps(); g.tc = .02; run("almost no friction", g, false); g = Gaps(); g.amps = 1.5; run("1.5 A", g, false);
  const int N = argc > 1 ? atoi(argv[1]) : 0, first = argc > 2 ? atoi(argv[2]) : 0; double e[4]; std::vector<double> all[4]; srand48(5 + first);
  for (int s = first; s < first + N; s++) {                                         // boards at random: gains +-15 %, dead times +-0.3 us, shifts +-0.15 us, zeros +-40 mA
    g = Gaps(); g.seed = s; g.sensed = s & 1 ? 7 : 3; g.th = 6.28 * drand48(); g.circuit = s & 2;
    for (int k = 0; k < 3; k++) { g.g[k] = 1 + .3 * (drand48() - .5); g.dt[k] = .6e-6 * (drand48() - .5); g.ds[k] = .3e-6 * (drand48() - .5); g.z[k] = .08 * (drand48() - .5); }
    leg_result r; double peak; if (measure(g, r, peak) != LEG_DONE) { std::printf("board %d stopped\n", s); bad++; continue; }
    errors(g, r, e); for (int k = 0; k < 4; k++) all[k].push_back(e[k]);
  }
  if (N) { const char* n[4] = {"gain %", "loss us", "shift us", "resistance %"}; for (int k = 0; k < 4; k++) { std::sort(all[k].begin(), all[k].end()); size_t m = all[k].size(); std::printf("%d boards, %s: worst phase, median %.3f, 90 %% below %.3f, max %.3f\n", (int)m, n[k], all[k][m / 2], all[k][m * 9 / 10], all[k][m - 1]); } }
  std::printf(bad ? "%d case(s) out of limits\n" : "all in limits\n", bad); return bad;
}
