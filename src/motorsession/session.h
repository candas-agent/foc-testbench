// Bench session of Candas1/simplefoc-work#139: the motor measured by MotorCharacteriser on a real board, then the values used.
// The same file runs on the boards (esc1.h, phoque2.h) and on the simulated ones (test_native/motorid/session). Before it: motor, driver,
// current_sense objects, the limits of the board (limits_*.h), and busVolts(), sensorSeen(), useSensor(), boardFault(), boardCommand().
//
// Nothing moves before "GO". Then the steps follow each other, each one only if the one before succeeded. The motor is stopped,
// and stays off until a new "GO", by: "X", no "." from the PC for 0.5 s, the current, the bus voltage, the speed, a step too long.
// Two parts cannot be stopped on the way, their current is limited by the voltage alone: ALIGN_VOLTS / resistance (see limits_*.h).
#pragma once
#include "utilities/motorcharacteriser/MotorCharacteriser.h"

const float HEARTBEAT = .5f;       // [s]
const float PAUSE = 1.5f;          // [s], motor off before each step: the motor stops, it must not turn when the measurement starts

enum Task : uint8_t { IDLE, CHECK, ZERO, MEASURE_1, MEASURE_2, MEASURE_LOW, OLD_MEASURE, ALIGN_HALLS, MEASURE_HALLS, SLOW_PLAIN,
                      SLOW_COMPENSATED, SPEED, LINK_ENCODER, MEASURE_ENCODER_1, MEASURE_ENCODER_2, FINISHED };
const char* const NAMES[] = {"idle", "check", "zero", "measure1", "measure2", "measure_low", "old_measure", "align_halls", "measure_halls",
                             "slow_plain", "slow_compensated", "speed", "link_encoder", "measure_encoder1", "measure_encoder2", "finished"};
const float LONGEST[] = {0, 5, 5, 70, 70, 70, 35, 25, 70, 14, 14, 14, 5, 70, 70, 0};  // [s], pause included

MotorCharacteriser meter(motor);
Task task = IDLE;
bool sensor_seen = false, begun = false;
uint32_t task_from_ms, last_beat_ms;
uint32_t work_sum, work_max, late, steps;   // time of the calculation of a step [us]
float bus_low, bus_high, peak_amps;
struct Mean { float n = 0, sum = 0, squares = 0; void add(float x) { n++; sum += x; squares += x * x; }
  float mean() const { return n ? sum / n : 0; } float sd() const { return n ? sqrtf(max(0.f, squares / n - mean() * mean())) : 0; } };
Mean mean_a, mean_b, mean_c, mean_bus, mean_q, mean_d, mean_speed;
float goal, top_speed, settled_ms;

void value(const char* name, float x, int digits = 5) { Serial.print(' '); Serial.print(name); Serial.print('='); Serial.print(x, digits); }

// the board may measure two phases only: the third is minus their sum
PhaseCurrent_s phaseCurrents() {
  PhaseCurrent_s now = current_sense.getPhaseCurrents();
  if (!_isset(current_sense.pinA)) now.a = -now.b - now.c;
  return now;
}

void motorOff() { motor.target = 0; motor.disable(); }

void stopAll(const char* cause) {
  motorOff();
  Serial.print("STOP "); Serial.print(NAMES[task]); Serial.print(" cause="); Serial.print(cause);
  value("bus_low", bus_low, 2); value("bus_high", bus_high, 2); value("peak", peak_amps, 2); Serial.println();
  task = IDLE;
}

void startTask(Task next) {
  task = next;
  begun = false;
  Serial.print("BEGIN "); Serial.println(NAMES[task]);
  Serial.flush();
  task_from_ms = last_beat_ms = millis();
  work_sum = work_max = late = steps = 0;
  bus_low = 1000; bus_high = peak_amps = 0;
  mean_a = mean_b = mean_c = mean_bus = mean_q = mean_d = mean_speed = Mean();
  top_speed = settled_ms = 0;
}

void done() { motorOff(); Serial.print("DONE "); Serial.print(NAMES[task]); }
void timing() { value("us", steps ? (float)work_sum / steps : 0, 1); value("us_max", work_max, 0); value("late", late, 0); value("bus_low", bus_low, 2); value("bus_high", bus_high, 2); value("peak", peak_amps, 2); }

