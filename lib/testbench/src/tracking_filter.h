#pragma once
/*
 * Angle tracking filter (virtual bench test, not a library change): a loop that follows a noisy angle and gives a smooth
 * angle and a velocity, second order, no lag at constant speed. After Jarzebowicz, Cisek, Opalinski, "Angle Tracking
 * Observer for Filtering Rotor Position Estimates in Sensorless Electric Drives", doi 10.5755/j01.eie.22.5.16341.
 * Their two sums with the same gain k are bw = k, zeta = 0.5 here.
 * Lag while accelerating: acceleration / bw^2.
 */
#include <math.h>

struct TrackingFilter {
  float bw = 100.0f;    // [rad/s] natural frequency of the loop
  float zeta = 0.5f;    // damping
  float k_w = 0;        // [-] > 0: natural frequency = k_w x |velocity|, never below bw (errors at multiples of the electrical frequency)
  float th = 0, w = 0;  // estimates: angle [rad, -pi..pi], velocity [rad/s]
  static float wrap(float a) { return a - 2.0f * (float)M_PI * roundf(a / (2.0f * (float)M_PI)); }
  void reset(float angle, float vel = 0) { th = wrap(angle); w = vel; }
  // free run over dt, without measurement
  void predict(float dt) { th = wrap(th + w * dt); }
  // correction from an angle error [rad] seen for a time T [s]; the gains stay in the stable range on a long T
  void correct(float e, float T) {
    float n = k_w * fabsf(w);
    if (n < bw) n = bw;
    float a = 2.0f * zeta * n * T, b = n * n * T;
    if (a > 1.0f) a = 1.0f;
    if (b * T > a * a) b = a * a / T;
    th = wrap(th + a * e);
    w += b * e;
  }
  void update(float angle, float dt) {
    predict(dt);
    correct(wrap(angle - th), dt);
  }
};
