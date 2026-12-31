// A simulated gen 1 board measures itself as the real one would, one after the other: leg_id (current gains and loss of
// each leg), then motor_id with the gains just found. Prints what the firmware would store (Candas1/simplefoc-work#139).
//   ./selfcal key=value ...   model keys below; ga gb: true gains of the two sensors; raw=1: motor_id without the gains
//   vbus=<V>; curve=<file>: also the whole loss curve of each leg, 11 currents, both signs (leg_curve below), as lines
//   "I A B C" [A, V] for the DF command of the bench firmware (Candas1/simplefoc-work#139, trial, not in src/motorid)
//   loss=1: src/motorid/leg_loss, the same loss as a formula calculated by the board code (V0..V10: the values of the DG command);
//   pwm=<n>: steps of the timer per duty cycle 0..1 (F103 at 64 MHz: 2000), 0 = no rounding
// Used by test_native/benchfw/compensate_all.py, which then runs the bench firmware on the same board.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>
#include "plant.h"
#include "../../src/motorid/leg_id.h"
#include "../../src/motorid/leg_loss.h"
#include "../../src/motorid/motor_id.h"
// Loss of each leg against its current, wheel still, after leg_id. Commanded voltage of leg x = node voltage + L_x(i_x).
//   one phase open, i through two legs, the six ways: R i of the pair + L_p(i) - L_n(-i): gives all the L but for a part common to the
//     three legs at the same |i|, which these six cannot see
//   i into one leg and i / 2 out of the two others, and the reverse, the six ways: ties the common part at i to that at i / 2
// Unknowns: L_x at the 2 K currents +-3 A / sqrt(2)^k; every measurement is one linear equation; one constant for all is free.
static bool leg_curve(const PlantParams& p, const std::map<std::string, double>& k, const leg_result& l, const char* file) {
  const int K = 11, N = 6 * K; const double lsb = 0.030, ts = 1 / p.fpwm, zero[2] = {k.at("za"), k.at("zb")}, g[2] = {k.at("ga") / l.gain[0], k.at("gb") / l.gain[1]};
  std::vector<std::vector<double>> M; std::vector<double> Y;                       // rows of the least squares
  auto level = [&](int j) { return 3 * std::pow(2, -j / 2.); };
  auto weights = [&](double i, std::vector<double>& row, int x, double f) {      // f x L_x(i) on the knots
    const int s = i < 0; double a = std::fabs(i); auto at = [&](int j) -> double& { return row[x * 2 * K + s * K + j]; };
    if (a >= level(0)) { at(0) += f; return; }
    for (int j = 1; j < K; j++) if (a >= level(j)) { const double w = (a - level(j)) / (level(j - 1) - level(j)); at(j) += f * (1 - w); at(j - 1) += f * w; return; }
    const double w = a / level(K - 1); at(K - 1) += f * (1 + w) / 2; row[x * 2 * K + !s * K + K - 1] += f * (1 - w) / 2;   // between the two smallest: a line
  };
  PlantParams q = p; q.adc3 = true; Plant plant(q); plant.th = k.at("th"); plant.setEnabled(true); plant.setDuty(.5, .5, .5);
  auto read = [&](int c) { return (lsb * std::lround((c ? plant.adc_b : plant.adc_a) * k.at(c ? "gb" : "ga") / lsb) + zero[c]) * g[c] / k.at(c ? "gb" : "ga"); };
  const double kp = 2.0106, ki = .0487;
  for (int way = 0; way < 12; way++) {
    const int a = way < 6 ? way / 2 : (way - 6) / 2, b = way < 6 ? (a + 1) % 3 : -1, open = way < 6 ? 3 - a - b : -1; const double sg = way & 1 ? -1 : 1;
    // unit currents and voltages of the way: +1 / -1 / open, or +1 / -1/2 / -1/2
    double u[3]; for (int x = 0; x < 3; x++) u[x] = x == a ? sg : x == b ? -sg : x == open ? 0 : -sg / 2;
    double integ = 0;
    for (int j = -1; j < K; j++) {
      const int settle = j < 0 ? 8000 : 320, n = j < 0 ? 0 : (int)k.at("avg"); const double I = level(std::max(j, 0)); double sv = 0, si[2] = {0, 0};
      for (int t = 0; t < settle + n; t++) {
        plant.advance(ts); const double r[2] = {read(0), read(1)}; double now = 0, w = 0;   // amplitude seen by the two sensors, least squares
        for (int c = 0; c < 2; c++) { now += r[c] * u[c]; w += u[c] * u[c]; } now /= w; if (j < 0 && t < 6) now = I;   // sensor of a leg just closed
        const double e = I - now; integ += ki * e; const double v = std::min(6., std::max(-6., kp * e + integ));
        plant.setPhaseEnable(open < 0 ? 7 : 7 & ~(1 << open)); plant.setDuty(.5 + v * u[0] / p.vbus, .5 + v * u[1] / p.vbus, .5 + v * u[2] / p.vbus);
        if (t >= settle) { sv += v / n; si[0] += r[0] / n; si[1] += r[1] / n; }
      }
      if (j < 0) continue;
      // equation: projection on u, voltage v sum u^2 = sum u (R i + L(i)), currents as the sensors give them
      double i[3] = {si[0], si[1], 0};
      if (b >= 0) { const double m = (i[0] * u[0] + i[1] * u[1]) / (u[0] * u[0] + u[1] * u[1]); for (int x = 0; x < 3; x++) i[x] = m * u[x]; } else i[2] = -i[0] - i[1];
      std::vector<double> row(N, 0.); double y = 0; for (int x = 0; x < 3; x++) if (u[x] != 0) { y += u[x] * (u[x] * sv - l.r[x] * i[x]); weights(i[x], row, x, u[x]); }
      M.push_back(row); Y.push_back(y);
    }
  }
  if (std::fabs(plant.w) > .1) return false;
  // normal equations, a little weight towards 0 for what no equation sees
  std::vector<std::vector<double>> A(N, std::vector<double>(N + 1, 0.));
  for (size_t m = 0; m < M.size(); m++) for (int r = 0; r < N; r++) if (M[m][r] != 0) { for (int c = 0; c < N; c++) A[r][c] += M[m][r] * M[m][c]; A[r][N] += M[m][r] * Y[m]; }
  for (int r = 0; r < N; r++) A[r][r] += 1e-6;
  for (int c = 0; c < N; c++) { int b = c; for (int r = c; r < N; r++) if (std::fabs(A[r][c]) > std::fabs(A[b][c])) b = r; std::swap(A[b], A[c]);
    for (int r = 0; r < N; r++) if (r != c) { const double f = A[r][c] / A[c][c]; if (f != 0) for (int z = c; z <= N; z++) A[r][z] -= f * A[c][z]; } }
  auto L = [&](int x, int s, int j) { const int r = x * 2 * K + s * K + j; return A[r][N] / A[r][r]; };
  FILE* f = fopen(file, "w"); if (!f) return false;
  for (int j = 0; j < K; j++) std::fprintf(f, "%.5f %.5f %.5f %.5f\n", -level(j), L(0, 1, j), L(1, 1, j), L(2, 1, j));
  for (int j = K - 1; j >= 0; j--) std::fprintf(f, "%.5f %.5f %.5f %.5f\n", level(j), L(0, 0, j), L(1, 0, j), L(2, 0, j));
  fclose(f); return true;
}
int main(int argc, char** argv) {
  std::map<std::string, double> k = {{"R", .172}, {"tsw", .34e-6}, {"tasym", .305e-6}, {"coss", 2.8e-9}, {"qboot", .09e-6}, {"vf", .33}, {"h5", .0055}, {"h7", -.0014},   // circuit=1
    {"dta", 0}, {"dtb", 0}, {"dtc", 0}, {"dsa", 0}, {"dsb", 0}, {"dsc", 0}, {"hoff", -1.1}, {"hea", .5}, {"heb", -.4}, {"hec", -.4}, {"hda", .3}, {"hdb", .25}, {"hdc", .05},
    {"ga", 1}, {"gb", 1}, {"noise", .063}, {"seed", 1}, {"th", 1}, {"raw", 0}, {"kv", 17.17}, {"vbus", 26}, {"avg", 1600}, {"loss", 0}, {"pwm", 2000}, {"za", 0}, {"zb", 0}};
  const char* curve = nullptr;
  for (int a = 1; a < argc; a++) { std::string s = argv[a]; auto e = s.find('='); if (s.rfind("curve=", 0) == 0) { curve = argv[a] + 6; continue; } if (e == s.npos || !k.count(s.substr(0, e))) { std::fprintf(stderr, "unknown %s\n", argv[a]); return 2; } k[s.substr(0, e)] = atof(s.c_str() + e + 1); }
  PlantParams p; p.vbus = k["vbus"]; p.fpwm = 16000; p.td = 0.625e-6; p.rds = 0.008; p.Ld = 0.358e-3; p.Lq = 0.430e-3;   // inductances as the bench firmware's model: no eddy currents
  p.pp = 15; p.J = 0.0057; p.tc = 0.177; p.B = 0.00289; p.cog = 0.004; p.ncog = 1; p.hjit = 1; p.offa = p.offb = 0;
  p.R = k["R"]; p.tsw = k["tsw"]; p.tasym = k["tasym"]; p.coss = k["coss"]; p.qboot = k["qboot"]; p.vf = k["vf"]; p.h5 = k["h5"]; p.h7 = k["h7"]; p.kv = k["kv"];
  p.dta = k["dta"]; p.dtb = k["dtb"]; p.dtc = k["dtc"]; p.dsa = k["dsa"]; p.dsb = k["dsb"]; p.dsc = k["dsc"];
  p.hoff = k["hoff"]; p.hea = k["hea"]; p.heb = k["heb"]; p.hec = k["hec"]; p.hda = k["hda"]; p.hdb = k["hdb"]; p.hdc = k["hdc"]; p.noise = k["noise"]; p.seed = (uint32_t)k["seed"];
  const double ts = 1 / p.fpwm, lsb = 0.030, g[2] = {k["ga"], k["gb"]}; const int32_t kp = 2.0106 / p.vbus * 64 * 4096, ki = .0487 / p.vbus * 64 * 4096;
  auto read = [&](double x, int c) { return lsb * std::lround(x * g[c] / lsb); };   // 12 bit reading of the sensor, gain error included
  leg_result l = {}; int st;
  { PlantParams q = p; q.adc3 = true; Plant plant(q); plant.th = k["th"]; leg_config c = {kp, ki, 3 * 512, 8 * 512, 3}; int open = -1;
    plant.setEnabled(true); plant.setDuty(.5, .5, .5); leg_start(&c);
    for (;;) {
      plant.advance(ts); int32_t i[3] = {(int32_t)std::lround(read(plant.adc_a, 0) * 512), (int32_t)std::lround(read(plant.adc_b, 1) * 512), 0}, d[3];
      st = leg_period(i, d, &open); if (st != LEG_BUSY) break;
      plant.setPhaseEnable(7 & ~(1 << open)); plant.setDuty(d[0] / 32768., d[1] / 32768., d[2] / 32768.);
    }
    if (st != LEG_DONE || leg_finish(p.vbus, ts, &l) != LEG_DONE) { std::printf("failed=1\n"); return 1; } }
  const double f[2] = {k["raw"] ? 1 : l.gain[0], k["raw"] ? 1 : l.gain[1]};
  mid_result r = {};
  { Plant plant(p); plant.th = k["th"]; plant.setEnabled(true); plant.setDuty(.5, .5, .5); double sq = 0, z[2] = {0, 0}; const int rest = 3200;
    for (int n = 0; n < rest; n++) { plant.advance(ts); double a = read(plant.adc_a, 0) / f[0], b = read(plant.adc_b, 1) / f[1]; z[0] += a / rest; z[1] += b / rest; sq += (a * a + b * b) / rest / 2; }
    mid_config c = {}; c.pole_pairs = p.pp; c.vbus = p.vbus; c.kp = kp; c.ki = ki; c.level = 3 * 512; c.trip = 8 * 512; c.late = 32768; c.noise = 2 * (sq - (z[0] * z[0] + z[1] * z[1]) / 2) * 262144;
    for (int h = 0; h < 8; h++) c.hall_lower[h] = -1;
    for (int n = 0; n < 6; n++) { auto on = [&](double s) { return std::fmod(60 + 60 * n - s + 720, 360) < 180; }; c.hall_lower[(on(30) ? 1 : 0) | (on(270) ? 2 : 0) | (on(150) ? 4 : 0)] = (30 + 60 * n) * 65536 / 360; }
    mid_start(&c);
    for (;;) {
      const int m = plant.hallCode(); plant.advance(ts); const uint32_t h = (m & 4 ? 1 : 0) | (m & 2 ? 2 : 0) | (m & 1 ? 4 : 0);
      int32_t i[3] = {(int32_t)std::lround((read(plant.adc_a, 0) / f[0] - z[0]) * 512), (int32_t)std::lround((read(plant.adc_b, 1) / f[1] - z[1]) * 512), 0}, d[3]; i[2] = -i[0] - i[1];
      st = mid_period(i, h, d); mid_poll(); if (st != MID_BUSY) break;
      plant.setDuty(d[0] / 32768., d[1] / 32768., d[2] / 32768.);
    }
    if (st != MID_DONE || mid_finish(ts, &r) != MID_DONE) { std::printf("failed=2\n"); return 1; } }
  const double psi = 60 / (2 * M_PI) / std::sqrt(3) / p.pp, u = r.dead * p.vbus / ts;
  std::printf("failed=0 ga=%.5f gb=%.5f U=%.5f a=%.5f R=%.5f Lq=%.6g Ld=%.6g KV=%.4f", l.gain[0], l.gain[1], u, r.q / (2 * u), r.r, r.lq, r.ld, psi / r.flux);   // loss along phase A: 4/3 U - 2 U a / i
  const double m = (l.dead[0] + l.dead[1] + l.dead[2]) / 3;
  for (int x = 0; x < 3; x++) std::printf(" L%c=%.5f S%c=%.5f h%c=%.3f p%c=%.5f", "abc"[x], (l.dead[x] - m) * p.vbus / ts, "abc"[x], l.shift[x] * p.vbus / ts, "abc"[x], r.hall[x], "abc"[x], r.phase[x] * p.vbus / ts);
  if (k["loss"]) {
    PlantParams q = p; q.adc3 = true; Plant plant(q); plant.th = k["th"]; loss_config c = {kp, ki, 3 * 512, 8 * 512, 3, {l.r[0], l.r[1], l.r[2]}}; int open; loss_result o;
    plant.setEnabled(true); plant.setDuty(.5, .5, .5); loss_start(&c); double top = 0; long n = 0;
    auto step = [&](int32_t d) { return k["pwm"] > 0 ? std::round(d / 32768. * k["pwm"]) / k["pwm"] : d / 32768.; };
    for (;; n++) {
      plant.advance(ts); int32_t i[3] = {(int32_t)std::lround(read(plant.adc_a, 0) / l.gain[0] * 512), (int32_t)std::lround(read(plant.adc_b, 1) / l.gain[1] * 512), 0}, d[3];
      st = loss_period(i, d, &open); if (st != LOSS_BUSY) break;
      plant.setPhaseEnable(open < 0 ? 7 : 7 & ~(1 << open)); plant.setDuty(step(d[0]), step(d[1]), step(d[2]));
      double a, b, z; plant.phaseCurrents(a, b, z); top = std::max({top, std::fabs(a), std::fabs(b), std::fabs(z)});
    }
    if (st != LOSS_DONE || loss_finish(p.vbus, &o) != LOSS_DONE) { std::printf(" failed=3\n"); return 1; }
    std::printf(" V0=%.5f V1=%.5f", o.half[0], o.half[1]); for (int x = 0; x < 3; x++) std::printf(" V%d=%.5f V%d=%.5f V%d=%.5f", 2 + 3 * x, o.height[x], 3 + 3 * x, o.height[x] * o.ratio, 4 + 3 * x, o.shift[x]);
    std::printf(" Vrms=%.5f Vtime=%.2f Vtop=%.2f", o.rms, n * ts, top);
  }
  std::printf("\n"); if (curve && !leg_curve(p, k, l, curve)) { std::fprintf(stderr, "curve failed\n"); return 1; } return 0;
}