Task following(Task now) {
  if (now == MEASURE_LOW && !LIBRARY_STEPS) return sensor_seen ? LINK_ENCODER : FINISHED;
  if (now == SPEED || (now == OLD_MEASURE && !sensor_seen)) return FINISHED;
  return (Task)(now + 1);
}
void nextTask() {
  Serial.println();
  const Task next = following(task);
  if (next != FINISHED) return startTask(next);
  Serial.println("FINISHED");
  task = IDLE;
}

// ---- The measurement: returns when it is over ----
void measure(float limit) {
  if (!begun) {
    begun = true;
    motor.torque_controller = TorqueControlType::voltage;
    meter.start(PERIODS / (float)motor.driver->pwm_frequency, limit);
  }
  if (meter.step()) return;
  if (meter.stage != MotorCharacteriser::DONE) {
    Serial.print("REASON "); Serial.println(meter.reason());
    return stopAll("refused");
  }
  done();
  value("R", meter.phase_resistance); value("R_margin", meter.phase_resistance_margin); value("Ld", meter.axis_inductance.d * 1e3f); value("Ld_margin", meter.axis_inductance_margin.d * 1e3f);
  value("Lq", meter.axis_inductance.q * 1e3f); value("Lq_margin", meter.axis_inductance_margin.q * 1e3f); value("KV", motor.KV_rating, 3);
  value("KV_margin", meter.flux_linkage_margin / meter.flux_linkage * motor.KV_rating, 3); value("J", meter.inertia, 8); value("J_margin", meter.inertia_margin, 8);
  value("dry", meter.dry_friction, 4); value("dry_margin", meter.dry_friction_margin, 4); value("viscous", meter.viscous_friction, 5); value("viscous_margin", meter.viscous_friction_margin, 5);
  value("dead", meter.deadtime_voltage, 4); value("knee", meter.deadtime_threshold, 3); value("seconds", meter.seconds, 2); value("tries", meter.tries, 0);
  if (_isset(meter.zero_shift)) { value("zero_deg", meter.zero_shift * 57.29578f, 2); value("sensor_us", meter.sensor_lag * 1e6f, 0); }
  timing();
  if (!(meter.phase_resistance > R_LOW && meter.phase_resistance < R_HIGH && motor.KV_rating > KV_LOW && motor.KV_rating < KV_HIGH)) {
    Serial.println();
    return stopAll("values_far_from_this_motor");
  }
  motor.inertia = meter.inertia;
  nextTask();
}

// ---- Speed control with the Halls ----
void startSpeedControl(bool compensated) {
  begun = true;
  motor.controller = MotionControlType::velocity;
  motor.torque_controller = TorqueControlType::foc_current;
  motor.motion_downsample = 0;
  motor.LPF_velocity.Tf = .005f;
  motor.tuneCurrentController(200);
  motor.updateCurrentLimit(SPEED_AMPS);
  motor.deadtime_compensation = compensated ? meter.deadtime_voltage : 0;
  motor.deadtime_comp_threshold = meter.deadtime_threshold;
  // the Halls give one angle per 4 degrees of the wheel: at 2 rad/s, 28 times per second. The gains must stay far below that
  motor.tuneVelocityController(SENSOR_BANDWIDTH);
  motor.target = 0;
  motor.enable();
}

// the same slow turn without, then with the compensation of the dead time: ripple of the current and of the speed
void slowTurn(bool compensated) {
  if (!begun) startSpeedControl(compensated);
  const float t = (millis() - task_from_ms) * 1e-3f - PAUSE;
  motor.loopFOC();
  motor.move(2);
  if (t > 2) { mean_q.add(motor.current.q); mean_d.add(motor.current.d); mean_speed.add(motor.shaft_velocity); }
  if (t < 8) return;
  done();
  value("iq", mean_q.mean(), 4); value("iq_sd", mean_q.sd(), 4); value("id_sd", mean_d.sd(), 4); value("speed", mean_speed.mean(), 3); value("speed_sd", mean_speed.sd(), 4);
  timing();
  if (fabsf(mean_speed.mean() - 2) > .5f) { Serial.println(); return stopAll("speed_not_held"); }
  nextTask();
}

