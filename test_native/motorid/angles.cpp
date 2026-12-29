// src/motorid/angle_id: the board measures the error of its angle sensor (Candas1/simplefoc-work#139), then the free wheel test of motor_id with
// Halls made from that sensor. Motor model of this file: dq, dry friction with stiction, bump once per turn, cogging, dead time, noise.
// ./angles         named cases, 8 runs each;   ./angles random   200 random motors, sensors and errors
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <vector>
#include "../../src/motorid/angle_id.h"
#include "../../src/motorid/motor_id.h"
static const double TS = 62.5e-6, D = 180 / M_PI; static uint32_t seed; static double u01() { seed = seed * 1664525u + 1013904223u; return (seed >> 4) / 268435456.; }
static double gauss() { double x = -6; for (int n = 0; n < 12; n++) x += u01(); return x; }
struct Case {
  int pp = 7; double r = .031, l = 25e-6, flux = .00268, j = 8.2e-5, tc = .0162, b = 2e-5, bump = .002, bump2 = 0, cog = .014; int cogs = 14;   // 5065 on the Phoque2, 23/12
  double v = 12, amps = 3, noise = .03, lsb = .02, dead = .3e-6, gainb = 1, zero = .02;
  double e[4] = {1, .4, 0, .1}, p[4] = {.7, 2, 0, 1}, start = 1; int bits = 14, dir = 1, every = 1; int dead_sensor = -1; double jitter = .03, late = 0; int turn = 0, give = 1; bool wrong = false; int order[ANGLE_WAVES] = {0};
};
struct Motor {
  Case c; double id = 0, iq = 0, th = 0, w = 0, ph = 0, ia[3] = {0, 0, 0}; double hist[64] = {0}; long n = 0; uint32_t held = 0;
  double flawed(double x) const { double y = x; for (int h = 0; h < 4; h++) y += c.e[h] / D * std::cos((h + 1) * x + c.p[h]); return y; }
  void step(const double d[3]) {
    const int N = 5; const double h = TS / N; const double m = (d[0] + d[1] + d[2]) / 3;
    for (int k = 0; k < N; k++) {
      double e = c.pp * th, v[3]; for (int p = 0; p < 3; p++) { ia[p] = id * std::cos(e - p * 2 * M_PI / 3) - iq * std::sin(e - p * 2 * M_PI / 3); v[p] = c.v * (d[p] - m - c.dead / TS * std::tanh(ia[p] / .1)); }
      const double al = (2 * v[0] - v[1] - v[2]) / 3, be = (v[1] - v[2]) / std::sqrt(3.), vd = al * std::cos(e) + be * std::sin(e), vq = be * std::cos(e) - al * std::sin(e), we = c.pp * w;
      const double nd = id + h / c.l * (vd - c.r * id + we * c.l * iq), nq = iq + h / c.l * (vq - c.r * iq - we * (c.l * id + c.flux)); id = nd; iq = nq;
      const double net = 1.5 * c.pp * c.flux * iq + c.bump * std::sin(th + ph) + c.bump2 * std::sin(2 * th - ph) + c.cog * std::sin(c.cogs * th + 2 * ph) - c.b * w;
      if (w == 0 && std::fabs(net) <= c.tc) {} else { double s = w != 0 ? (w > 0 ? 1 : -1) : net > 0 ? 1 : -1, nw = w + h / c.j * (net - c.tc * s); w = nw * w < 0 ? 0 : nw; }
      th += w * h;
    }
    hist[++n & 63] = th;
  }
  uint32_t sensor() {
    if (n % c.every == 0) { double x = hist[(n - std::lround(c.late / TS)) & 63], y = c.start + c.dir * flawed(x) + c.jitter / D * gauss(), q = std::ldexp(1, c.bits); held = (uint32_t)(int64_t)(std::floor(y / (2 * M_PI) * q) * (65536 / q)) & 0xffff; }
    return held;
  }
  void read(int32_t i[3]) { double e = c.pp * th; for (int p = 0; p < 2; p++) { double x = (id * std::cos(e - p * 2 * M_PI / 3) - iq * std::sin(e - p * 2 * M_PI / 3)) * (p ? c.gainb : 1) + (p ? -c.zero : c.zero) + c.noise * gauss(); i[p] = p == c.dead_sensor ? 0 : std::lround(c.lsb * std::lround(x / c.lsb) * 512); } i[2] = -i[0] - i[1]; }
};
struct Out { double cogfound = 0, cogwrong = 0; int st; double time, peak, peak1, before, after, zero, fric; int pp, dir; int st2; double kv[2], j[2], dry[2], visc[2]; };
static Out once(const Case& c, int q, bool free) {
  seed = 11 + q * 7777; Motor m; m.c = c; m.th = 6.28 * u01(); m.ph = 6.28 * u01(); for (int h = 0; h < 4; h++) m.c.p[h] += 6.28 * u01(); m.c.start = 6.28 * u01(); for (double& x : m.hist) x = m.th;
  const double wc = 4000, unit = 64 * 4096 / c.v; Out o = {};
  angle_config a = {}; a.kp = c.l * wc * unit; a.ki = std::max(1., c.r * wc * TS * unit); a.level = c.amps * 512; a.trip = c.amps * 512 / .6; a.volt_max = 2 * (c.r * c.amps + 1.33 * c.v * c.dead / TS + .05) / c.v * 32768; a.turn = c.turn; a.volt_speed = 1.5 * c.flux * c.pp * 2 * M_PI / ((c.turn ? c.turn : 8192) * TS) / c.v * 32768; a.pole_pairs = c.wrong ? c.pp + 1 : c.give ? c.pp : 0;
  for (int h = 0; h < ANGLE_WAVES; h++) a.order[h] = c.order[h];
  double now[3] = {.5, .5, .5}; long n = 0; angle_start(&a); auto each = [&](int32_t* d) { m.step(now); for (int k = 0; k < 3; k++) { now[k] = d[k] / 32768.; o.peak = std::max(o.peak, std::fabs(m.ia[k])); } };
  for (;; n++) { int32_t i[3], d[3]; m.read(i); o.st = angle_period(i, m.sensor(), d); if (o.st != ANGLE_BUSY) break; each(d); }
  o.time = n * TS; if (std::getenv("WHY") && o.st > 1) std::printf("[code %d at %.2f s, w %.0f] ", o.st, o.time, m.w); o.peak1 = o.peak; angle_result r = {}; if (o.st == ANGLE_DONE) o.st = angle_finish(&r); if (o.st != ANGLE_DONE) return o;
  o.pp = r.pole_pairs; o.dir = r.direction; o.fric = r.friction; const double full = 1.5 * c.pp * c.flux * c.amps; double mean = 0, plain = 0;
  for (int h = 0; h < ANGLE_WAVES; h++) if (r.order[h] == c.cogs) { const double a1 = r.bump[h] * full, x = a1 * std::cos(r.bump_at[h]) - c.cog * std::cos(M_PI / 2 - 2 * m.ph), y = a1 * std::sin(r.bump_at[h]) - c.cog * std::sin(M_PI / 2 - 2 * m.ph); o.cogfound = a1; o.cogwrong = std::hypot(x, y); } std::vector<double> x[2];
  for (int k = 0; k < 720; k++) {                                     // the sensor without noise nor steps, all around
    const double th = k * M_PI / 360; const uint32_t raw = (uint32_t)(int64_t)std::lround((m.c.start + c.dir * m.flawed(th)) / (2 * M_PI) * 65536) & 0xffff;
    const double e = std::remainder(angle_true(&r, raw) / 65536. * 2 * M_PI - th, 2 * M_PI / c.pp), f = m.flawed(th) - th; x[0].push_back(f); x[1].push_back(e); plain += f / 720; mean += e / 720;
  }
  for (double f : x[0]) o.before = std::max(o.before, std::fabs(f - plain) * D); for (double e : x[1]) o.after = std::max(o.after, std::fabs(e - mean) * D);
  o.zero = mean * D * c.pp;
  if (free) for (int fix = 0; fix < 2; fix++) {
    angle_result u = r; if (!fix) for (int h = 0; h < 4; h++) u.c[h] = u.s[h] = 0;
    static const int32_t lower[8] = {-1, 10923, 32768, 21845, 54613, 0, 43691, -1}; mid_config g = {}; g.kp = a.kp; g.ki = a.ki; g.level = a.level; g.trip = a.trip * 2; g.late = 32768; g.noise = 1.5 * (c.noise * c.noise + c.lsb * c.lsb / 12) * 262144; g.pole_pairs = c.pp; g.vbus = c.v; for (int k = 0; k < 8; k++) g.hall_lower[k] = lower[k];
    g.known.r = c.r; g.known.lq = g.known.ld = c.l; g.known.dead = c.dead; mid_start(&g);
    for (;;) { int32_t i[3], d[3]; m.read(i); o.st2 = mid_period(i, angle_halls(&u, m.sensor()), d); mid_poll(); if (o.st2 != MID_BUSY) break; each(d); }
    mid_result z = {}; if (o.st2 == MID_DONE) o.st2 = mid_finish(TS, &z); o.kv[fix] = z.flux / c.flux * 100 - 100; o.j[fix] = z.inertia / c.j * 100 - 100; o.dry[fix] = z.dry / c.tc * 100 - 100; o.visc[fix] = z.viscous / c.b * 100 - 100;
  }
  return o;
}
int main(int argc, char** argv) {
  if (argc > 1 && !std::strcmp(argv[1], "random")) {
    std::vector<double> be, af, ze, ti; int bad = 0, wrong = 0, again = 0; double over = 0;
    for (int q = 0; q < 200; q++) {
      seed = 99 + q * 31337; for (int k = 0; k < 20; k++) u01(); auto lg = [](double a, double b) { return a * std::pow(b / a, u01()); }; Case c; static const int pps[6] = {4, 7, 7, 11, 14, 20};
      c.pp = pps[(int)(u01() * 6)]; c.v = 12 + 12 * u01(); c.r = lg(.03, 6); c.l = c.r * lg(3e-4, 1e-3); c.amps = std::min(3 + 2 * u01(), c.v * .15 / c.r); const double kt = lg(.01, .1), full = kt * c.amps; c.flux = kt / 1.5 / c.pp;
      c.j = full / lg(300, 3000); c.tc = full * lg(.03, .25); c.b = full * lg(1e-5, 3e-4); c.bump = full * .08 * u01(); c.bump2 = full * .04 * u01(); c.cogs = 2 * c.pp * (1 + (int)(3 * u01())); c.cog = full * .12 * u01(); c.noise = c.amps * .01; c.lsb = c.amps * .005; c.zero = c.amps * .005 * gauss(); c.gainb = 1 + .02 * gauss();
      c.e[0] = 3 * u01(); c.e[1] = 1 * u01(); c.e[2] = .2 * u01(); c.e[3] = .3 * u01(); c.bits = 12 + 2 * (u01() > .5); c.dir = u01() > .5 ? 1 : -1; c.every = u01() > .5 ? 1 : 8; c.late = u01() * 3e-4; c.give = u01() > .5;
      if (argc > 2 && argv[2][0] == 't') c.turn = angle_turn(TS, c.amps, c.pp, c.flux * std::pow(2, u01() - .5), c.j * std::pow(2, u01() - .5)); Out o = once(c, q, false); if (o.st == ANGLE_FAILED && !c.wrong) { c.turn = 2 * (c.turn ? c.turn : 8192); again++; o = once(c, q, false); } if (o.st != ANGLE_DONE) { bad++; std::printf("refused %d: code %d at %.2f of %.2f s, pp %d friction %.2f\n", q, o.st, o.time, (c.turn ? c.turn : 8192) * TS, c.pp, c.tc / full); continue; }
      if (o.pp != c.pp || o.dir != c.dir) wrong++;
      if (argc > 3) std::printf("case %d left %.3f fric %.2f/%.2f cog %.3f x%d amps/s2 %.0f w0 %.0f\n", q, o.after, o.fric, c.tc / full, c.cog / full, c.cogs / c.pp, full / c.j, std::sqrt(c.pp * full / c.j));
      over = std::max(over, o.peak1 / c.amps); be.push_back(o.before); af.push_back(o.after); ze.push_back(std::fabs(o.zero)); ti.push_back(o.time);
    }
    for (auto* v : {&be, &af, &ze, &ti}) std::sort(v->begin(), v->end()); auto line = [](const char* s, const std::vector<double>& v) { std::printf("%-52s median %.3f, 90 %% under %.3f, max %.3f\n", s, v[v.size() / 2], v[v.size() * 9 / 10], v.back()); };
    line("largest error of the sensor [mech deg]", be); line("left after correction [mech deg]", af); line("electrical zero, error [elec deg]", ze); line("time [s]", ti); std::printf("measured %zu, refused %d, second try at half the speed %d, wrong pole pairs or direction %d, peak at most %.2f x the test current\n", af.size(), bad, again, wrong, over); return 0;
  }
  if (ANGLE_WAVES == 8) {                                             // built with -DANGLE_WAVES=8: ./cogging
    std::printf("cogging torque of the 5065 (%d waves per turn), 8 runs: true, found, error of the wave [mN.m], time\n", 14);
    for (double cog : {.014, .003}) for (double amps : {3., 5.}) for (int turn : {8192, 32768, 65536, 131072}) for (int bad : {0, 1}) {
      Case c; c.cog = cog; c.amps = amps; c.turn = turn; if (bad) c.gainb = 1.03; const int o8[8] = {1, 2, 3, 4, 14, 28, 42, 84}; for (int h = 0; h < 8; h++) c.order[h] = o8[h];
      double f = 0, w = 0, t = 0, left = 0; int ok = 0; for (int q = 0; q < 8; q++) { Out o = once(c, q, false); if (o.st != ANGLE_DONE) continue; ok++; f += o.cogfound; w += o.cogwrong * o.cogwrong; t = o.time; left = std::max(left, o.after); }
      std::printf("%4.0f A, turn %5.2f s%s: %5.1f %5.1f %5.2f, %5.1f s, sensor left %.3f deg (%d/8)\n", amps, turn * TS, bad ? ", B reads +3 pct " : "                  ", cog * 1e3, ok ? f / ok * 1e3 : 0, ok ? std::sqrt(w / ok) * 1e3 : 0, t, left, ok); }
    return 0;
  }
  std::printf("%-44s %5s %6s %7s %7s %6s %5s %4s | free wheel test, sensor as is -> corrected, error %%\n%-44s %5s %6s %7s %7s %6s %5s\n", "", "time", "peak", "error", "left", "zero", "frict", "pp", "", "s", "A", "deg", "deg", "el deg", "");
  auto go = [&](const char* name, std::function<void(Case&)> set) {
    Case c; set(c); Out s = {}; int ok = 0, code = 0, ok2 = 0, right = 0; double k2[4][2] = {}; for (int q = 0; q < 8; q++) { Out o = once(c, q, true); s.peak = std::max(s.peak, o.peak1); s.time = std::max(s.time, o.time); if (o.st != ANGLE_DONE) { code = o.st; continue; } ok++; right += o.pp == c.pp && o.dir == c.dir; s.before = std::max(s.before, o.before); s.after = std::max(s.after, o.after); s.zero = std::max(s.zero, std::fabs(o.zero)); s.fric += o.fric; if (o.st2 == MID_DONE) { ok2++; for (int f = 0; f < 2; f++) { k2[0][f] += o.kv[f] * o.kv[f]; k2[1][f] += o.j[f] * o.j[f]; k2[2][f] += o.dry[f] * o.dry[f]; k2[3][f] += o.visc[f] * o.visc[f]; } } }
    std::printf("%-44s %5.2f %6.2f %7.3f %7.3f %6.2f %5.2f %d/%d | ", name, s.time, s.peak, s.before, s.after, s.zero, ok ? s.fric / ok : 0, right, ok); if (ok < 8) std::printf("refused %d (code %d) ", 8 - ok, code);
    static const char* nm[4] = {"KV", "J", "dry", "visc"}; if (ok2) for (int k = 0; k < 4; k++) std::printf(" %s %.1f->%.1f", nm[k], std::sqrt(k2[k][0] / ok2), std::sqrt(k2[k][1] / ok2)); std::printf(" (%d)\n", ok2);
  };
  go("5065, magnetic sensor 1 deg off", [](Case&) {});
  if (argc > 1 && !std::strcmp(argv[1], "why")) {
    auto quiet = [](Case& c) { for (double& e : c.e) e = 0; c.bump = c.cog = 0; };
    go("nothing", quiet); go("bump", [&](Case& c) { quiet(c); c.bump = .002; }); go("cog", [&](Case& c) { quiet(c); c.cog = .014; }); go("cog 84", [&](Case& c) { quiet(c); c.cog = .014; c.cogs = 84; });
    go("sensor", [&](Case& c) { quiet(c); c.e[0] = 1; }); go("sensor 2", [&](Case& c) { quiet(c); c.e[1] = .4; }); go("no zero error", [&](Case& c) { quiet(c); c.zero = 0; }); go("no noise", [&](Case& c) { quiet(c); c.noise = 1e-4; c.jitter = 0; }); go("no dead", [&](Case& c) { quiet(c); c.dead = 1e-9; }); go("no friction", [&](Case& c) { quiet(c); c.tc = 1e-6; }); return 0;
  }
  go("same, perfect sensor", [](Case& c) { for (double& e : c.e) e = 0; });
  go("same, 5 deg off", [](Case& c) { c.e[0] = 5; c.e[1] = 1.5; });
  go("same, pole pairs not given", [](Case& c) { c.give = 0; });
  go("same, sensor the other way", [](Case& c) { c.dir = -1; });
  go("same, turn in 0.25 s", [](Case& c) { c.turn = 4096; });
  go("same, turn in 1 s", [](Case& c) { c.turn = 16384; });
  go("same, turn for this motor", [](Case& c) { c.turn = angle_turn(TS, c.amps, c.pp, c.flux, c.j); });
  go("same, bump x4", [](Case& c) { c.bump *= 4; });
  go("same, no cogging", [](Case& c) { c.cog = 0; });
  go("same, cogging x2", [](Case& c) { c.cog *= 2; });
  go("same, cheap sensor: 12 bits, 1 ms, 0.2 deg noise", [](Case& c) { c.bits = 12; c.every = 16; c.jitter = .2; });
  go("same, sensor late by 0.5 ms", [](Case& c) { c.late = 5e-4; });
  go("same, encoder 4096 steps", [](Case& c) { c.bits = 12; c.jitter = 0; c.e[0] = .3; c.e[1] = .1; c.e[3] = 0; });
  go("same, current sensor B reads 5 % more", [](Case& c) { c.gainb = 1.05; });
  go("same, test current 2 A", [](Case& c) { c.amps = 2; });
  go("same, test current 5 A", [](Case& c) { c.amps = 5; });
  go("same, friction x3", [](Case& c) { c.tc *= 3; });
  go("same, wrong pole pairs given", [](Case& c) { c.wrong = true; });
  go("same, current sensor A dead", [](Case& c) { c.dead_sensor = 0; });
  go("same, current sensor B dead", [](Case& c) { c.dead_sensor = 1; });
  auto gimbal = [](Case& c) { c.r = 5.6; c.l = 2e-3; c.flux = .0045; c.j = 4e-6; c.tc = .0015; c.b = 1e-6; c.bump = .0005; c.cog = .001; c.cogs = 84; c.amps = .3; c.noise = .004; c.lsb = .003; c.zero = .003; };
  go("gimbal motor, 7 pole pairs, 0.3 A", gimbal);
  auto wheel = [](Case& c) { c.pp = 15; c.r = .198; c.l = .4e-3; c.flux = .02141; c.j = .0057; c.tc = .177; c.b = .00289; c.bump = .004; c.cog = .02; c.cogs = 90; c.v = 26; c.noise = .063; c.lsb = .03; c.dead = .87e-6; };
  go("hoverboard wheel with an angle sensor", wheel);
  go("same, turn for this wheel", [&](Case& c) { wheel(c); c.turn = angle_turn(TS, c.amps, c.pp, c.flux, c.j); });
}
