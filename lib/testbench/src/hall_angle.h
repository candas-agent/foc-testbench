#pragma once
/*
 * Angle and velocity between the hall edges (virtual bench test, not a library change): SV10..12 of HallTableSensor,
 * parameters SM<index>,<value>. All angles and velocities are electrical, rotor frame, continuous (not wrapped).
 *  10 the true state of the model: shows what a perfect angle or a perfect velocity would bring
 *  11 mechanical observer: J dw/dt = kt (iq - load) - friction, angle = integral of w; Kalman correction by each hall edge
 *     and by the limits of the sector the halls are in
 *  12 flux observer + halls: the rotor flux is the integral of u - R i - L di/dt; each hall edge corrects the angle and learns
 *     what is left of the voltage error (dead time, R); the angle stays in the sector of the halls. Velocity: TrackingFilter on it
 */
#include <SimpleFOC.h>
#include "tracking_filter.h"

double simTruth(int k);  // simfw.cpp: 0 true electrical angle [rad], 1 true electrical velocity [rad/s]

struct HallAngle {
  // SM<index>,<value>
  enum { USE_TH, USE_W, J, KT, TC, BV, S_EDGE, S_ACC, S_LOAD, R, L, FLUX, BW, T_EDGE, K_BIAS, U_LOSS, A_LOSS, MARGIN, T_MID, LIMIT, TORQUE, T_STALL, NP };
  float p[NP] = {
    1, 1,                    // 0, 1    SV10: use the true angle, the true velocity (else the edge + last sector estimate)
    0.0057f, 0.482f,         // 2, 3    SV11: inertia [kg m^2], torque constant [Nm/A]
    0.177f, 0.00289f,        // 4, 5    dry friction [Nm], viscous [Nm s/rad]
    5.0f, 100.0f, 0.1f,      // 6, 7, 8 edge error [deg sd], acceleration noise [rad/s^1.5], load random walk [A/s^0.5]
    0.19f, 0.4e-3f, 0.0214f, // 9..11   SV12: resistance [Ohm], inductance [H], flux [Wb]
    45.0f, 0.006f, 0.1f,     // 12..14  velocity filter [rad/s], time scale of the edge correction [s], share of the voltage error learned
    0.0f, 0.06f,             // 15, 16  loss of a leg left after the compensation U i / (|i| + a) [V], [A]
    8.0f, 0.5f, 0, 1, 0.2f,          // 17, 18  tolerance on the sector limits [deg], [s] without an edge before it goes back to the middle; 19 SV11, at the limit of the sector: 0 Kalman, 1 bound of the velocity, 2 brake; 20 SV12: 1 the torque
                             //          (J, KT) is given to the velocity filter, which then finds the load: no lag while accelerating;
                             // 21 SV12: [s] to learn the voltage error while the angle is held at the limit of the sector
  };
  float th = 0, w = 0;       // estimates
  float load = 0;            // SV11 [A]
  float bd = 0, bq = 0;      // SV12: voltage error learned [V]