// from rest to 3 rad/s, then the motor is switched off, not braked. Not with the default gains of the library: on the simulated board
// they overshoot by 70 %, the wheel is braked, and the bus voltage reaches its limit
void speedStep() {
  if (!begun) startSpeedControl(true);
  const float t = (millis() - task_from_ms) * 1e-3f - PAUSE;
  goal = t < .5f ? 0 : 3;
  motor.loopFOC();
  motor.move(goal);
  if (goal > 0) {
    top_speed = max(top_speed, motor.shaft_velocity);
    if (fabsf(motor.shaft_velocity - goal) > .3f) settled_ms = (t - .5f) * 1000;
    if (t > 3) mean_speed.add(motor.shaft_velocity);
  }
  if (t < 6) return;
  done();
  value("P", motor.PID_velocity.P, 4); value("I", motor.PID_velocity.I, 3); value("settled_ms", settled_ms, 0); value("overshoot", (top_speed / 3 - 1) * 100, 1);
  value("speed", mean_speed.mean(), 3); value("speed_sd", mean_speed.sd(), 4);
  timing();
  if (fabsf(mean_speed.mean() - 3) > .75f) { Serial.println(); return stopAll("speed_not_held"); }
  nextTask();
}

// ---- One step of the task in progress ----
void work() {
  const float t = (millis() - task_from_ms) * 1e-3f - PAUSE;
  if (t < 0) return;
  switch (task) {
    case CHECK:  // motor off
      mean_bus.add(busVolts());
      if (t < 1) return;
      sensor_seen = sensorSeen();
      Serial.print("DONE check"); value("bus", mean_bus.mean(), 2); value("sensor", sensor_seen, 0);
      if (mean_bus.mean() < BUS_MIN || mean_bus.mean() > BUS_MAX_START) { Serial.println(); return stopAll("supply_not_12V"); }
      // the measurement follows the real supply voltage
      motor.driver->voltage_power_supply = mean_bus.mean();
      return nextTask();

    case ZERO: {  // outputs on, no voltage: no current expected
      if (!begun) { begun = true; motor.enable(); motor.setPhaseVoltage(0, 0, 0); }
      const PhaseCurrent_s now = phaseCurrents();
      if (t > .3f) { mean_a.add(now.a); mean_b.add(now.b); mean_c.add(now.c); }
      if (t < 1.5f) return;
      done();
      value("a", mean_a.mean(), 4); value("b", mean_b.mean(), 4); value("c", mean_c.mean(), 4);
      value("noise_a", mean_a.sd(), 4); value("noise_b", mean_b.sd(), 4); value("noise_c", mean_c.sd(), 4);
      timing();
      if (max(fabsf(mean_a.mean()), max(fabsf(mean_b.mean()), fabsf(mean_c.mean()))) > .3f) { Serial.println(); return stopAll("current_at_0V"); }
      return nextTask();
    }
    case MEASURE_1:
    case MEASURE_2: return measure(LIMIT_AMPS);
    case MEASURE_LOW: return measure(LOW_LIMIT_AMPS);

    case ALIGN_HALLS: {  // blocking: initFOC() of the library, current limited by ALIGN_VOLTS alone
      useSensor();
      motor.enable();
      const int found = motor.initFOC();
      if (!found) return stopAll("alignment");
      done(); value("zero", motor.zero_electric_angle, 4); value("direction", motor.sensor_direction, 0);
      return nextTask();
    }
    case LINK_ENCODER: {  // zero and direction already known: nothing moves
      useSensor();
      if (!motor.initFOC()) return stopAll("alignment");
      done(); value("zero", motor.zero_electric_angle, 4); value("direction", motor.sensor_direction, 0);
      return nextTask();
    }
    case MEASURE_HALLS:
    case MEASURE_ENCODER_1:
    case MEASURE_ENCODER_2: return measure(LIMIT_AMPS);
    case SLOW_PLAIN: return slowTurn(false);
    case SLOW_COMPENSATED: return slowTurn(true);
    case SPEED: return speedStep();

    case OLD_MEASURE: {  // blocking: characteriseMotor() of the library, current limited by ALIGN_VOLTS alone
      motor.deadtime_compensation = 0;
      motor.enable();
      const int code = motor.characteriseMotor(ALIGN_VOLTS);
      done(); value("code", code, 0); value("R", motor.phase_resistance); value("Ld", motor.axis_inductance.d * 1e3f); value("Lq", motor.axis_inductance.q * 1e3f);
      motor.phase_resistance = meter.phase_resistance; motor.axis_inductance = meter.axis_inductance;  // the next steps use the values of the meter
      return nextTask();
    }
    default: return;
  }
}

