#include "motor_id.h"
#define RING 512            // samples kept until the next Hall edge
#define SLOW 400            // a longer time between two edges is not used
#define BLOCK 8             // periods per line of the regression
#define SETTLE 12800        // still test: the wheel stops swinging, 0.8 s
#define STILL 6400          // still test: current goes up and down, 0.4 s
#define TURN 24000          // free wheel test, 1.5 s
#define SMALL 102           // 0.2 A: below, the effect of the dead time is not known well
#define VMAX 17000
typedef int32_t i32; typedef int64_t i64;
static mid_config cfg;
static i32 k, integ_d, integ_q, ua, ub, target; static uint32_t lfsr;
static struct { int16_t ia, ib, va, vb; } ring[RING];              // two phase currents, voltage as two axes
static struct { i32 at; uint16_t angle; } edge[8]; static volatile uint32_t e_in; static uint32_t e_out;
static i32 last_sector;
static i64 st_v[2], st_i[2]; static i32 st_n;                       // still test: sums at low and high current
static i64 G[15], B[5], V2; static i32 lines, sum[6], n_in, iq0, w_prev, dt_prev;
static const int16_t quarter[65] = {0,804,1608,2411,3212,4011,4808,5602,6393,7180,7962,8740,9512,10279,11039,11793,12540,13279,14010,14733,15447,16151,16846,17531,18205,18868,19520,20160,20788,21403,22006,22595,23170,23732,24279,24812,25330,25833,26320,26791,27246,27684,28106,28511,28899,29269,29622,29957,30274,30572,30853,31114,31357,31581,31786,31972,32138,32286,32413,32522,32610,32679,32729,32758,32767};
static i32 sine(uint32_t a) {
  uint32_t x = a & 0x7fff; if (x > 0x4000) x = 0x8000 - x;
  i32 j = x >> 8, y = quarter[j]; if (j < 64) y += ((quarter[j + 1] - y) * (i32)(x & 255)) >> 8;
  return a & 0x8000 ? -y : y;
}
static i32 third(i32 x) { return (x * 21845 + 32768) >> 16; }
static i32 inv_sqrt3(i32 x) { return (x * 9459 + 8192) >> 14; }
static i32 clamp(i32 x, i32 m) { return x > m ? m : x < -m ? -m : x; }

