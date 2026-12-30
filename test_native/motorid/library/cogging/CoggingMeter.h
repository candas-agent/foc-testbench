#pragma once

#include <SimpleFOC.h>

// Highest number of waves per turn looked for. 48 is enough for uneven teeth or magnets (waves = slots, poles).
// The regular cogging comes slots x poles / common divisor times per turn (12N14P: 84). 96 costs 0.6 kB of RAM more
#ifndef COGGING_WAVES
#define COGGING_WAVES 48
#endif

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
 *   2. Its mean in each of 128 (or 256) parts of the turn. Friction is then the mean of these values.
 *   3. Size of each possible wave, 1 to COGGING_WAVES per turn. Over a whole turn the waves do not influence each other, so each one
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
    turned = false;
    running = true;
  }

  /** After loopFOC() and move(). */
  void update() {
    if (!running) return;
    if (turned) {
      solve();
      return;
    }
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
      finishTurn();
      turned = true;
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
  static const int MOST = COGGING_WAVES;           // waves per turn looked for
  static const int PARTS = MOST > 48 ? 256 : 128;  // of the turn
  static const int HALF = 5;        // the filter covers +- 5 samples
  static const int TAPS = 2 * HALF + 1;
  static constexpr float STEP_ANGLE = .384f / MOST;  // angle between two samples: the filter covers 0.08 rad at any speed for 48 waves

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

  void finishTurn() {
    float mean = 0;
    for (int p = 0; p < PARTS; p++) {
      sum[p] = count[p] ? sum[p] / count[p] : sum[(p + PARTS - 1) % PARTS];  // an empty part: as the one before
      mean += sum[p] / PARTS;
    }
    friction = -mean;
    memset(best, 0, sizeof best);
    noise = 0;
    trial = {1, 0, 0};
    part_done = 0;
  }

  // The motor still turns meanwhile: only 8 parts of the turn per call, so that loopFOC() is not kept waiting
  void solve() {
    for (int i = 0; i < 8; i++, part_done++) {
      const float a = _normalizeAngle(trial.per_turn * (part_done + .5f) * _2PI / PARTS);
      trial.cosine += 2 * sum[part_done] * _cos(a) / PARTS;
      trial.sine += 2 * sum[part_done] * _sin(a) / PARTS;
    }
    if (part_done < PARTS) return;

    // part of the wave that the filter let through, then the mean over a part of the turn
    const int k = trial.per_turn;
    float passed = 0;
    for (int h = -HALF; h <= HALF; h++) passed += smoothing(h) * _cos(_normalizeAngle(k * h * STEP_ANGLE + _2PI));
    const float x = k * _PI / PARTS;
    passed *= 1 - x * x / 6 * (1 - x * x / 20);
    trial.cosine /= passed;
    trial.sine /= passed;
    noise += size2(trial);
    for (Wave& w : best)  // the 6 largest, in order
      if (size2(trial) > size2(w)) {
        const Wave other = w;
        w = trial;
        trial = other;
      }
    trial = {k + 1, 0, 0};
    part_done = 0;
    if (k < MOST) return;

    // the waves that count: neither much smaller than the largest, nor of the size of those left out
    for (const Wave& w : best) noise -= size2(w);
    noise = max(noise, 0.f) / (MOST - 6);
    for (const Wave& w : best)
      if (size2(w) > .12f * .12f * size2(best[0]) && size2(w) > 16 * noise) wave[found++] = w;
    running = false;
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
  bool turned;       // the turn is done, the waves are being calculated
  Wave trial, best[6];
  float noise;
  int part_done;
};
