// motor_id.c on 199 random motors (motors.bin: values drawn by the Python study, first 4 rows are fixed cases), simple
// motor model. ./motors motors.bin <noise x> <ADC step A> <A> <zero error A> <trace file or -> <two currents 0/1> <extra dead time of B us> [seed: random inertia, x0.4 to x2.5] [current limit A: jumps of 60 %, stops above]
#include "../../src/motorid/motor_id.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#define P 14
static unsigned long long rs = 88172645463325252ull; static double u01(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (rs >> 11) / 9007199254740992.0; }
static double gauss(void) { return sqrt(-2 * log(u01() + 1e-300)) * cos(6.283185307 * u01()); }
static int cmp(const void *a, const void *b) { double x = *(double *)a, y = *(double *)b; return (x > y) - (x < y); }
int main(int c, char **v) {
  double nz = atof(v[2]), lsb = atof(v[3]), amps = atof(v[4]), offs = atof(v[5]), two = atof(v[7]), ext = atof(v[8]), TS = 62.5e-6, PP = 15; FILE *f = fopen(v[1], "rb"); static double q[203][P + 10]; if (fread(q, sizeof q, 1, f) != 1) return 1;
  static double err[8][203], pe[3][203], he[3][203]; double pk_all[203]; static double in[3][203]; double jr = c > 9 ? atof(v[9]) : 0; for (int a = 0; a < jr; a++) for (int b = 0; b < 999; b++) u01(); int bad = 0, n = 0;
  for (int j = 0; j < 203; j++) {
    double *p = q[j], R = p[0], L = p[1], psi = p[2], dead = p[3] / TS, kd = p[4], kq = p[5], vb = p[6], vbm = p[7], J = p[8], fr = p[9], vi = p[10], th = p[11], *g = p + 12, *o = p + 15, *ho = p + 18, i[3] = {0}, w = 0, d0[3] = {0}, pk = 0;
    FILE *tr = j == 0 && c > 6 ? (v[6][0] != '-' ? fopen(v[6], "wb") : 0) : 0; double dd3[3] = {dead, dead + ext * 1e-6 / TS, dead}; double of[3]; for (int a = 0; a < 3; a++) of[a] = o[a] + offs * gauss();
    if (jr > 0 && j > 3) J *= exp((u01() * 2 - 1) * log(2.5)); mid_config cf = {.pole_pairs = 15, .vbus = vb * vbm, .kp = 2.0106 / 26 * 64 * 4096, .ki = .0487 / 26 * 64 * 4096, .level = amps * 512, .trip = 12 * 512, .late = 3277, .noise = (two ? 2 : 1) * (.063 * .063 * nz * nz + lsb * lsb / 12) * 262144}; { const int32_t hl[8] = {-1, 10923, 32768, 21845, 54613, 0, 43691, -1}; memcpy(cf.hall_lower, hl, sizeof hl); } if (c > 10) mid_limit(&cf, atof(v[10])); mid_start(&cf); int st;
    for (;;) {
      int32_t im[3], du[3]; uint32_t h = 0;
      for (int a = 0; a < 3; a++) { double x = g[a] * i[a] + of[a] + .063 * nz * gauss(); if (lsb > 0) x = lsb * floor(x / lsb + .5); im[a] = lround(x * 512); if (two && a == 2) im[2] = -im[0] - im[1]; h |= (sin(th - a * 2.0943951 + ho[a]) > 0) << a; }
      st = mid_period(im, h, du); mid_poll(); if (st != MID_BUSY) break;
      double d1[3], we = w * PP, dt = TS / 20; for (int a = 0; a < 3; a++) d1[a] = du[a] / 32768.;
      for (int s = 0; s < 20; s++) {
        double t0 = s / 20., t1 = (s + 1) / 20., dr[3], m = 0, tt = th + we * TS * (s + .5) / 20;
        for (int a = 0; a < 3; a++) { double d = t0 >= .1 - 1e-9 ? d1[a] : d0[a]; int out = i[a] > 0; double lo = .5 - d / 2 + (out ? dd3[a] : 0), hi = .5 + d / 2 + (out ? 0 : dd3[a]), fc = (fmin(hi, t1) - fmax(lo, t0)) * 20; fc = fc < 0 ? 0 : fc > 1 ? 1 : fc; if (d <= 0) fc = 0; if (d >= 1) fc = 1; dr[a] = vb * fc + we * psi * sin(tt - a * 2.0943951) - R * i[a]; m += dr[a] / 3; }
        double al = dr[0] - m, be = (dr[1] - dr[2]) / sqrt(3), cs = cos(tt), sn = sin(tt), dd = (al * cs + be * sn) * kd, qq = (be * cs - al * sn) * kq; al = dd * cs - qq * sn; be = dd * sn + qq * cs;
        i[0] += dt / L * al; i[1] += dt / L * (-.5 * al + .8660254 * be); i[2] += dt / L * (-.5 * al - .8660254 * be);
      }
      if (tr) { double z[8] = {i[0], i[1], i[2], th, w, d1[0], d1[1], d1[2]}; fwrite(z, 8, 8, tr); }
      th += we * TS; double iq = 0; for (int a = 0; a < 3; a++) { iq -= 2 / 3. * i[a] * sin(th - a * 2.0943951); d0[a] = d1[a]; if (fabs(i[a]) > pk) pk = fabs(i[a]); }
      w += TS / J * (1.5 * PP * psi * iq - fr * tanh(w / .05) - vi * w);
    }
    if (tr) fclose(tr);
    mid_result r; int fin = st == MID_DONE ? mid_finish(TS, &r) : st; double t[8] = {R, L / kq, psi, p[3] + ext * 1e-6 / 4, L / kd, J, fr, vi}, x[8] = {r.r, r.lq, r.flux, r.dead, r.ld, r.inertia, r.dry, r.viscous};
    if (j == 0) printf("wheel: st %d R %.4f (%.4f) L %.4f (%.4f) mH flux %.5f (%.5f) dead %.3f (%.3f) us, peak %.2f\n", fin, x[0], t[0], x[1] * 1e3, t[1] * 1e3, x[2], t[2], x[3] * 1e6, t[3] * 1e6, pk);
    if (j < 4) continue;
    if (fin != MID_DONE) { bad++; continue; }
    for (int a = 0; a < 8; a++) err[a][n] = 100 * fabs(x[a] / t[a] - 1);
    in[0][n] = fabs(r.inertia - J) / r.inertia_margin; in[1][n] = fabs(r.dry - fr) / r.dry_margin; in[2][n] = fabs(r.viscous - vi) / r.viscous_margin;
    for (int a = 0; a < 3; a++) pe[a][n] = (r.phase[a] / TS - dd3[a]) * TS * 1e6;
    { double mh = (ho[0] + ho[1] + ho[2]) / 3; for (int a = 0; a < 3; a++) he[a][n] = r.hall[a] + (ho[a] - mh) * 57.29578; }
    pk_all[n++] = pk;
  }
  const char *nm[] = {"R", "Lq", "flux", "dead", "Ld", "inertia", "dry", "viscous"}; for (int a = 0; a < 8; a++) { qsort(err[a], n, 8, cmp); printf("%-7s median %.1f %%  90 %% %.1f  max %.1f\n", nm[a], err[a][n / 2], err[a][n * 9 / 10], err[a][n - 1]); }
  for (int a = 0; a < 3; a++) { qsort(pe[a], n, 8, cmp); printf("phase %c dead time error us: median %+.3f, 5..95 %% %+.2f %+.2f\n", 65 + a, pe[a][n / 2], pe[a][n / 20], pe[a][n * 19 / 20]); }
  for (int a = 0; a < 3; a++) { qsort(he[a], n, 8, cmp); printf("Hall %c error deg: median %+.2f, 5..95 %% %+.2f %+.2f\n", 65 + a, he[a][n / 2], he[a][n / 20], he[a][n * 19 / 20]); }
  for (int a = 0; a < 3; a++) { int ok = 0; for (int b = 0; b < n; b++) ok += in[a][b] < 1; printf("%s within its margin: %.0f %%\n", nm[5 + a], 100. * ok / n); }
  qsort(pk_all, n, 8, cmp); printf("measured %d, failed %d, peak median %.1f max %.1f A\n", n, bad, pk_all[n / 2], pk_all[n - 1]); return 0;
}