bool blocking() { return task == ALIGN_HALLS || task == OLD_MEASURE; }

// over 10 ms, for the speed limit. Not getVelocity(): it keeps its own times, and the measurement uses it
float encoderSpeed() {
  static uint32_t from_us = 0;
  static float angle_before = 0, speed = 0;
  const float seconds = (_micros() - from_us) * 1e-6f;
  if (seconds < .01f) return speed;
  const bool first = seconds > .02f;  // of the step. The sensor was not read while the motor was off: its last angle is old
  if (first) motor.sensor->update();
  const float angle = motor.sensor->getAngle();
  speed = first ? 0 : (angle - angle_before) / seconds;
  angle_before = angle;
  from_us = _micros();
  return speed;
}

void protect() {
  if (task == IDLE) return;
  const float bus = busVolts();
  bus_low = min(bus_low, bus); bus_high = max(bus_high, bus);
  if (boardFault()) return stopAll("driver_fault");
  if (motor.enabled) {
    const PhaseCurrent_s now = phaseCurrents();
    const float amps = max(fabsf(now.a), max(fabsf(now.b), fabsf(now.c)));
    peak_amps = max(peak_amps, amps);
    if (amps > CUT_AMPS) return stopAll("current");
    if (bus > BUS_HIGH) return stopAll("bus_too_high");
    if (bus < BUS_LOW) return stopAll("bus_too_low");
    const float speed = task >= MEASURE_ENCODER_1 ? encoderSpeed() : task >= SLOW_PLAIN ? motor.shaft_velocity : 0;
    if (motor.sensor && fabsf(speed) > MAX_SPEED) return stopAll("speed");
  }
  if (millis() - last_beat_ms > HEARTBEAT * 1000) return stopAll("no_heartbeat");
  if (millis() - task_from_ms > LONGEST[task] * 1000) return stopAll("too_long");
}

void readPC() {
  static char word[8];
  static uint8_t length = 0;
  while (Serial.available()) {
    const char c = Serial.read();
    if (c == '.') { last_beat_ms = millis(); continue; }
    if (c == 'X') { motorOff(); if (task != IDLE) stopAll("asked"); length = 0; continue; }
    if (c == '\r') continue;
    if (c != '\n') { if (length < sizeof word - 1) word[length++] = c; continue; }
    word[length] = 0; length = 0;
    if (!strcmp(word, "GO") && task == IDLE) startTask(CHECK);
    if (task == IDLE) boardCommand(word);
    if (!strcmp(word, "?")) {
      Serial.print("SESSION 2 board="); Serial.print(BOARD); Serial.print(" task="); Serial.print(NAMES[task]); value("bus", busVolts(), 2); value("sensor", sensorSeen(), 0); value("enabled", motor.enabled, 0);
      value("limit", LIMIT_AMPS, 1); value("cut", CUT_AMPS, 1); value("align", ALIGN_VOLTS, 2); value("bus_high_limit", BUS_HIGH, 1); Serial.println();
    }
  }
}

void sessionSetup() {
  motor.voltage_sensor_align = ALIGN_VOLTS;
  motor.current_limit = LIMIT_AMPS;
  motor.controller = MotionControlType::velocity_openloop;  // no sensor for the first measurements
  motor.init();
  current_sense.skip_align = true;  // order and signs of the board known: the measurement checks them
  motor.initFOC();
  motor.disable();
  Serial.println("READY");
}

void sessionLoop() {
  static uint32_t next = 0;
  static const float step_us = PERIODS * 1e6f / motor.driver->pwm_frequency;
  readPC();
  if ((int32_t)(_micros() - next) >= 0) next = _micros();  // the first time, and after a blocking part
  while ((int32_t)(_micros() - next) < 0) {}
  next += (uint32_t)(step_us + .5f);
  const uint32_t from = _micros();
  protect();
  const Task now = task;
  work();
  if (task != now || !motor.enabled) return;
  const uint32_t took = _micros() - from;
  steps++; work_sum += took; work_max = max(work_max, took);
  if (took > step_us) late++;
}
