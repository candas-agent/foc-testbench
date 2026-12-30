#pragma once

#include <SimpleFOC.h>

/**
 * Cogging torque of a motor with an angle sensor (encoder or magnetic), found in one slow turn, then compensated.
 * Trial, simulation only (Candas1/simplefoc-work#139).
 *
 * The motor turns with the usual velocity loop, at `speed`. KV_rating and inertia must be set (MotorCharacteriser).
 *
 *   CoggingMeter cogging(motor);
 *   cogging.start();
 *   loop: motor.loopFOC(); motor.move(cogging.running ? cogging.speed : target); cogging.update();
 *         motor.feed_forward_current.q = cogging.compensation();
 *
 * How it works
 *   1. Torque that the current does not explain:   inertia x acceleration - torque per ampere x iq = cogging - friction.
 *      Every signal goes through the same short smoothing filter, and the acceleration is the second difference of the
 *      angle, included in the filter.
 *   2. Its mean in each of 128 parts of the turn. Friction is then the mean of the 128 values.
 *   3. Size of each possible wave, 1 to 48 per turn. Over a whole turn the waves do not influence each other, so each one
 *      is a simple sum: no matrix. What the smoothing took from it is known and given back.
 *   4. Only the waves that count are kept (sparse, as SINDy).
 */
class CoggingMeter {
 public:
  explicit CoggingMeter(FOCMotor& motor) : motor(motor) {}

  float speed = 8;         //!< of the measurement, mechanical [rad/s]
  float friction = 0;      //!< at this speed [N.m]
  bool running = false;
  int found = 0;           //!< number of waves kept
  struct Wave {
    int per_turn;
    float cosine, sine;    // [N.m]
  } wave[6];

  void start() {
    memset(sum, 0, sizeof sum);
    memset(count, 0, sizeof count);
    per_amp = 1.5f * 60 / (_2PI * _SQRT3 * motor.KV_rating);
    period_us = STEP_ANGLE / speed * 1e6f;
    samples = found = 0;
    current_sum = 0;
    readings = 0;
    last_us = _micros();
    running = true;
  }

  /** After loopFOC() and move(). */
  void update() {
    if (!running) return;
    current_sum += motor.current.q;
    readings++;
    if (_micros() - last_us < period_us) return;
    last_us += period_us;
    const int now = samples++ % TAPS;
    angle[now] = motor.sensor_direction * motor.sensor->getAngle();
    current[now] = current_sum / readings;
    current_sum = 0;
    readings = 0;
    if (samples * period_us < 300000) {  // the speed settles
      first_angle = angle[now];
      return;
    }
    addTorque(now);
    if (fabsf(angle[now] - first_angle) > _2PI * 1.02f) {
      solve();
      running = false;
    }
  }

  /** Cogging torque at the present angle [N.m]. */
  float torque() const {
    const float at = motor.sensor_direction * motor.sensor->getMechanicalAngle();
    float total = 0;
    for (int i = 0; i < found; i++) {
      const float a = _normalizeAngle(wave[i].per_turn * at);
      total += wave[i].cosine * _cos(a) + wave[i].sine * _sin(a);
    }
    return total;
  }

  /** Current that cancels it, for motor.feed_forward_current.q [A]. */
  float compensation() const { return found ? -torque() / per_amp : 0; }

 private:
  static const int PARTS = 128;     // of the turn
  static const int MOST = 48;       // waves per turn looked for
  static const int HALF = 5;        // the filter covers +- 5 samples
  static const int TAPS = 2 * HALF + 1;
  static constexpr float STEP_ANGLE = .008f;  // angle between two samples: the filter covers 0.08 rad at any speed

  // Smoothing filter (1 - (h / 5)^2)^4, sum 1, and its second difference
  static float smoothing(int h) {
    if (h < 0) h = -h;
    static const float value[HALF + 1] = {.246089f, .209015f, .122521f, .041287f, .004133f, 0};
    return h > HALF ? 0 : value[h];
  }

  void addTorque(int now) {
    float amps = 0, acceleration = 0;
    const float middle = angle[(now + TAPS - HALF) % TAPS];
    for (int h = 0; h < TAPS; h++) {  // h samples ago
      const int at = (now + TAPS - h) % TAPS;
      const int from_middle = h - HALF;
      amps += smoothing(from_middle) * current[at];
      acceleration += (smoothing(from_middle - 1) - 2 * smoothing(from_middle) + smoothing(from_middle + 1)) * (angle[at] - middle);
    }
    acceleration /= period_us * 1e-6f * (period_us * 1e-6f);
    const int part = (int)(_normalizeAngle(middle) * PARTS / _2PI) % PARTS;
    if (count[part] == 255) return;  // stopped there
    sum[part] += motor.inertia * acceleration - per_amp * amps;
    count[part]++;
  }

  void solve() {
    float mean = 0;
    for (int p = 0; p < PARTS; p++) {
      sum[p] = count[p] ? sum[p] / count[p] : sum[(p + PARTS - 1) % PARTS];  // an empty part: as the one before
      mean += sum[p] / PARTS;
    }
    friction = -mean;

    // the waves, largest first; 0 when what is left is noise
    float noise = 0, largest = 0;
    Wave best[6] = {};
    for (int k = 1; k <= MOST; k++) {
      Wave w = {k, 0, 0};
      for (int p = 0; p < PARTS; p++) {
        const float a = _normalizeAngle(k * (p + .5f) * _2PI / PARTS);
        w.cosine += 2 * sum[p] * _cos(a) / PARTS;
        w.sine += 2 * sum[p] * _sin(a) / PARTS;
      }
      float passed = 0;  // part of the wave that the filter let through, then the mean over a part of the turn
      for (int h = -HALF; h <= HALF; h++) passed += smoothing(h) * _cos(_normalizeAngle(k * h * STEP_ANGLE + _2PI));
      const float x = k * _PI / PARTS;
      passed *= 1 - x * x / 6 * (1 - x * x / 20);
      w.cosine /= passed;
      w.sine /= passed;
      noise += size2(w);
      for (int i = 0; i < 6; i++)
        if (size2(w) > size2(best[i])) {
          Wave other = best[i];
          best[i] = w;
          w = other;
        }
    }
    largest = size2(best[0]);
    for (const Wave& w : best) noise -= size2(w);
    noise = max(noise, 0.f) / (MOST - 6);  // mean square of the waves that are not among the 6 largest
    for (const Wave& w : best)
      if (size2(w) > .12f * .12f * largest && size2(w) > 16 * noise) wave[found++] = w;
  }

  static float size2(const Wave& w) { return w.cosine * w.cosine + w.sine * w.sine; }

  FOCMotor& motor;
  float per_amp = 0;  // torque per ampere [N.m/A]
  uint32_t period_us, last_us;
  long samples;
  float current_sum;
  int readings;
  float first_angle;
  float angle[TAPS], current[TAPS];
  float sum[PARTS];
  uint8_t count[PARTS];
};