  void reset(float mid) {
    th = mid; w = 0; load = 0; bd = bq = 0; _t = 0;
    for (auto& r : P) for (float& x : r) x = 0;
    P[0][0] = 0.1f; P[2][2] = 0.01f;
    fa = p[FLUX] * cosf(mid); fb = p[FLUX] * sinf(mid);
    _e = _a = 0; _first = true;
  }
  // one scalar measurement z of the angle, error variance r
  void measure(float z, float r) {
    float s = P[0][0] + r, k[3], h[3] = {P[0][0], P[0][1], P[0][2]}, e = z - th;
    for (int i = 0; i < 3; i++) k[i] = h[i] / s;
    th += k[0] * e; w += k[1] * e; load = _constrain(load + k[2] * e, -5.0f, 5.0f);
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) P[i][j] -= k[i] * h[j];
  }
  void mechanical(const FOCMotor& m, ABCurrent_s i, float dt, bool edge, float th_edge, float late, float lo, float hi) {
    const float pp = m.pole_pairs, b = pp * p[KT] / p[J], bf = p[BV] / p[J], tc = p[TC] / p[KT];
    const float iq = cosf(th) * i.beta - sinf(th) * i.alpha;
    // dry friction: holds the wheel as long as the rest of the torque is smaller
    float drive = iq - load, w0 = w, dw;
    if (w == 0) dw = fabsf(drive) <= tc ? 0 : b * (drive - copysignf(tc, drive)) * dt;
    else { dw = (b * (drive - copysignf(tc, w)) - bf * w) * dt; if ((w + dw) * w < 0) dw = -w; }
    w += dw; th += 0.5f * (w + w0) * dt;
    // covariance: F = [1 dt 0; 0 1 -b dt; 0 0 1]
    const float c = -b * dt;
    for (int j = 0; j < 3; j++) P[0][j] += dt * P[1][j];
    for (int j = 0; j < 3; j++) P[1][j] += c * P[2][j];
    for (int j = 0; j < 3; j++) P[j][0] += dt * P[j][1];
    for (int j = 0; j < 3; j++) P[j][1] += c * P[j][2];
    P[1][1] += p[S_ACC] * p[S_ACC] * dt; P[2][2] += p[S_LOAD] * p[S_LOAD] * dt;
    const float r = p[S_EDGE] * _PI / 180.0f;
    if (edge) measure(th_edge + w * late, r * r);
    const float g = p[MARGIN] * _PI / 180.0f;
    _t = edge ? late : _t + dt;
    if (p[LIMIT] == 0) { if (th > hi + g) measure(hi, r * r); else if (th < lo - g) measure(lo, r * r); }
    else if (p[LIMIT] == 1 && _t > 0) { const float m = (hi - lo + g) / _t; w = _constrain(w, -m, m); }  // no edge yet: not faster than that
    else if (p[LIMIT] == 2) { if ((th > hi + g && w > 0) || (th < lo - g && w < 0)) w -= w * dt / 0.01f; }
    if (th > hi + g) th = hi + g; else if (th < lo - g) th = lo - g;
  }
  void flux(const FOCMotor& m, ABCurrent_s i, float dt, bool edge, float th_edge, float late, float lo, float hi) {
    float ua = m.Ualpha, ub = m.Ubeta;
    if (p[U_LOSS] != 0) {
      const float x[3] = {i.alpha, -0.5f * i.alpha + _SQRT3_2 * i.beta, -0.5f * i.alpha - _SQRT3_2 * i.beta};
      float l[3];
      for (int k = 0; k < 3; k++) l[k] = p[U_LOSS] * x[k] / (fabsf(x[k]) + p[A_LOSS]);
      ua -= (2 * l[0] - l[1] - l[2]) / 3; ub -= (l[1] - l[2]) * _1_SQRT3;
    }
    const float c = cosf(th), s = sinf(th), F = p[FLUX];
    ua -= bd * c - bq * s; ub -= bd * s + bq * c;
    if (_first) { _ia = i.alpha; _ib = i.beta; _first = false; }
    fa += (ua - p[R] * i.alpha) * dt - p[L] * (i.alpha - _ia);
    fb += (ub - p[R] * i.beta) * dt - p[L] * (i.beta - _ib);
    _ia = i.alpha; _ib = i.beta; _t += dt;
    float now = th + TrackingFilter::wrap(atan2f(fb, fa) - th);
    const float g = p[MARGIN] * _PI / 180.0f;
    if (!edge) {
      // at the limit of the sector without an edge: the wheel does not turn, what turns the flux is a voltage error
      const float t = _constrain(now, lo - g, hi + g), x = now - t;
      if (x != 0) {
        const float n = sqrtf(fa * fa + fb * fb);
        fa = n * cosf(t); fb = n * sinf(t); now = t;
        if (p[T_STALL] > 0) bq = _constrain(bq + F * x / p[T_STALL], -0.3f, 0.3f);
      }
    }
    _pll(now - th, dt, p[TORQUE] != 0 ? m.pole_pairs * p[KT] / p[J] * (i.beta * c - i.alpha * s) : 0);
    th = now;
    if (edge) {
      const float z = th_edge + w * late;
      // error of the flux seen in the rotor frame, per second since the last edge = voltage error not known yet
      const float cz = cosf(z), sz = sinf(z), ed = fa * cz + fb * sz - F, eq = fb * cz - fa * sz;
      const float ke = _t / (_t + p[T_EDGE]);
      if (_t < p[T_MID]) {
        bd = _constrain(bd + p[K_BIAS] * ke * ed / _t, -0.3f, 0.3f);
        bq = _constrain(bq + p[K_BIAS] * ke * eq / _t, -0.3f, 0.3f);
      }
      fa += ke * (F * cz - fa); fb += ke * (F * sz - fb);
      th += TrackingFilter::wrap(atan2f(fb, fa) - th);
      _t = 0;
    }
    // no edge for long: the error adds up, back to the middle of the sector
    if (_t > p[T_MID]) { const float mid = 0.5f * (lo + hi), k = dt / p[T_MID]; fa += k * (F * cosf(mid) - fa); fb += k * (F * sinf(mid) - fb); th += TrackingFilter::wrap(atan2f(fb, fa) - th); }
    const float t = _constrain(th, lo - g, hi + g);
    if (t != th) { const float n = sqrtf(fa * fa + fb * fb); th = t; fa = n * cosf(t); fb = n * sinf(t); }
  }
 private:
  float P[3][3] = {{0}};
  float fa = 0, fb = 0, _ia = 0, _ib = 0, _t = 0;
  bool _first = true;
  float _e = 0, _a = 0;
  // velocity from the movement of the angle (corrections of the angle by the halls are not a movement): loop on the error _e,
  // with acc [rad/s^2] of the torque and _a (the rest: friction, load) as the third state
  void _pll(float moved, float dt, float acc) {
    const float n = p[BW];
    _e += moved - w * dt;
    if (p[TORQUE] != 0) {
      const float e = _e;
      w += (acc + _a + 3 * n * n * e) * dt;
      _a += n * n * n * e * dt;
      _e -= 3 * n * dt * e;
    } else {
      w += n * n * _e * dt;
      _e -= 2 * n * dt * _e;
    }
  }
};
