// Trial (Candas1/simplefoc-work#139): the free wheel test without Halls nor any angle sensor. src/motorid holds the rotor still (R, Ld, Lq, dead time),
// then the current vector turns by itself and drags the rotor (open loop) until its back-EMF is seen. From there the vector is placed from the
// rotor: it cannot slip any more, and pushes and brakes in turn. Both halves of the test must give the same values, else no result. The voltage left once R, L and the dead time are removed is the
// back-EMF: its size gives the flux, its angle where the rotor is behind the vector, so the torque, then inertia and friction.
// Study in floating point, not code for the board. Model of Arduino-FOC-sim.
// ./openloop            hoverboard wheel, named cases;   ./openloop random [first] [last]   random motors
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <vector>
#include "plant.h"
#include "../../src/motorid/motor_id.h"
typedef std::complex<double> cd;
struct Case { PlantParams p; double amps = 3, lsb = .03, start = 1, ga = 1, gb = 1, vscale = 1, emf = .12, accel = 1200; int damp = 1, both = 0; };
struct Out { int st = 0, tries = 0; double r, ld, lq, flux, j, dry, visc, time = 0, peak = 0, lag = 0, speed = 0, gap_j = 0, gap_flux = 0, gap_fric = 0; };
static bool solve(std::vector<std::vector<double>> a, std::vector<double> b, double* x) {
  const int n = b.size(); for (int i = 0; i < n; i++) { int m = i; for (int k = i; k < n; k++) if (std::fabs(a[k][i]) > std::fabs(a[m][i])) m = k; std::swap(a[i], a[m]); std::swap(b[i], b[m]); if (std::fabs(a[i][i]) < 1e-14) return false;
    for (int k = 0; k < n; k++) if (k != i) { double f = a[k][i] / a[i][i]; for (int l = i; l < n; l++) a[k][l] -= f * a[i][l]; b[k] -= f * b[i]; } }
  for (int i = 0; i < n; i++) x[i] = b[i] / a[i][i];
  return true;
}
static Out once(const Case& c) {
  const PlantParams& p = c.p; Plant plant(p); plant.th = c.start; const double ts = 1 / p.fpwm, vbus = p.vbus * c.vscale, dtv = p.vbus * (p.td + p.tsw) / ts; Out o;
  plant.setEnabled(true); plant.setDuty(.5, .5, .5); double sq = 0, zero[2] = {0, 0}; auto q = [&](double x) { return c.lsb * std::lround(x / c.lsb); };
  for (int k = 0; k < 3200; k++) { plant.advance(ts); double a = q(plant.adc_a * c.ga), b = q(plant.adc_b * c.gb); zero[0] += a / 3200; zero[1] += b / 3200; sq += (a * a + b * b) / 6400; }
  mid_config m = {}; m.kp = p.Lq * 4675 / p.vbus * 64 * 4096; m.ki = std::max(1., p.R * .25 / p.vbus * 64 * 4096); m.level = c.amps * 512; m.trip = c.amps * 512 * 2.7; m.late = 32768; m.pole_pairs = p.pp; m.vbus = vbus; m.absent = MID_HALLS;
  m.noise = 2 * (sq - (zero[0] * zero[0] + zero[1] * zero[1]) / 2) * 262144; m.volt_held = 2 * (p.R * c.amps + 1.4 * dtv) / p.vbus * 32768;
  double ia = 0, ib = 0; long n = 0;
  auto read = [&] { plant.advance(ts); n++; ia = q(plant.adc_a * c.ga) - zero[0]; ib = q(plant.adc_b * c.gb) - zero[1]; double x, y, z; plant.phaseCurrents(x, y, z); o.peak = std::max({o.peak, std::fabs(x), std::fabs(y), std::fabs(z)}); };
  mid_start(&m); for (;;) { read(); int32_t i[3] = {(int32_t)std::lround(ia * 512), (int32_t)std::lround(ib * 512), 0}, d[3]; i[2] = -i[0] - i[1]; o.st = mid_period(i, 0, d); mid_poll(); if (o.st != MID_BUSY) break; plant.setDuty(d[0] / 32768., d[1] / 32768., d[2] / 32768.); }
  mid_result r = {}; if (o.st == MID_DONE) o.st = mid_finish(ts, &r);
  if (o.st != MID_DONE) return o;
  o.r = r.r; o.ld = r.ld; o.lq = r.lq;
  const double U = r.dead / ts * vbus, soft = U > 0 ? std::max(.01, r.q / (2 * U)) : .1;
  auto lost_v = [&](cd i) { double x[3] = {i.real(), -i.real() / 2 + i.imag() * .8660254, -i.real() / 2 - i.imag() * .8660254}, v[3]; for (int k = 0; k < 3; k++) v[k] = U * x[k] / (std::fabs(x[k]) + soft); return cd((2 * v[0] - v[1] - v[2]) / 3, (v[1] - v[2]) / std::sqrt(3.)); };
  // ---- the vector turns, slowly faster, until the back-EMF is seen; from there the board knows where the rotor is, and the vector is placed from
  // the rotor instead of ahead of it: it cannot slip any more. It then pushes and brakes in turn, between two speeds.
  const int BLOCK = 16; const double T = BLOCK * ts, most = 2400, kp = r.lq * 2500, ki = r.r * 2500 * ts, seen_v = 3 * (.05 * U + .02 * o.r * c.amps + .03);
  struct Row { double th, id, iq, e, w, way; int run; }; std::vector<Row> rows; bool good = false; double accel = c.accel; o.st = MID_FAILED;
  double th = 0; cd integ = 0, prev = 0, prev2 = 0; const char* why = "";
  for (o.tries = 1; o.tries <= 7 && !good; o.tries++, accel /= 2) {
    rows.clear(); integ = o.r * c.amps * .3; double acc = 0, w = 0, est = 0, speed = 0, gap2 = 1, beta = 0, want = 0, emax = 0, first_th = 0; cd il = 0, sv = 0, si = 0, i0 = 0; bool first = true, closed = false; double emf_v = 0, emf_at = 0, emf_w = 0; int cnt = 0, still = 0, sure = 0, lost = 0, turns = 0; long since = 0, start = 0;
    for (long k = 0;; k++) {
      read(); cd i(ia, (ia + 2 * ib) / std::sqrt(3.));
      if (!first) { cd mid = (i + il) * .5; sv += prev2 - lost_v(mid) - o.r * mid; si += mid; cnt++; } else i0 = i;
      first = false; il = i;
      if (cnt == BLOCK) {
        cd e = sv / (double)BLOCK - o.lq * (i - i0) / T; double sinc = std::fabs(w) * T / 2; sinc = sinc > 1e-3 ? std::sin(sinc) / sinc : 1; e /= sinc; cd y = si / (double)BLOCK / sinc; sv = si = 0; cnt = 0; i0 = i; since++;
        emf_w = start ? std::remainder(std::arg(e) - emf_at, 2 * M_PI) / T : 0; if (closed) emf_w = speed; emf_v = std::abs(e); emf_at = std::arg(e);
        const double size = std::abs(e), at = std::arg(e) - M_PI / 2;
        if (!start) { still = size < seen_v * .6 ? still + 1 : 0; if ((still > 100 && since > 200) || since > 4000) { start = k; est = th; speed = 0; } }      // the rotor has stopped swinging
        else {
          // angle and speed followed block after block
          const double err = std::remainder(at - est, 2 * M_PI); const double before = speed; if (size > seen_v / 2) { est += .5 * err; speed += .09 * err / T; acc += ((speed - before) / T - acc) / 8; gap2 += (err * err - gap2) / 16; } else gap2 = 1;
          if (!closed) {
            sure = size > seen_v && gap2 < .05 && std::fabs(speed - w) < .5 * w ? sure + 1 : 0;
            if (sure > 20) { closed = true; since = 0; beta = std::remainder(th - at, 2 * M_PI); want = 1.3; emax = std::max(c.emf * vbus, 1.5 * size); first_th = at; }
            else if (w >= most) { why = "nothing seen"; break; }
          } else {
            lost = gap2 > .15 || size < seen_v / 2 ? lost + 1 : 0; if (lost > 8) { why = "lost"; break; }
            const cd rot = y * std::polar(1., -at); rows.push_back({at, rot.real(), rot.imag(), size, speed, 1., 1});
            const double soon = size * std::max(0., 1 + acc * .014 / std::max(speed, 1.));                 // the torque needs 17 blocks to change side
            if (want > 0 && (soon > emax || speed > most)) { want = -1.3; turns++; } else if (want < 0 && soon < std::max(1.5 * seen_v, emax / 4)) { want = 1.3; }
            beta += std::max(-.15, std::min(.15, want - beta));
            if (turns >= 3 && want > 0 && std::fabs(est - first_th) > 0 && since * T > .8) { good = true; break; }
            if (since * T > 6) { if (turns) good = true; else why = "too slow"; break; }
          }
          est += speed * T;
        }
      }
      if (closed) { const double lead = (cnt + BLOCK / 2.) * ts; w = speed; th = est - speed * T + speed * lead + beta; }     // est: one block ahead of the last middle
      else if (start) { w += accel * ts; th += w * ts; }
      const cd ir = i * std::polar(1., -th); const double level = c.amps * (start ? std::min(1., .3 + (k - start) / 3200.) : .3); const cd err = level - ir; integ += ki * err; // the back-EMF just seen is given in advance: the current loop does not have to run after it
      cd v = (kp * err + integ) * std::polar(1., th + w * ts * 1.5); if (emf_v > seen_v / 3) v += std::polar(emf_v, emf_at + emf_w * (cnt + BLOCK / 2. + 1.5) * ts);
      const double lim = vbus * .5; if (std::abs(v) > lim) v *= lim / std::abs(v);
      const double u[3] = {v.real(), -v.real() / 2 + v.imag() * .8660254, -v.real() / 2 - v.imag() * .8660254}, mean = (std::max({u[0], u[1], u[2]}) + std::min({u[0], u[1], u[2]})) / 2;
      double d[3]; for (int a = 0; a < 3; a++) d[a] = std::min(1., std::max(0., .5 + (u[a] - mean) / vbus)); plant.setDuty(d[0], d[1], d[2]); prev2 = prev; prev = v;
      double xa, ya, za; plant.phaseCurrents(xa, ya, za); if (std::max({std::fabs(xa), std::fabs(ya), std::fabs(za)}) > c.amps * 2.7) { o.st = MID_TRIP; return o; }
      o.speed = std::max(o.speed, closed ? speed : 0.);
    }
    if (getenv("WHY") && !good) printf("  try %d, %s: w %.0f el rad/s, %zu blocks, swing %.0f\n", o.tries, why, w, rows.size(), std::sqrt(1.5 * p.pp * p.pp * 60 / (2 * M_PI) / std::sqrt(3) / p.kv / p.pp * c.amps / p.J));
  }
  if (good) o.st = MID_DONE;
  { double off = 0; for (size_t k = 0; k < rows.size(); k++) { double a = rows[k].th; if (k) a = rows[k - 1].th + std::remainder(a - rows[k - 1].th, 2 * M_PI); (void)off; rows[k].th = a; } }
  o.tries--; o.time = n * ts; if (!good) { o.st = MID_FAILED; return o; }
  // ---- the angle, its speed (slope over 5 blocks), then the flux and the mechanics
  const int N = rows.size(), H = 3, W = 12; std::vector<double> sp(N, 0), a(N); for (int k = 0; k < N; k++) a[k] = rows[k].th;
  auto ok = [&](int x, int y) { return x >= 0 && y < N && rows[x].run == rows[y].run; };
  for (int k = 0; k < N; k++) { if (!ok(k - H, k + H)) continue; double s = 0, d = 0; for (int h = -H; h <= H; h++) { s += h * a[k + h]; d += h * h; } sp[k] = s / d / T * rows[k].way; }
  auto fit = [&](int from, int to, Out& o) {
  double num = 0, den = 0, lag = 0; int nl = 0; for (int k = from; k < to; k++) if (sp[k] > o.speed / 5) { double we = sp[k], f = rows[k].e / we - (r.ld - r.lq) * rows[k].id; num += f * we * we; den += we * we; lag += std::atan2(rows[k].iq, rows[k].id); nl++; }
  if (!nl) return false;
  o.flux = num / den; o.lag = lag / nl * 180 / M_PI;
  std::vector<std::vector<double>> A(5, std::vector<double>(5, 0)); std::vector<double> B(5, 0);
  for (int k = from; k + W < to; k++) { if (!ok(k - H, k + W + H)) continue; double x[5] = {0, W * T, 0, 0, 0}; for (int h = 0; h < W; h++) { const Row &u = rows[k + h], &v = rows[k + h + 1]; auto tq = [&](const Row& z) { return 1.5 * p.pp * (o.flux + (r.ld - r.lq) * z.id) * z.iq; }; x[0] += (tq(u) + tq(v)) / 2 * T; double me = (a[k + h] + a[k + h + 1]) / 2 / p.pp; x[2] += (sp[k + h] + sp[k + h + 1]) / 2 * T / p.pp; x[3] += std::cos(me) * T; x[4] += std::sin(me) * T; }
    double y = (sp[k + W] - sp[k]) / p.pp; for (int i = 0; i < 5; i++) { for (int l = 0; l < 5; l++) A[i][l] += x[i] * x[l]; B[i] += x[i] * y; } }
  double s[5], scale[5]; for (int i = 0; i < 5; i++) scale[i] = std::sqrt(A[i][i]) + 1e-30;
  for (int i = 0; i < 5; i++) { B[i] /= scale[i]; for (int l = 0; l < 5; l++) A[i][l] /= scale[i] * scale[l]; }
  if (!solve(A, B, s) || s[0] <= 0) return false;
  o.j = scale[0] / s[0]; o.dry = -s[1] / scale[1] * o.j; o.visc = -s[2] / scale[2] * o.j; return true; };
  // the two halves of the test are calculated apart: they must agree, else no result at all
  Out one = o, two = o; if (!fit(0, N, o) || !fit(0, N / 2, one) || !fit(N / 2, N, two)) { o.st = MID_FAILED; return o; }
  o.gap_j = 100 * (one.j / two.j - 1); o.gap_flux = 100 * (one.flux / two.flux - 1); const double f1 = one.dry + one.visc * o.speed / p.pp * .7, f2 = two.dry + two.visc * o.speed / p.pp * .7; o.gap_fric = 100 * (f1 / f2 - 1);
  if (std::fabs(o.gap_j) > 8 || std::fabs(o.gap_flux) > 2.5) o.st = 5;
  return o;
}
static PlantParams wheel() {
  PlantParams p; p.vbus = 26; p.cbus = 0; p.fpwm = 16000; p.td = 0.625e-6; p.tsw = 0.2e-6; p.coss = 3e-9; p.vf = 0.8; p.rds = 0.008;
  p.R = 0.19; p.Ld = 0.358e-3; p.Lq = 0.430e-3; p.ed = 0.162; p.eq = 0.317; p.fe = 2170; p.feq = 880; p.kv = 17.17; p.pp = 15; p.J = 0.0057; p.tc = 0.177; p.B = 0.00289; p.cog = 0.004; p.ncog = 1;
  p.noise = 0.063; p.offa = p.offb = 0; p.th0 = 20 * M_PI / 180; p.rec_dt = 0; return p;
}
static double fluxof(const PlantParams& p) { return 60 / (2 * M_PI) / std::sqrt(3) / p.kv / p.pp; }
static double gap(double x, double t) { return 100 * (x / t - 1); }
int main(int argc, char** argv) {
  if (argc > 1 && !std::strcmp(argv[1], "random")) {
    int from = argc > 2 ? atoi(argv[2]) : 0, to = argc > 3 ? atoi(argv[3]) : 200;
    for (int q = from; q < to; q++) {
      uint32_t seed = 99 + q * 31337; auto u01 = [&] { seed = seed * 1664525u + 1013904223u; return (seed >> 4) / 268435456.; }; for (int k = 0; k < 20; k++) u01(); auto lg = [&](double a, double b) { return a * std::pow(b / a, u01()); };
      Case c; c.p = wheel(); PlantParams& p = c.p; static const int pps[6] = {4, 7, 7, 11, 15, 20}; p.pp = pps[(int)(u01() * 6)]; p.vbus = 12 + 24 * u01(); p.R = lg(.03, 3); p.Ld = p.R * lg(5e-4, 2.5e-3); p.Lq = p.Ld * (1 + .3 * u01()); p.ed = p.eq = .2 * u01(); p.rds = p.R * .04;
      c.amps = std::min(3 + 2 * u01(), p.vbus * .12 / p.R); const double kt = lg(.015, .5), full = kt * c.amps, flux = kt / 1.5 / p.pp; p.kv = 60 / (2 * M_PI) / std::sqrt(3) / flux / p.pp; p.J = full / lg(100, 3000); p.tc = full * lg(.03, .3); p.B = full * lg(1e-5, 3e-3);
      p.cog = full * .08 * u01(); p.cog2 = full * .1 * u01(); p.ncog2 = 6 * p.pp; p.noise = c.amps * .015; c.lsb = c.amps * .008; c.start = 6.28 * u01(); p.seed = q + 1; if (getenv("BOTH")) c.both = 1; if (getenv("NODAMP")) c.damp = 0;
      Out o = once(c); printf("%d st %d tries %d time %.2f peak %.2f flux %.2f J %.2f dry %.2f visc %.2f total %.2f lag %.0f speed %.0f R %.2f gj %.1f gf %.1f gt %.1f | fric %.2f viscpart %.3f\n", q, o.st, o.tries, o.time, o.peak / c.amps, gap(o.flux, flux), gap(o.j, p.J), gap(o.dry, p.tc), gap(o.visc, p.B), gap(o.dry + o.visc * o.speed / p.pp * .7, p.tc + p.B * o.speed / p.pp * .7), o.lag, o.speed / p.pp, gap(o.r, p.R + p.rds), o.gap_j, o.gap_flux, o.gap_fric, p.tc / full, p.B * o.speed / p.pp / p.tc); fflush(stdout);
    }
    return 0;
  }
  int only = argc > 1 ? atoi(argv[1]) : -1, at = 0;            // ./openloop <n>: one case
  auto go = [&](const char* name, std::function<void(Case&)> set) {
    if (only >= 0 && at++ != only) return;
    double e[5] = {}, w[5] = {}; Out o; int ok = 0, code = 0; double time = 0, peak = 0; int tries = 0;
    for (int q = 0; q < 6; q++) { Case c; c.p = wheel(); c.p.seed = 7 + q; c.start = 1 + q; c.p.cogph = q; if (getenv("BOTH")) c.both = 1; if (getenv("NODAMP")) c.damp = 0; set(c); o = once(c); if (o.st != MID_DONE) { code = o.st; continue; } ok++; time = std::max(time, o.time); peak = std::max(peak, o.peak); tries = std::max(tries, o.tries);
      double g[5] = {gap(o.flux, fluxof(c.p)), gap(o.j, c.p.J), gap(o.dry, c.p.tc), gap(o.visc, c.p.B), gap(o.dry + o.visc * o.speed / 15 * .7, c.p.tc + c.p.B * o.speed / 15 * .7)}; for (int k = 0; k < 5; k++) { e[k] += g[k]; if (std::fabs(g[k]) > std::fabs(w[k])) w[k] = g[k]; } }
    printf("%-28s %d/6 (code %d) tries %d %.1f s peak %.1f A, lag %.0f deg, %.0f rad/s | mean, worst: flux %+.1f %+.1f  J %+.1f %+.1f  dry %+.1f %+.1f  viscous %+.0f %+.0f  both at 70 %% of the speed %+.1f %+.1f\n", name, ok, code, tries, time, peak, o.lag, o.speed / 15, e[0] / ok, w[0], e[1] / ok, w[1], e[2] / ok, w[2], e[3] / ok, w[3], e[4] / ok, w[4]); fflush(stdout);
  };
  go("wheel, 3 A", [](Case&) {});
  go("no noise", [](Case& c) { c.p.noise = 0; c.lsb = 1e-4; });
  go("2 A", [](Case& c) { c.amps = 2; });
  go("4 A", [](Case& c) { c.amps = 4; });
  go("no eddy currents", [](Case& c) { c.p.ed = c.p.eq = 0; });
  go("dry friction x2", [](Case& c) { c.p.tc *= 2; });
  go("bump x5", [](Case& c) { c.p.cog *= 5; });
  go("inertia x3", [](Case& c) { c.p.J *= 3; });
  go("inertia x0.3", [](Case& c) { c.p.J *= .3; });
  go("sensor B reads 3 % more", [](Case& c) { c.gb = 1.03; });
  go("both sensors 3 % more", [](Case& c) { c.ga = c.gb = 1.03; });
  go("bus voltage read 2 % high", [](Case& c) { c.vscale = 1.02; });
  go("cogging 270 per turn", [](Case& c) { c.p.cog2 = .04; c.p.ncog2 = 270; });
}