void mid_start(const mid_config *c) {
  cfg = *c; k = integ_d = integ_q = ua = ub = target = 0; lfsr = 0xACE1; e_in = e_out = 0; last_sector = -1; st_n = 0;
  st_v[0] = st_v[1] = st_i[0] = st_i[1] = 0; lines = n_in = iq0 = w_prev = dt_prev = 0;
  V2 = 0; for (int a = 0; a < 15; a++) G[a] = 0;
  for (int a = 0; a < 5; a++) B[a] = 0;
  for (int a = 0; a < 6; a++) sum[a] = 0;
}
int mid_period(const i32 i[3], uint32_t halls, i32 duty[3]) {
  duty[0] = duty[1] = duty[2] = 0;
  for (int p = 0; p < 3; p++) if (i[p] > cfg.trip || i[p] < -cfg.trip) return MID_TRIP;
  if (k >= SETTLE + STILL + TURN) return MID_DONE;
  i32 mean = third(i[0] + i[1] + i[2]), a = i[0] - mean, b = inv_sqrt3(i[1] - i[2]);
  i32 sector = cfg.hall_lower[halls & 7]; if (sector < 0) return MID_FAILED;
  uint32_t th; i32 t = k - SETTLE; int still = t < STILL;
  if (still) {                                                       // current along phase A, the wheel aligns itself
    int half = t % 640, high = t < 0 || half >= 320; th = 0xC000; target = high ? cfg.level : cfg.level / 2;
    if (t >= 0 && half % 320 >= 160) { st_v[high] += ua; st_i[high] += a; st_n++; }
  } else {                                                           // free wheel: random current jumps every 2.5 ms, direction changed every 0.3 s
    t -= STILL; th = sector + 5461;
    if (t % 40 == 0) { for (int n = 0; n < 8; n++) lfsr = (lfsr >> 1) ^ (-(lfsr & 1) & 0xB400u); target = ((i32)(lfsr & 1023) * 5 / 4 - 256) * cfg.level >> 10; if (t / 4800 & 1) target = -target; }
    uint32_t at = t & (RING - 1);
    if (sector != last_sector && last_sector >= 0) {
      int up = (int16_t)(sector - last_sector) > 0; uint32_t e = e_in; edge[e & 7].at = t; edge[e & 7].angle = up ? sector : last_sector; e_in = e + 1;
    }
    last_sector = sector; ring[at].ia = a; ring[at].ib = i[1] - mean;
  }
  i32 s = sine(th), c = sine(th + 0x4000), id = (a * c + b * s) >> 15, iq = (b * c - a * s) >> 15;
  i32 ed = -id, eq = target - iq;
  integ_d = clamp(integ_d + ed * cfg.ki, VMAX << 12); integ_q = clamp(integ_q + eq * cfg.ki, VMAX << 12);
  i32 vd = clamp((ed * cfg.kp + integ_d) >> 12, VMAX), vq = clamp((eq * cfg.kp + integ_q) >> 12, VMAX);
  i32 va = (vd * c - vq * s) >> 15, vb = (vd * s + vq * c) >> 15, h = (vb * 28378) >> 15, v[3] = {va, h - va / 2, -h - va / 2}, lo = v[0], hi = v[0];
  for (int p = 1; p < 3; p++) { if (v[p] < lo) lo = v[p]; if (v[p] > hi) hi = v[p]; }
  for (int p = 0; p < 3; p++) { i32 d = v[p] + 16384 - (lo + hi) / 2; duty[p] = d < 0 ? 0 : d > 32768 ? 32768 : d; }
  i32 dm = third(duty[0] + duty[1] + duty[2]); va = duty[0] - dm; vb = inv_sqrt3(duty[1] - duty[2]);         // what is really asked, after the limits
  if (!still) { uint32_t at = t & (RING - 1); ring[at].va = va + ((ua - va) * cfg.late >> 15); ring[at].vb = vb + ((ub - vb) * cfg.late >> 15); }
  ua = va; ub = vb; k++; return MID_BUSY;
}
// One period: th = angle at the reading (32 bit), w = its change per period.
static void add(i32 n, uint32_t th, i32 w) {
  i32 a0 = ring[n & (RING - 1)].ia, b0 = ring[n & (RING - 1)].ib, a1 = ring[(n + 1) & (RING - 1)].ia, b1 = ring[(n + 1) & (RING - 1)].ib;
  if (n_in == 0 || n_in == BLOCK) {                                  // both ends of a line: the change of iq
    i32 iq = ((inv_sqrt3(a0 + 2 * b0)) * sine((th >> 16) + 0x4000) - a0 * sine(th >> 16)) >> 13;
    if (n_in == BLOCK) {
      sum[1] = iq - iq0; i64 *g = G;
      for (int p = 0; p < 5; p++) { for (int q = p; q < 5; q++) *g++ += (i64)sum[p] * sum[q]; B[p] += (i64)sum[p] * sum[5]; }
      V2 += (i64)sum[5] * sum[5]; lines++; for (int p = 0; p < 6; p++) sum[p] = 0;
      n_in = 0;
    }
    iq0 = iq;
  }
  i32 pa = a0 + a1, pb = b0 + b1, pc = -pa - pb;                      // twice the mean current of the period
  if ((pa < 0 ? -pa : pa) < 2 * SMALL || (pb < 0 ? -pb : pb) < 2 * SMALL || (pc < 0 ? -pc : pc) < 2 * SMALL) { n_in = 0; for (int p = 0; p < 6; p++) sum[p] = 0; return; }
  uint32_t m = (th + w / 2) >> 16; i32 s = sine(m), c = sine(m + 0x4000), y = inv_sqrt3(pa + 2 * pb);
  i32 sa = pa > 0 ? 1024 : -1024, sb = pb > 0 ? 1024 : -1024, sc = pc > 0 ? 1024 : -1024, sm = third(sa + sb + sc);
  i32 iq = (y * c - pa * s) >> 15, id = (pa * c + y * s) >> 15;
  sum[0] += iq; sum[2] += w >> 10; sum[3] += (inv_sqrt3(sb - sc) * c - (sa - sm) * s) >> 15; sum[4] += ((w >> 10) * id) >> 12;
  sum[5] += (ring[n & (RING - 1)].vb * c - ring[n & (RING - 1)].va * s) >> 15; n_in++;
}
void mid_poll(void) {
  while (e_in - e_out >= 2) {
    i32 from = edge[e_out & 7].at, to = edge[(e_out + 1) & 7].at, dt = to - from; int16_t step = edge[(e_out + 1) & 7].angle - edge[e_out & 7].angle;
    uint32_t th = (uint32_t)edge[e_out & 7].angle << 16; e_out++;
    if (dt >= SLOW || (step < 7000 && step > -7000) || step > 15000 || step < -15000) { n_in = 0; for (int p = 0; p < 6; p++) sum[p] = 0; dt_prev = 0; continue; }
    i32 w = (i32)step * 65536 / dt, dw = dt_prev ? (w - w_prev) / ((dt + dt_prev) / 2) : 0; w_prev = w; dt_prev = dt;
    th += w / 2; i32 now = w - dw * (dt / 2);                         // speed: straight line; angle: even steps between the two edges
    for (i32 n = from; n < to; n++) { add(n, th, now); th += w; now += dw; }
  }
}
int mid_finish(float vbus, float ts, mid_result *r) {
  float m[5][6], volt = vbus / 32768.f; if (lines < 100 || st_i[1] == st_i[0]) return MID_FAILED;
  float half = st_n / 2; r->r = (float)(st_v[1] - st_v[0]) / (float)(st_i[1] - st_i[0]) * volt * 512.f;
  r->dead = ((float)st_v[1] / half * volt - r->r * (float)st_i[1] / half / 512.f) * .75f / vbus * ts;
  i64 *g = G; G[5] -= (i64)lines * cfg.noise * 16 * 4 / 3;           // noise of the readings taken out of the square of the current change
  float size[5]; { int at = 0; for (int p = 0; p < 5; p++) { size[p] = G[at] > 0 ? 1.f / __builtin_sqrtf((float)G[at]) : 0; at += 5 - p; } }
  for (int p = 0; p < 5; p++) { for (int q = p; q < 5; q++) m[p][q] = m[q][p] = (float)*g++ * size[p] * size[q]; m[p][5] = (float)B[p] * size[p]; }
  for (int p = 0; p < 5; p++) {                                       // plain elimination
    if (m[p][p] < 1e-6f) return MID_FAILED;
    for (int q = 0; q < 5; q++) if (q != p) { float f = m[q][p] / m[p][p]; for (int c = p; c < 6; c++) m[q][c] -= f * m[p][c]; }
  }
  float rest = (float)V2; for (int p = 0; p < 5; p++) rest -= m[p][5] / m[p][p] * (float)B[p] * size[p];   // least squares: what is left
  r->left = rest > 0 ? __builtin_sqrtf(rest / lines) / BLOCK * volt : 0;
  // sums over 8 periods: voltage unit; iq x2 (two readings), change of iq x4, speed in 2^-22 turn per period
  r->l = m[1][5] / m[1][1] * size[1] * volt * (512.f * 4) * ts;       // V per (A / period), summed over the line
  r->flux = m[2][5] / m[2][2] * size[2] * volt * 4194304.f / 6.2831853f * ts;
  return MID_DONE;
}
