// src/motorid on the simulated hoverboard motor and gen 1 board (model of Arduino-FOC-sim, values of the F103 6427
// bench, as test_native/intfoc). Currents and Halls sampled at the start of a PWM period, compare values applied at the
// start of the next one, 12 bit ADC. One line per case: value found and gap to the model.
#include <cmath>
#include <cstdio>
#include <functional>
#include "plant.h"
#include "../../src/motorid/motor_id.h"

static const char* g_dir = nullptr;   // ./bench <dir>: writes what the board sees (one text file per case), for terms.py

static PlantParams board() {
  PlantParams p;
  p.vbus = 26; p.cbus = 0; p.fpwm = 16000; p.td = 0.625e-6; p.tsw = 0.2e-6; p.coss = 3e-9; p.vf = 0.8; p.rds = 0.008;
  p.R = 0.19; p.Ld = 0.358e-3; p.Lq = 0.430e-3; p.ed = 0.162; p.eq = 0.317; p.fe = 2170; p.feq = 880;
  p.kv = 17.17; p.pp = 15; p.J = 0.0057; p.tc = 0.177; p.B = 0.00289; p.cog = 0.004; p.ncog = 1;
  p.hoff = -1.1; p.hea = 0.5; p.heb = -0.4; p.hec = -0.4; p.hda = 0.3; p.hdb = 0.25; p.hdc = 0.05;
  p.noise = 0.063; p.hjit = 1.0; p.offa = p.offb = 0; p.th0 = 20 * M_PI / 180; p.rec_dt = 0;
  return p;
}
// ideal Halls of the model: A on from 30 to 210 electrical degrees, C 150 to 330, B 270 to 90
static void halls(int32_t lower[8]) {
  for (int c = 0; c < 8; c++) lower[c] = -1;
  for (int k = 0; k < 6; k++) {
    const double mid = 60 + 60 * k;
    auto on = [&](double start) { return std::fmod(mid - start + 720, 360) < 180; };
    lower[(on(30) ? 1 : 0) | (on(270) ? 2 : 0) | (on(150) ? 4 : 0)] = (int32_t)((30 + 60 * k) * 65536 / 360);
  }
}
static int run(const char* name, double amps, std::function<void(PlantParams&)> change, bool check = true, double start = 1) {
  PlantParams p = board(); if (change) change(p);
  Plant plant(p); if (!p.locked) plant.th = start;    // not in the detent that the model chooses, which is already aligned with phase A
  const double ts = 1.0 / p.fpwm, lsb = 0.030;
  plant.setEnabled(true); plant.setDuty(.5, .5, .5);
  double sq = 0, zero[2] = {0, 0}, peak = 0; const int rest = 3200;       // at rest: zeros and noise of the two current readings
  auto read = [&](double x) { return lsb * std::lround(x / lsb); };
  for (int k = 0; k < rest; k++) { plant.advance(ts); double a = read(plant.adc_a), b = read(plant.adc_b); zero[0] += a / rest; zero[1] += b / rest; sq += (a * a + b * b) / rest / 2; }
  mid_config c = {}; c.kp = 2.0106 / p.vbus * 64 * 4096; c.ki = .0487 / p.vbus * 64 * 4096; c.level = amps * 512; c.trip = 8 * 512; c.late = 32768; halls(c.hall_lower);
  double var = sq - (zero[0] * zero[0] + zero[1] * zero[1]) / 2; c.noise = 2 * var * 262144; c.pole_pairs = p.pp; c.vbus = p.vbus; c.volt_held = 2.8 / p.vbus * 32768;    // third phase deduced: noise of the q current x2
  char path[300]; std::snprintf(path, sizeof path, "%s/%s.txt", g_dir ? g_dir : "", name); FILE* rec = g_dir ? std::fopen(path, "w") : nullptr;
  mid_start(&c); int st;
  for (;;) {
    const int m = plant.hallCode(); plant.advance(ts);
    const uint32_t h = (m & 4 ? 1 : 0) | (m & 2 ? 2 : 0) | (m & 1 ? 4 : 0);
    const double a = read(plant.adc_a) - zero[0], b = read(plant.adc_b) - zero[1]; int32_t i[3] = {(int32_t)std::lround(a * 512), (int32_t)std::lround(b * 512), 0}, d[3]; i[2] = -i[0] - i[1];
    st = mid_period(i, h, d); mid_poll(); if (st != MID_BUSY) break;
    if (rec) std::fprintf(rec, "%d %d %d %d %d %d\n", (int)i[0], (int)i[1], (int)h, (int)d[0], (int)d[1], (int)d[2]);
    plant.setDuty(d[0] / 32768., d[1] / 32768., d[2] / 32768.);
    double ia, ib, ic; plant.phaseCurrents(ia, ib, ic); peak = std::fmax(peak, std::fmax(std::fabs(ia), std::fmax(std::fabs(ib), std::fabs(ic))));
  }
  if (rec) std::fclose(rec);
  mid_result r = {}; if (st == MID_DONE) st = mid_finish(ts, &r);
  if (st != MID_DONE) { std::printf("%-26s stopped: %d\n", name, st); return check; }
  const double R = p.R + p.rds, flux = 60 / (2 * M_PI) / std::sqrt(3) / p.kv / p.pp;
  auto gap = [](double x, double t) { return 100 * (x / t - 1); };
  std::printf("%-26s R %.4f +-%.4f (%+5.1f %%)  Lq %.3f mH (%+5.1f %%)  Ld %.3f (%+5.1f %%)  KV %.2f (%+5.1f %%)  dead time %.2f us (A %.2f B %.2f C %.2f)  Halls %+.1f %+.1f %+.1f deg  left %.0f mV  peak %.1f A\n%-26s inertia %.5f +-%.5f (%+5.1f %%)  dry friction %.4f +-%.4f (%+5.1f %%)  viscous %.5f +-%.5f (%+5.1f %%)\n", name, r.r, r.r_margin, gap(r.r, R), r.lq * 1e3, gap(r.lq, p.Lq), r.ld * 1e3, gap(r.ld, p.Ld), p.kv * flux / r.flux, gap(flux, r.flux), r.dead * 1e6, r.phase[0] * 1e6, r.phase[1] * 1e6, r.phase[2] * 1e6, r.hall[0], r.hall[1], r.hall[2], r.left * 1e3, peak,
    "", r.inertia, r.inertia_margin, gap(r.inertia, p.J), r.dry, r.dry_margin, gap(r.dry, p.tc), r.viscous, r.viscous_margin, gap(r.viscous, p.B));
  return check && (std::fabs(gap(r.r, R)) > 5 || std::fabs(gap(r.flux, flux)) > 3 || std::fabs(gap(r.lq, p.Lq)) > 5 || std::fabs(gap(r.ld, p.Ld)) > 5 || peak > 6);
}
static void circuit(PlantParams& p) {  // second F103 power stage (simfw circuit=1, Candas1/simplefoc-work#138)
  p.R = 0.172; p.tsw = 0.34e-6; p.tasym = 0.305e-6; p.coss = 2.8e-9; p.qboot = 0.09e-6; p.vf = 0.33;
}
int main(int argc, char** argv) {
  if (argc > 1) g_dir = argv[1];
  int bad = 0;
  std::printf("model: R 0.198 (motor 0.190 + transistor 0.008), Ld 0.358, Lq 0.430 mH, KV 17.17, dead time set 0.625 us\n");
  bad += run("board, 3 A", 3, nullptr);
  bad += run("board, 2 A (too little)", 2, nullptr, false);
  bad += run("board, 4 A", 4, nullptr);
  for (double th : {0.05, 2.0, 3.1, 4.5, 6.0}) { char n[40]; std::snprintf(n, sizeof n, "start angle %.0f deg", th * 180 / M_PI); bad += run(n, 3, nullptr, true, th); }
  bad += run("no noise", 3, [](PlantParams& p) { p.noise = 0; p.hjit = 0; });
  bad += run("no eddy currents", 3, [](PlantParams& p) { p.ed = p.eq = 0; });
  bad += run("dead time 0.2 us longer", 3, [](PlantParams& p) { p.td += 0.2e-6; });
  bad += run("instant switching", 3, [](PlantParams& p) { p.tsw = 0; p.coss = 0; });
  bad += run("no dead time", 3, [](PlantParams& p) { p.td = 0; p.tsw = 0; p.coss = 0; });
  bad += run("phase A +0.3 us", 3, [](PlantParams& p) { p.dta = 0.3e-6; }, false);
  bad += run("phase B +0.3 us", 3, [](PlantParams& p) { p.dtb = 0.3e-6; }, false);
  bad += run("phase C +0.3 us", 3, [](PlantParams& p) { p.dtc = 0.3e-6; }, false);
  bad += run("phase B +0.1 us", 3, [](PlantParams& p) { p.dtb = 0.1e-6; }, false);
  // unequal dead times of a leg: 0.66 us before the high side, 1.27 us before the low side
  bad += run("circuit board, 3 A", 3, circuit, false);
  bad += run("circuit board, 4 A", 4, circuit, false);
  bad += run("same, equal dead times", 3, [](PlantParams& p) { circuit(p); p.tasym = 0; }, false);
  bad += run("same, no diode charge", 3, [](PlantParams& p) { circuit(p); p.qboot = 0; }, false);
  bad += run("motor R x2, L x0.6", 3, [](PlantParams& p) { p.R *= 2; p.Ld *= .6; p.Lq *= .6; });
  bad += run("wheel held (must fail)", 3, [](PlantParams& p) { p.locked = true; }, false);
  std::printf(bad ? "%d case(s) out of limits\n" : "all in limits\n", bad); return bad;
}
