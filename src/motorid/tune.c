#include "tune.h"
void tune(const tune_config *c, tune_result *r) {
  // Current: the zero of the PI on the pole R / L. The bandwidth is what the delays allow: 1.5 loop (calculation, PWM) and the filter, one loop: 35 degrees lost.
  float w = .25f / c->loop; if (w > 3000) w = 3000;                  // above 500 Hz: only noise
  r->current_bandwidth = w; r->current.p = c->l * w; r->current.i = c->r * w; r->current.tf = c->loop;
  // Speed: symmetrical optimum. Delays: current loop, filter, sampling, and with a sensor that has few steps the time between two of them.
  float kt = 1.5f * c->pole_pairs * c->flux, tf = c->steps > 0 ? .01f : .005f, wait = c->steps > 0 ? 6.2832f / c->steps / c->slowest : 0;
  float delay = 1 / w + tf + 1.5f * c->outer + wait; const float a = 2.5f;
  r->velocity.tf = tf; r->velocity.p = c->inertia / (kt * a * delay); r->velocity.i = r->velocity.p / (a * a * delay); r->velocity_bandwidth = 1 / (a * delay);
}
