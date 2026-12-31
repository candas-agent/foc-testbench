#include "leg_loss.h"
#include <math.h>
#define SETTLE 8000         // the wheel turns to the new direction and stops swinging, 0.5 s
#define FIRST 3200          // before: 30 degrees before the first direction, else a wheel just opposite to it can stay there and jump later
#define DEAF 6              // periods without current loop after a leg is closed again
#define WAIT 320            // after each change of current
#define MEASURE 1600        // 0.1 s: about 1.5 mA of noise left
#define LEVELS 7
#define WAYS 12             // directions, 30 degrees apart: through two legs with the third open, then out of one leg and half into each of the two others
#define VMAX 8000           // a quarter of the bus voltage per phase
#define N 6                 // unknowns once the shape is chosen: heights of A B C, shifts of A B C
typedef int32_t i32; typedef int64_t i64;
static const int16_t level[LEVELS] = {1086, 543, 271, 138, 97, 67, 46};    // 2.12 1.06 0.53 0.27 0.19 0.13 0.09 A
static loss_config cfg;
static i32 k, integ;
static i64 sum_v; static i32 sum_i[3];
static float volt[WAYS][LEVELS]; static int16_t amp[WAYS][LEVELS][3];      // amp: 4096 per A, the current of each leg

// twice the share of the current that each leg takes, 0: leg open
static const int8_t share[WAYS][3] = {{2, -2, 0}, {2, -1, -1}, {2, 0, -2}, {1, 1, -2}, {0, 2, -2}, {-1, 2, -1}, {-2, 2, 0}, {-2, 1, 1}, {-2, 0, 2}, {-1, -1, 2}, {0, -2, 2}, {1, -2, 1}};
void loss_start(const loss_config *c) { cfg = *c; k = -FIRST; integ = 0; sum_v = 0; sum_i[0] = sum_i[1] = sum_i[2] = 0; }
int loss_period(const i32 i[3], i32 duty[3], int *open) {
  const i32 length = SETTLE + LEVELS * (WAIT + MEASURE);
  duty[0] = duty[1] = duty[2] = 0; *open = -1;
  int way = k < 0 ? WAYS - 1 : k / length; i32 t = k < 0 ? k + FIRST : k % length; if (way >= WAYS) return LOSS_DONE;
  const int8_t *u = share[way]; for (int x = 0; x < 3; x++) if (!u[x]) *open = x;
  // the node of an open leg floats: its sensor reads anything
  i32 now = 0, w = 0; int fresh = t < DEAF;
  for (int x = 0; x < 3; x++) if (u[x] && (cfg.sensed >> x & 1)) {
    if (!fresh && (i[x] > cfg.trip || i[x] < -cfg.trip)) return LOSS_TRIP;
    now += i[x] * u[x]; w += u[x] * u[x];
  }
  if (!w) return LOSS_FAILED;
  now = 2 * now / w; if (t == 0) integ = 0;
  const i32 t0 = t;                              // the first direction: current raised slowly, the wheel may be far from it
  t = k < 0 ? -1 : t - SETTLE;
  int step = t < 0 ? -1 : t / (WAIT + MEASURE);
  i32 e = fresh ? 0 : (k < 0 ? cfg.level / 16 * (t0 / (FIRST / 16)) : step < 0 ? cfg.level : level[step]) - now;
  integ += e * cfg.ki; if (integ > VMAX << 12) integ = VMAX << 12; if (integ < -(VMAX << 12)) integ = -(VMAX << 12);
  i32 v = (e * cfg.kp + integ) >> 12; v = v > VMAX ? VMAX : v < -VMAX ? -VMAX : v;
  v &= ~1; for (int x = 0; x < 3; x++) if (x != *open) duty[x] = 16384 + v / 2 * u[x];
  if (t >= 0 && t % (WAIT + MEASURE) >= WAIT) {
    sum_v += v; for (int x = 0; x < 3; x++) sum_i[x] += *open < 0 ? i[x] : now * u[x] / 2;
    if (t % (WAIT + MEASURE) == WAIT + MEASURE - 1) { 
      // two legs side by side do not take the same half: each leg by its own sensor, a leg without one by the two others
      if (*open < 0) for (int x = 0; x < 3; x++) if (!(cfg.sensed >> x & 1)) sum_i[x] = -sum_i[(x + 1) % 3] - sum_i[(x + 2) % 3];
      volt[way][step] = (float)sum_v / MEASURE / 32768.f; sum_v = 0;
      for (int x = 0; x < 3; x++) { amp[way][step][x] = (int16_t)(sum_i[x] / (MEASURE / 8)); sum_i[x] = 0; }
    }
  }
  k++; return LOSS_BUSY;
}
// least squares for a given shape = half currents of the two signs, height for i < 0 / height for i > 0: the unknowns in x, returns the sum of the squares left
static float fit(float vbus, const float shape[3], float x[N], int *used) {
  float m[N][N + 1], right[N], yy = 0; *used = 0;
  for (int r = 0; r < N; r++) for (int c = 0; c <= N; c++) m[r][c] = r == c && r >= 3 ? 1e-3f : 0;   // one shift common to the three legs changes nothing: held at 0
  for (int way = 0; way < WAYS; way++) for (int l = 0; l < LEVELS; l++) {
    if (l == LEVELS - 1 && share[way][0] && share[way][1] && share[way][2]) continue;   // 0.045 A in two of the legs: the formula does not follow the loss there
    float f[N], y = 0;                 // power of the way for 1 A
    for (int p = 0; p < 3; p++) {
      const float u = share[way][p] * .5f, i = amp[way][l][p] / 4096.f; const int s = i < 0;
      y += u * (u * volt[way][l] * vbus - cfg.r[p] * i);
      f[p] = u != 0 ? u * i / (fabsf(i) + shape[s]) * (s ? shape[2] : 1) : 0; f[3 + p] = u;
    }
    for (int a = 0; a < N; a++) { for (int b = 0; b < N; b++) m[a][b] += f[a] * f[b]; m[a][N] += f[a] * y; }
    yy += y * y; ++*used;
  }
  for (int r = 0; r < N; r++) right[r] = m[r][N];
  for (int c = 0; c < N; c++) for (int r = 0; r < N; r++) if (r != c) { const float q = m[r][c] / m[c][c]; for (int z = c; z <= N; z++) m[r][z] -= q * m[c][z]; }
  for (int r = 0; r < N; r++) { x[r] = m[r][N] / m[r][r]; yy -= x[r] * right[r]; }
  return yy;
}
int loss_finish(float vbus, loss_result *r) {
  static const float low[3] = {.005f, .005f, .4f}, high[3] = {1, 2, 2.5f};
  if (k < WAYS * (SETTLE + LEVELS * (WAIT + MEASURE))) return LOSS_FAILED;
  int used; float h[3] = {.05f, .3f, 1}, x[N], best = fit(vbus, h, x, &used), factor = 1.6f;
  for (int turns = 0; factor > 1.01f && turns < 60; turns++) {   // each value in turn, up or down, then smaller and smaller steps
    int moved = 0;
    for (int s = 0; s < 3; s++) for (int up = 0; up < 2; up++) {
      float t[3] = {h[0], h[1], h[2]}, y[N]; t[s] *= up ? factor : 1 / factor; if (t[s] < low[s] || t[s] > high[s]) continue;
      const float q = fit(vbus, t, y, &used); if (q < best) { best = q; h[s] = t[s]; moved = 1; break; }
    }
    if (!moved) factor = sqrtf(factor);
  }
  best = fit(vbus, h, x, &used); const float mean = (x[3] + x[4] + x[5]) / 3;
  r->half[0] = h[0]; r->half[1] = h[1]; r->ratio = h[2]; r->rms = sqrtf(best > 0 ? best / used : 0);
  for (int p = 0; p < 3; p++) { r->height[p] = x[p]; r->shift[p] = x[3 + p] - mean; if (!(x[p] > 0)) return LOSS_FAILED; }
  return LOSS_DONE;
}
