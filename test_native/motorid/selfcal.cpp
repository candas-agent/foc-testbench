// A simulated gen 1 board measures itself as the real one would, one after the other: leg_id (current gains and loss of
// each leg), then motor_id with the gains just found. Prints what the firmware would store (Candas1/simplefoc-work#139).
//   ./selfcal key=value ...   model keys below; ga gb: true gains of the two sensors; raw=1: motor_id without the gains
// Used by test_native/benchfw/compensate_all.py, which then runs the bench firmware on the same board.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include "plant.h"
#include "../../src/motorid/leg_id.h"
#include "../../src/motorid/motor_id.h"
int main(int argc, char** argv) {
  std::map<std::string, double> k = {{"R", .172}, {"tsw", .34e-6}, {"tasym", .305e-6}, {"coss", 2.8e-9}, {"qboot", .09e-6}, {"vf", .33}, {"h5", .0055}, {"h7", -.0014},   // circuit=1
    {"dta", 0}, {"dtb", 0}, {"dtc", 0}, {"dsa", 0}, {"dsb", 0}, {"dsc", 0}, {"hoff", -1.1}, {"hea", .5}, {"heb", -.4}, {"hec", -.4}, {"hda", .3}, {"hdb", .25}, {"hdc", .05},
    {"ga", 1}, {"gb", 1}, {"noise", .063}, {"seed", 1}, {"th", 1}, {"raw", 0}, {"kv", 17.17}};
  for (int a = 1; a < argc; a++) { std::string s = argv[a]; auto e = s.find('='); if (e == s.npos || !k.count(s.substr(0, e))) { std::fprintf(stderr, "unknown %s\n", argv[a]); return 2; } k[s.substr(0, e)] = atof(s.c_str() + e + 1); }
  PlantParams p; p.vbus = 26; p.fpwm = 16000; p.td = 0.625e-6; p.rds = 0.008; p.Ld = 0.358e-3; p.Lq = 0.430e-3;   // inductances as the bench firmware's model: no eddy currents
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
    mid_config c = {}; c.kp = kp; c.ki = ki; c.level = 3 * 512; c.trip = 8 * 512; c.late = 32768; c.noise = 2 * (sq - (z[0] * z[0] + z[1] * z[1]) / 2) * 262144;
    for (int h = 0; h < 8; h++) c.hall_lower[h] = -1;
    for (int n = 0; n < 6; n++) { auto on = [&](double s) { return std::fmod(60 + 60 * n - s + 720, 360) < 180; }; c.hall_lower[(on(30) ? 1 : 0) | (on(270) ? 2 : 0) | (on(150) ? 4 : 0)] = (30 + 60 * n) * 65536 / 360; }
    mid_start(&c);
    for (;;) {
      const int m = plant.hallCode(); plant.advance(ts); const uint32_t h = (m & 4 ? 1 : 0) | (m & 2 ? 2 : 0) | (m & 1 ? 4 : 0);
      int32_t i[3] = {(int32_t)std::lround((read(plant.adc_a, 0) / f[0] - z[0]) * 512), (int32_t)std::lround((read(plant.adc_b, 1) / f[1] - z[1]) * 512), 0}, d[3]; i[2] = -i[0] - i[1];
      st = mid_period(i, h, d); mid_poll(); if (st != MID_BUSY) break;
      plant.setDuty(d[0] / 32768., d[1] / 32768., d[2] / 32768.);
    }
    if (st != MID_DONE || mid_finish(p.vbus, ts, &r) != MID_DONE) { std::printf("failed=2\n"); return 1; } }
  const double psi = 60 / (2 * M_PI) / std::sqrt(3) / p.pp, u = r.dead * p.vbus / ts;
  std::printf("failed=0 ga=%.5f gb=%.5f U=%.5f a=%.5f R=%.5f Lq=%.6g Ld=%.6g KV=%.4f", l.gain[0], l.gain[1], u, r.q / (2 * u), r.r, r.lq, r.ld, psi / r.flux);   // loss along phase A: 4/3 U - 2 U a / i
  const double m = (l.dead[0] + l.dead[1] + l.dead[2]) / 3;
  for (int x = 0; x < 3; x++) std::printf(" L%c=%.5f S%c=%.5f h%c=%.3f p%c=%.5f", "abc"[x], (l.dead[x] - m) * p.vbus / ts, "abc"[x], l.shift[x] * p.vbus / ts, "abc"[x], r.hall[x], "abc"[x], r.phase[x] * p.vbus / ts);
  std::printf("\n"); return 0;
}
