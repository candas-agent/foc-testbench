// simplefoc/Arduino-FOC#529 check (_sign as __builtin_signbit): compute only, no driver, no motor.
// Prints _sign() of a few values and replays the open-loop angle step of FOCMotor::angleOpenloop()
// as used by FOCMotor::absoluteZeroSearch() (target 1.5*2PI, stop at 2PI), with a fixed Ts.
// Envs sign529_dev / sign529_pr: same sketch, SimpleFOC dev vs the PR head. Output on Serial (ESC1: ST-Link VCP).
#include <Arduino.h>
#include "common/foc_utils.h"

// volatile: the compiler must compute _sign at run time, on the target
volatile float values_f[] = {-2.5f, -0.1f, -0.0f, 0.0f, 0.1f, 2.5f};
volatile double values_d[] = {-2.5, 0.1};
volatile float velocity_index_search = 1.0f;  // FOCMotor default (rad/s)
volatile float Ts = 1e-3f;                     // fixed sample time (1 ms)

// angleOpenloop() angle step, copied from FOCMotor.cpp (dev and PR 529 are the same here)
static float openloopStep(float shaft_angle, float target_angle, float velocity_limit) {
  if (abs(target_angle - shaft_angle) > abs(velocity_limit * Ts)) {
    shaft_angle += _sign(target_angle - shaft_angle) * abs(velocity_limit) * Ts;
  } else {
    shaft_angle = target_angle;
  }
  return shaft_angle;
}

// absoluteZeroSearch(): from 0 towards 1.5*2PI until 2PI (no index found), at most max_steps
static void indexSearch(float target, long max_steps) {
  float shaft_angle = 0;
  long steps = 0;
  while (shaft_angle < _2PI && shaft_angle > -_2PI && steps < max_steps) {
    shaft_angle = openloopStep(shaft_angle, target, velocity_index_search);
    steps++;
  }
  Serial.print("  target ");
  Serial.print(target, 3);
  Serial.print(": steps ");
  Serial.print(steps);
  Serial.print(", shaft_angle ");
  Serial.println(shaft_angle, 4);
}

void setup() {
  Serial.begin(115200);
}

void loop() {
  Serial.println("--- sign529 " SIGN529_LIB);
  for (unsigned i = 0; i < sizeof(values_f) / sizeof(values_f[0]); i++) {
    float v = values_f[i];
    Serial.print("  _sign(float ");
    Serial.print(v, 2);
    Serial.print(") = ");
    Serial.println((long)_sign(v));
  }
  for (unsigned i = 0; i < sizeof(values_d) / sizeof(values_d[0]); i++) {
    double v = values_d[i];
    Serial.print("  _sign(double ");
    Serial.print(v, 2);
    Serial.print(") = ");
    Serial.println((long)_sign(v));
  }
  // index search: 2PI at 1 rad/s and 1 ms = 6284 steps expected; stop at 20000
  indexSearch(1.5f * _2PI, 20000);
  // position open loop towards a negative target
  indexSearch(-1.5f * _2PI, 20000);
  delay(2000);
}
