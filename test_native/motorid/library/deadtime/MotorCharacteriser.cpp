#include "MotorCharacteriser.h"
#include "communication/SimpleFOCDebug.h"

/*
 * How it works
 * ------------
 * One call of step() = one reading of the current, one calculation, one new voltage. The stages follow each other:
 *
 *   rotor held     REST     no voltage: offset and noise of the current sensors
 *                  RAMP     the voltage rises until the test current flows
 *                  HOLD     the rotor comes in place, along the vector
 *                  LEVELS   twelve voltage levels               -> R, dead_volts, knee
 *                  PULSES   small voltage steps on each axis    -> Ld, Lq, delay
 *   rotor turning  STILL    held again until it no longer swings
 *                  TURN     pushed forward and back             -> flux (KV), inertia, friction, error of the sensor
 *                  COAST    only if the rotor was lost: no voltage until it slowed down, then RAMP, HOLD, STILL, TURN
 *
 * The motor, in the fixed frame alpha beta, is
 *
 *   voltage sent = R i + L di/dt + back-EMF + loss in the dead time(i)                                   (1)
 *
 * and, turning,
 *
 *   inertia x acceleration = 3/2 pole_pairs (flux iq + (Ld - Lq) id iq) - dry - viscous x speed          (2)
 *
 * A stepper motor has two coils, already along alpha and beta: 1 instead of 3/2. Only that, the loss in the dead time, the
 * voltage available and the definition of KV are different.
 *
 * With the rotor held there is no back-EMF: (1) gives R, L and the loss. Turning, they are known: (1) gives the
 * back-EMF, so the flux and where the rotor is, and (2) gives the rest.
 *
 * Units: volt, ampere, second, radian. Angles and speeds are electrical unless their name says mechanical.
 */

// ---------------------------------------------------------------------------------------------------------------------
// Settings. All were chosen on simulated motors, 0.03 to 3 ohm
// ---------------------------------------------------------------------------------------------------------------------

// Part of the current limit used for the test: leaves room for the overshoots
static constexpr float COILS_ANGLE = _PI_2 / 2;    // stepper motors: of alpha, from the first coil, see fromCoils()
static constexpr float _SQRT1_2 = .70710678f;
static constexpr float TEST_PART = .6f;

// Rotor held
static constexpr float REST_TIME = .15f;           // readings without voltage [s]
static constexpr float FIRST_VOLTAGE = .002f;      // of the ramp, part of the supply voltage
static constexpr float RAMP_TIME = .12f;           // the voltage is multiplied by 2.7 in this time [s]
static constexpr float FIRST_ANGLE = 2 * _PI / 3;  // the vector starts there, so that the rotor comes gently to 0
static constexpr float FIRST_PLACE_TIME = .6f;     // to bring the rotor in place [s]
static constexpr float HOLD_TIME = .2f;            // [s]
static constexpr float LEVEL_TIME = .06f;          // one voltage level, read in its second half [s]
static constexpr float PULSE_TIME_D = .0025f;      // half a pulse along the magnets [s]
static constexpr float PULSE_TIME_Q = .00125f;     // across: shorter, this one shakes the rotor [s]
static constexpr float PULSE_PART = .25f;          // height of a pulse, part of the voltage that holds the rotor
static constexpr int HALF_PULSES = 168;            // on each axis
static constexpr int HALF_PULSES_UNUSED = 8;       // the first ones: the current is not periodic yet
static constexpr float USUAL_NOISE = .025f;        // noise / test current. Above it all the stages last longer,
static constexpr float MOST_PATIENCE = 4;          // up to this many times

// Rotor turning
static constexpr float BLOCK_TIME = .001f;       // the back-EMF is averaged over blocks of about this [s]
static constexpr float ANGLE_GAIN = .35f;        // of the tracking of the rotor, per block
static constexpr float SPEED_GAIN = .07f;        // the same, for its speed
static constexpr float SENSOR_SPEED_GAIN = .6f;  // smoothing of the speed given by the sensor
static constexpr float SWING_TIME = .04f;        // a run up or down must last longer to be followed [s]
static constexpr float SETTLING_TIME = .06f;     // after the launch: the back-EMF is weak, not used [s]
static constexpr float MAX_SPEED = 2400;         // of the test, electrical [rad/s]
static constexpr float SUPPLY_DOUBT = .12f;      // data sheets are often 5 to 10 % off
static constexpr float SENSE_DOUBT = .15f;       // the resistance changes by 0.4 % per degree, and wires add to it
static constexpr float REST_LIMIT = 6;          // for the rotor to stop before the measurement [s]
static constexpr float FREE_TIME = .3f;          // slowing down without current, at most [s]
static constexpr float FOLLOW_PART = .4f;        // of the current, when the rotor starts to be followed without sensor
static constexpr uint8_t MAX_LAUNCHES = 7;

// Windows of the least squares, in blocks
static constexpr int WINDOW = 12;  // length
static constexpr int SLOPE = 3;    // a speed is the slope over 2 x 3 blocks

// ---------------------------------------------------------------------------------------------------------------------
// Start, stop, one step
// ---------------------------------------------------------------------------------------------------------------------

bool MotorCharacteriser::run(float limit, int periods) {
  driver = linkedDriver();
  if (!driver || !motor.current_sense) {
    why = NOT_READY;
    return false;
  }
  if (periods < 1) periods = fastestPeriods();
  const float step_us = periods * 1e6f / driver->pwm_frequency;
  start(step_us * 1e-6f, limit);
  uint32_t next_step = _micros();
  float fraction = 0;  // part of a microsecond kept for the next step
  while (step()) {
    fraction += step_us;
    const uint32_t whole = (uint32_t)fraction;
    fraction -= whole;
    next_step += whole;
    while ((int32_t)(_micros() - next_step) < 0) {
    }
  }
  return at == DONE;
}

void MotorCharacteriser::start(float step_seconds, float limit) {
  current_max = _isset(limit) ? limit : motor.current_limit;
  test_current = TEST_PART * current_max;
  step_time = step_seconds;
  seconds = 0;
  tries = 0;
  current_offset = last_current = {0, 0};
  current_noise = 0;
  why = OK;
  weaker = ramp_waits = 0;
  launch_part = 1;
  longer = false;
  driver = linkedDriver();
  if (!motor.current_sense || !driver || motor.motor_status != FOCMotorStatus::motor_ready) {
    why = NOT_READY;
    at = REFUSED;
    return;
  }
  steps_per_block = max(4, (int)(pace() * BLOCK_TIME / step_time + .5f));
  block_time = steps_per_block * step_time;
  with_sensor = motor.sensor != nullptr && _isset(motor.zero_electric_angle);

  given_R = motor.phase_resistance;
  given_KV = motor.KV_rating;
  supply_scale = sense_scale = NOT_SET;

  // the measurement uses the current loop of the motor object with its own gains: keep those of the program
  saved_pid_d = motor.PID_current_d;
  saved_pid_q = motor.PID_current_q;
  saved_filter_d = motor.LPF_current_d.Tf;
  saved_filter_q = motor.LPF_current_q.Tf;
  saved_compensation = motor.deadtime_compensation;
  motor.deadtime_compensation = 0;  // the measurement needs the voltages as they are

  motor.enable();
  motor.setPhaseVoltage(0, 0, 0);
  voltage_sent = voltage_before = {0, 0};
  startRest();
}

bool MotorCharacteriser::step() {
  if (at >= DONE) return false;

  if (at == COAST) {  // the driver is off and the rotor may still turn fast: longer pause at each try
    step_count++;
    seconds += step_time;
    if (step_count * step_time > .4f * max(1, tries + ramp_waits)) {
      motor.enable();
      motor.setPhaseVoltage(0, 0, 0);
      voltage_sent = voltage_before = last_current = {0, 0};
      if (tries)
        startRamp();
      else
        startRest();
    }
    return true;
  }

  // 1. the reading
  Reading reading;
  reading.now = motor.current_sense->getABCurrents(motor.current_sense->getPhaseCurrents());
  if (kind != THREE_PHASES) reading.now = fromCoils(reading.now.alpha, reading.now.beta);
  reading.time = step_count * step_time;
  step_count++;
  seconds += step_time;
  if (at == REST) {
    if (length(reading.now.alpha, reading.now.beta) > current_max) {
      // a rotor that turns fast is short-circuited by the driver: let it slow down alone
      if (seconds > REST_LIMIT) return stop(ROTOR_TURNS);
      motor.disable();
      next(COAST);
      return true;
    }
    rest(reading.now);
    return at < DONE;
  }
  reading.now.alpha -= current_offset.alpha;
  reading.now.beta -= current_offset.beta;
  reading.size_squared = reading.now.alpha * reading.now.alpha + reading.now.beta * reading.now.beta;

  // the same without most of the noise, for the checks
  const float share = min(1.f, step_time / .005f);
  steady_current.alpha += share * (reading.now.alpha - steady_current.alpha);
  steady_current.beta += share * (reading.now.beta - steady_current.beta);

  // 2. too much current: stop, or start again more gently
  if (reading.size_squared > current_max * current_max) {
    if (at == TURN) return launchWeaker(OVERCURRENT);
    // in the ramp after a pause: the rotor still turns and makes this current itself, wait longer
    if (at == RAMP && tries && ++ramp_waits < 8) return launchAgain();
    return stop(OVERCURRENT);
  }

  // 3. what happened between the last reading and this one. A new voltage only shows after `delay` steps more
  reading.middle = {(reading.now.alpha + last_current.alpha) / 2, (reading.now.beta + last_current.beta) / 2};
  reading.voltage = {voltage_sent.alpha + delay * (voltage_before.alpha - voltage_sent.alpha),
                     voltage_sent.beta + delay * (voltage_before.beta - voltage_sent.beta)};

  // 4. the stage: it uses the reading, and gives the next voltage
  if (at == TURN) return turn(reading);
  Command command = {0, 0, 0};
  switch (at) {
    case RAMP:
      if (!ramp(reading, command)) return false;
      break;
    case HOLD:
      if (!hold(reading, command)) return false;
      break;
    case LEVELS:
      if (!levels(reading, command)) return false;
      break;
    case PULSES:
      if (!pulses(reading, command)) return false;
      break;
    default:  // STILL. At the first launch the rotor is already in place
      command.d = held_voltage;
      if (reading.time <= (tries ? .5f : .15f)) break;
      // a sensor that died meanwhile: with the current loop it would be dangerous
      if (steady_current.alpha < max(.5f * test_current, .9f * length(steady_current.alpha, steady_current.beta))) {
        if (reading.time < 2) break;
        return stop(SENSE_WRONG);
      }
      // launched before: the same voltage must still give the same current, else the supply changed
      const float expected = R * steady_current.alpha + deadTimeLoss(steady_current).alpha;
      if (tries && fabsf(expected - held_voltage) > .12f * held_voltage) {
        if (reading.time < 2) break;
        return stop(HALVES_DIFFER);
      }
      launch();
  }
  if (at == RAMP || at == HOLD || at == STILL) damp(reading, command);
  last_current = reading.now;
  apply(command);
  return true;
}

void MotorCharacteriser::next(Step stage) {
  at = stage;
  step_count = 0;
  edge_ripple[0] = edge_ripple[1] = edge_ripple[2] = dead_ripple = 0;
  time_at_limit = 0;
}

bool MotorCharacteriser::stop(Why cause) {
  why = cause;
  at = REFUSED;
  restoreMotor();
  return false;
}

void MotorCharacteriser::restoreMotor() {
  motor.disable();
  motor.PID_current_d = saved_pid_d;
  motor.PID_current_q = saved_pid_q;
  motor.LPF_current_d.Tf = saved_filter_d;
  motor.LPF_current_q.Tf = saved_filter_q;
  motor.deadtime_compensation = saved_compensation;
}

// ---------------------------------------------------------------------------------------------------------------------
// Rotor held
// ---------------------------------------------------------------------------------------------------------------------

// REST: mean of the readings = offset. Difference between two readings = noise x sqrt(2), whatever the offset.
void MotorCharacteriser::rest(const ABCurrent_s& raw) {
  current_offset.alpha += raw.alpha;
  current_offset.beta += raw.beta;
  if (step_count > 1) {
    const float a = raw.alpha - last_current.alpha, b = raw.beta - last_current.beta;
    current_noise += a * a;
    rest_moves -= .6f * (a * a + b * b);  // .5 takes out the noise, a little more to be sure
  }
  rest_moves += raw.alpha * raw.alpha + raw.beta * raw.beta;
  last_current = raw;
  if ((step_count - 1) * step_time > REST_TIME) {
    current_offset.alpha /= step_count;
    current_offset.beta /= step_count;
    current_noise = _sqrt(current_noise / (2 * step_count));
    // A rotor that turns makes a current through the driver: the readings move more than their noise. It brakes the
    // rotor too, so the same once more, until it stopped
    const float moves = rest_moves / step_count - current_offset.alpha * current_offset.alpha -
                        current_offset.beta * current_offset.beta;
    if (moves > .0004f * test_current * test_current) {
      if (seconds > REST_LIMIT) {
        stop(ROTOR_TURNS);
        return;
      }
      startRest();
      return;
    }
    // small current for these sensors: longer, for the noise to cancel
    patience = _constrain(current_noise / (USUAL_NOISE * test_current), 1.f, MOST_PATIENCE);
    steps_per_block = max(4, (int)(_sqrt(patience) * pace() * BLOCK_TIME / step_time + .5f));
    block_time = steps_per_block * step_time;
    last_current = steady_current = {0, 0};
    rotor_placed = false;
    low_voltage = 0;  // not known yet
    startRamp();
  }
}

void MotorCharacteriser::startRest() {
  current_offset = {0, 0};
  current_noise = rest_moves = 0;
  next(REST);
}

__attribute__((noinline)) void MotorCharacteriser::startRamp() {
  held_voltage = FIRST_VOLTAGE * driver->voltage_power_supply;
  next(RAMP);
}

// RAMP: the voltage rises, always in the same proportion, until the current is there: no need to know the resistance.
// Done twice. First at 120 degrees and up to 40 % of the current, for the rotor to come. Then in place, from nothing up
// to the full current: the rotor no longer moves, so the voltages seen are those of the current alone.
bool MotorCharacteriser::ramp(const Reading& reading, Command& command) {
  held_voltage *= 1 + step_time / RAMP_TIME;
  command.d = held_voltage;
  command.angle = rotor_placed ? 0 : FIRST_ANGLE;

  // never far above a voltage known to be safe
  const float highest = tries ? 1.5f * (R * test_current + 1.5f * dead_volts)
                              : min(.6f * motor.voltage_limit, 1.5f * motor.voltage_sensor_align);
  if (held_voltage < highest) {
    time_at_limit = 0;
  } else {
    held_voltage = highest;
    time_at_limit += step_time;
  }
  if (time_at_limit > .3f) {
    if (rotor_placed) return stop(NO_CURRENT);
    next(HOLD);  // a rotor that still swings takes a part of the voltage: go on
  }

  const float enough = rotor_placed ? 1 : .16f;  // part of the current, squared
  if (reading.size_squared > enough * test_current * test_current && (!tries || held_voltage > low_voltage)) next(HOLD);
  return true;
}

// HOLD: constant voltage, not constant current. A rotor that swings makes its own current, which brakes it when the
// voltage is constant; a current loop would cancel this current, and the swings would last.
bool MotorCharacteriser::hold(const Reading& reading, Command& command) {
  command.d = held_voltage;
  command.angle = rotor_placed ? 0 : FIRST_ANGLE * max(0.f, 1 - reading.time / .4f);  // from 120 degrees to 0
  if (reading.time <= (rotor_placed ? HOLD_TIME : FIRST_PLACE_TIME)) return true;

  // rotor in place: the current must be along the voltage, else a sensor is dead, swapped or inverted
  // (looked at before the way down below: small currents are full of noise)
  const bool way_down = rotor_placed && !tries && low_voltage > 0;
  if (rotor_placed && !way_down &&
      steady_current.alpha < .92f * length(steady_current.alpha, steady_current.beta)) {
    if (tries && reading.time < 2) return true;  // launched before, it may swing for longer
    return stop(SENSE_WRONG);
  }
  if (tries) {
    next(STILL);  // R and L are known already
  } else if (rotor_placed) {
    // Down to a quarter of the current: under it, the dead time takes nearly everything. Lowest level of LEVELS. On the
    // way down, in place: a rotor that swings, during the ramp, would give another voltage
    if (!way_down) low_voltage = held_voltage;
    low_voltage *= 1 - step_time / RAMP_TIME;
    command.d = low_voltage;
    if (low_voltage < .01f * held_voltage) return stop(SENSE_WRONG);  // a current without voltage: stuck reading
    if (reading.size_squared > .06f * test_current * test_current) return true;
    memset(&work, 0, sizeof work);
    next(LEVELS);
  } else {
    rotor_placed = true;
    startRamp();
  }
  return true;
}

// RAMP, HOLD and STILL, for motors of low resistance: a rotor that swings adds its own current to that of the voltage,
// and a rotor that moved during the ramp left the voltage too high. Above the test current the voltage acts like a
// resistance, and comes down.
void MotorCharacteriser::damp(const Reading& reading, Command& command) {
  const float size = _sqrt(reading.size_squared), most = (at == RAMP || rotor_placed ? 1 : .5f) * test_current;
  if (size <= most) return;
  const Direction dir = direction(command.angle);
  const float resistance = .5f * held_voltage / test_current * (1 - most / size);
  command.d -= resistance * (dir.cosine * reading.now.alpha + dir.sine * reading.now.beta);
  command.q -= resistance * (dir.cosine * reading.now.beta - dir.sine * reading.now.alpha);
  if (at != STILL) held_voltage *= 1 - (size / most - 1) * step_time / .02f;
}

// LEVELS: twelve voltages from the highest to the lowest and back, twice. The mean voltage and current of each go into
// the sums of solveResistance(). Down then up, so that a slow change (heating) does not look like a resistance.
bool MotorCharacteriser::levels(const Reading& reading, Command& command) {
  static const uint8_t height[12] = {15, 11, 8, 5, 2, 0, 0, 2, 5, 8, 11, 15};  // 0: low_voltage, 15: held_voltage
  const int steps = (int)(patience * LEVEL_TIME / step_time);
  const int level = (int)((step_count - 1) / steps), step_in_level = (int)((step_count - 1) % steps);
  if (level >= 24) {
    if (!solveResistance()) return stop(BAD_FIT);
    memset(&work, 0, sizeof work);
    axis = 0;
    pulse_part = 1;
    next(PULSES);
    command.d = held_voltage - .4f * R * test_current;
    return true;
  }
  command.d = low_voltage + (held_voltage - low_voltage) * height[level % 12] / 15;
  if (step_in_level == 0) level_voltage = level_current = level_count = 0;
  if (step_in_level >= steps / 2) {  // the current is steady in the second half
    level_voltage += reading.voltage.alpha;
    level_current += reading.middle.alpha;
    level_count += 1;
  }
  if (step_in_level == steps - 1) {
    const float voltage = level_voltage / level_count, current = level_current / level_count;
    if (current < .02f * test_current) return stop(NO_CURRENT);
    const float row[4] = {1, current, -1 / current, voltage};  // see solveResistance()
    float(&sums)[4][4] = work.level[level / 6];
    for (int p = 0; p < 4; p++)
      for (int q = 0; q < 4; q++) sums[p][q] += row[p] * row[q];
  }
  return true;
}

// Least squares of   voltage = x0 + R x current - x2 / current   over the levels.
//
// Phase A carries all the current, B and C half of it back. Each phase loses dead_volts x i / (|i| + knee), about
// dead_volts (1 - knee / |i|) when i is large. Seen along phase A:
//   voltage = R i + 4/3 dead_volts (1 - 3/2 knee / i),   so x0 = 4/3 dead_volts and x2 = 2 dead_volts knee.
// Stepper motor, see fromCoils(): each coil carries i / sqrt(2).
//   two H-bridges, one leg of each switches:   voltage = R i + sqrt(2) dead_volts (1 - sqrt(2) knee / i)
//   shared leg, which carries sqrt(2) i:       voltage = R i + 2 sqrt(2) dead_volts (1 - 1.06 knee / i)
bool MotorCharacteriser::solveResistance() {
  float all[4][4], x[3];
  for (int a = 0; a < 16; a++) {
    all[a / 4][a % 4] = 0;
    for (int part = 0; part < LEVEL_PARTS; part++) all[a / 4][a % 4] += work.level[part][a / 4][a % 4];
  }
  if (!solveLevels(all, x)) return false;
  R = x[1];
  static const float one_leg[3] = {.75f, _SQRT1_2, _SQRT1_2 / 2}, knee_seen[3] = {1.5f, _SQRT2, 1.06f};
  dead_volts = one_leg[kind] * x[0];
  knee = x[0] > 0 ? max(.003f * test_current, x[2] / x[0] / knee_seen[kind]) : test_current;

  // margin: the same without one of the four parts, each in turn
  float without[LEVEL_PARTS], mean = 0, spread = 0;
  for (int part = 0; part < LEVEL_PARTS; part++) {
    float rest[4][4], y[3];
    for (int a = 0; a < 16; a++) rest[a / 4][a % 4] = all[a / 4][a % 4] - work.level[part][a / 4][a % 4];
    if (!solveLevels(rest, y)) return false;
    without[part] = y[1];
    mean += y[1] / LEVEL_PARTS;
  }
  for (float r : without) spread += (r - mean) * (r - mean);
  R_margin = length(3.2f * _sqrt(.75f * spread), .004f * R);
  return true;
}

bool MotorCharacteriser::solveLevels(const float (&sums)[4][4], float (&x)[3]) {
  float m[4][4];
  memcpy(m, sums, sizeof m);
  if (!solve(m, 3, x)) return false;
  if (x[0] <= 0 || x[2] <= 0) {  // no curve seen: a straight line
    memcpy(m, sums, sizeof m);
    x[2] = 0;
    if (!solve(m, 2, x)) return false;
    if (x[0] < 0) x[0] = 0;
  }
  return x[1] > 0;
}

int MotorCharacteriser::stepsOfHalfPulse(int axis) const {
  return max(5, (int)(pulse_part * (axis ? pace() * PULSE_TIME_Q : PULSE_TIME_D) / step_time + .5f));
}

// PULSES: the voltage goes up and down a little around its steady value, and the current follows at a rate that depends
// on the inductance. Along the magnets (axis 0), then across (axis 1), always with the steady current that holds the
// rotor.
bool MotorCharacteriser::pulses(const Reading& reading, Command& command) {
  const int half = stepsOfHalfPulse(axis), half_pulses = (int)(patience / pulse_part * HALF_PULSES);
  const int pulse = (int)((step_count - 1) / half);
  if (pulse >= half_pulses) {
    step_count = 0;
    command.d = held_voltage;
    if (axis) {
      // Small L / R: the current was steady most of the time, and that time only adds the errors of R and of the dead
      // time. Once more, with pulses of about 1.5 L / R
      const bool solved = solveInductance();
      const float part = solved ? 1.5f * motor.phase_inductance / R / PULSE_TIME_D : .3f;
      if (pulse_part == 1 && part < .6f) {
        pulse_part = max(.2f, part);
        memset(&work, 0, sizeof work);
        axis = 0;
        return true;
      }
      if (!solved) return stop(BAD_FIT);
      next(STILL);
    }
    axis++;
    return true;
  }

  // the reading shows the voltage of the step before: half a pulse that this reading ends
  const int seen = step_count < 2 ? 0 : (int)((step_count - 2) / half);
  const int used = seen % half_pulses - HALF_PULSES_UNUSED;
  if (used >= 0) {
    const float sign = seen & 1 ? 1 : -1;  // up and down are added, so what is constant cancels
    const ABVoltage_s lost = deadTimeLoss(reading.middle);
    const float sent = axis ? voltage_sent.beta : voltage_sent.alpha;
    const float before = axis ? voltage_before.beta : voltage_before.alpha;
    const float taken = axis ? R * reading.middle.beta + lost.beta : R * reading.middle.alpha + lost.alpha;
    const float on_inductance = sign * (sent - taken);
    const float voltage_change = sign * (sent - before);
    const float current_change =
        sign * (axis ? reading.now.beta - last_current.beta : reading.now.alpha - last_current.alpha);
    float* sums = work.pulse[axis][used * PULSE_PARTS / (half_pulses - HALF_PULSES_UNUSED)];
    sums[0] += on_inductance;  // over the whole pulse
    sums[1] += voltage_change;
    sums[2] += current_change;
    if ((step_count - 2) % half == 0) {  // only the step just after the change
      sums[3] += on_inductance;
      sums[4] += voltage_change;
      sums[5] += current_change;
    }
  }

  const float swing = PULSE_PART * R * test_current;
  const int side = pulse & 1 ? 1 : -1;
  command.d = axis ? held_voltage : held_voltage - 1.5f * swing + swing * side;
  command.q = axis ? swing * side : 0;
  return true;
}

// Over any time:   sum(voltage on the inductance) - delay x sum(voltage change) = L / step_time x sum(current change)
//
// The delay (part of a step before a new voltage acts) counts a lot in the first step of a pulse, and little over the
// whole pulse: these two equations give L and the delay. The delay is the same on both axes: their mean is used, then
// each L comes from the whole pulse.
bool MotorCharacteriser::solveInductance() {
  float late[2], inductance[2], margin[2];
  for (int a = 0; a < 2; a++) {
    float all[6] = {};
    for (auto& part : work.pulse[a])
      for (int c = 0; c < 6; c++) all[c] += part[c];
    if (!solvePulses(all, late[a])) return false;
  }
  delay = _constrain((late[0] + late[1]) / 2, 0, 2);

  for (int a = 0; a < 2; a++) {
    float voltage = 0, change = 0;
    for (auto& part : work.pulse[a]) {
      voltage += part[0] - delay * part[1];
      change += part[2];
    }
    if (change <= 0) return false;
    inductance[a] = voltage / change * step_time;

    // margin: the same without one of the parts, each in turn
    float without[PULSE_PARTS], mean = 0, spread = 0;
    for (int g = 0; g < PULSE_PARTS; g++) {
      const float* part = work.pulse[a][g];
      without[g] = (voltage - part[0] + delay * part[1]) / (change - part[2]) * step_time;
      mean += without[g] / PULSE_PARTS;
    }
    for (float x : without) spread += (x - mean) * (x - mean);
    margin[a] = 2.4f * _sqrt(spread * (PULSE_PARTS - 1) / PULSE_PARTS);
  }
  Ld = inductance[0];
  Lq = inductance[1];
  Ld_margin = length(margin[0], .025f * Ld);
  Lq_margin = length(margin[1], .025f * Lq);
  if (Ld <= 0 || Lq <= 0 || Ld_margin > .3f * Ld || Lq_margin > .3f * Lq) return false;

  motor.phase_resistance = R;
  motor.axis_inductance = {Ld, Lq};
  motor.phase_inductance = (Ld + Lq) / 2;
  held_seconds = seconds;
  return motor.tuneCurrentController(.025f / step_time) == 0;  // for the turning test
}

bool MotorCharacteriser::solvePulses(const float* sums, float& late) {
  const float determinant = sums[1] * sums[5] - sums[4] * sums[2];
  if (fabsf(determinant) < 1e-12f) return false;
  late = (sums[0] * sums[5] - sums[3] * sums[2]) / determinant;
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Rotor turning: launch
// ---------------------------------------------------------------------------------------------------------------------

// From the rotor held to the turning test. With a sensor the current pushes the rotor at once. Without, a current
// vector turns slowly faster and pulls the rotor along, until the back-EMF tells where the rotor really is.
void MotorCharacteriser::launch() {
  turn_start_us = _micros();
  turn_start_seconds = seconds;
  tries++;
  if (tries > MAX_LAUNCHES) {
    stop(NOT_FOLLOWED);
    return;
  }
  // where the rotor is
  following = false;
  rotor_angle = rotor_speed = rotor_accel = accel_per_amp = 0;
  emf_speed = last_emf_angle = sensor_error = 0;
  angle_error_squared = 1;
  blocks = good_blocks = bad_blocks = 0;
  if (with_sensor) {
    motor.sensor->update();
    sensor_angle = motor.electricalAngle() - (kind == THREE_PHASES ? 0 : COILS_ANGLE);
  }
  // the errors of (1) that look like a back-EMF: rest of the dead time, resistance, offset, noise through L di/dt
  emf_visible = 3 * (.05f * dead_volts + .02f * R * test_current + .03f + 1.4f * Lq * current_noise / block_time);

  // what is sent
  launch_accel = MAX_SPEED / (1 << tries);  // slower at each try
  vector_angle = vector_speed = lead_angle = 0;
  push_direction = 1;
  reversals = 0;
  current_level = id_wanted = iq_wanted = 0;
  current_level_max = launch_part * test_current;
  emf_per_speed = emf_forward = emf_forward_angle = 0;
  voltage_size = time_not_following = 0;
  // a coil between two legs has the whole supply on each side of 0
  voltage_room = min(motor.voltage_limit, kind == TWO_COILS ? driver->voltage_limit : driver->voltage_limit / 2);
  emf_limit = highestEmf();
  emf_target = min(emf_limit, .12f * driver->voltage_power_supply);

  // sums
  steps_in_block = 0;
  emf_sum = current_sum = {0, 0};
  block_start_current = last_current;
  rows = 0;
  mechanical_angle = last_row_angle = last_saliency_angle = 0;
  bin = 0;
  windows_per_bin = 32;
  memset(work.bins, 0, sizeof work.bins);
  zero_count = 0;
  zero_first = 0;
  memset(zero_sums, 0, sizeof zero_sums);

  motor.PID_current_d.reset();
  motor.PID_current_q.reset();
  next(TURN);
}

// The current got away while turning: once more with 60 % of the current, three times at most. The rotor is held again
// first, which shows a dead sensor.
bool MotorCharacteriser::launchWeaker(Why cause) {
  if (++weaker > 3) return stop(cause);
  launch_part *= .6f;
  return launchAgain();
}

bool MotorCharacteriser::launchAgain() {
  if (seconds > 30) return stop(NOT_FOLLOWED);
  motor.disable();
  next(COAST);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Rotor turning: one step
// ---------------------------------------------------------------------------------------------------------------------

// TURN. At each step the current loop sends a voltage. At the end of each block (about 1 ms) the back-EMF of the block
// tells where the rotor is, and what to do next.
bool MotorCharacteriser::turn(const Reading& reading) {
  // (1), without the inductance: its part only depends on the current at both ends of the block
  const ABVoltage_s lost = deadTimeLoss(reading.middle);
  emf_sum.alpha += reading.voltage.alpha - lost.alpha - R * reading.middle.alpha;
  emf_sum.beta += reading.voltage.beta - lost.beta - R * reading.middle.beta;
  current_sum.alpha += reading.middle.alpha;
  current_sum.beta += reading.middle.beta;
  steps_in_block++;
  if (steps_in_block == steps_per_block) {
    endOfBlock(reading);
    if (at != TURN) return at < DONE;  // finished, refused, or to be launched again
  }

  updateVector();
  const DQCurrent_s current = motor.current_sense->getDQCurrents(reading.now, _normalizeAngle(vector_angle));
  const DQCurrent_s wanted = wantedCurrent();

  // current loop of the library, plus what is known in advance: the other axis, the back-EMF
  Command command;
  command.d = motor.PID_current_d(wanted.d - current.d);
  command.q = motor.PID_current_q(wanted.q - current.q);
  float usual = 2 * (R * test_current + 1.5f * dead_volts) + emf_visible;
  // a stepper motor has a large back-EMF for its resistance, and changes speed fast: what is given in advance is late
  if (kind != THREE_PHASES) usual += .4f * min(emf_forward, emf_limit);
  const bool pushes_hard = length(command.d, command.q) > usual;
  const float inductance_speed = (Ld + Lq) / 2 * vector_speed;
  command.d -= inductance_speed * wanted.q;
  command.q += inductance_speed * wanted.d;
  if (emf_forward > emf_visible / 3) {
    const Direction dir = direction(emf_forward_angle + _PI_2 +
                                    (following ? rotor_speed : vector_speed) *
                                        (steps_in_block + steps_per_block * .5f + 1.5f) * step_time -
                                    vector_angle - vector_speed * step_time * 1.5f);
    command.d += emf_forward * dir.cosine;
    command.q += emf_forward * dir.sine;
  }
  voltage_size = length(command.d, command.q);

  // The current no longer follows what is asked: a sensor that died or a phase that opened. Nothing else would stop the
  // voltage from rising, the overcurrent stop reads the same sensors.
  const bool far = length(wanted.d - current.d, wanted.q - current.q) > .8f * test_current;
  time_not_following = max(0.f, time_not_following + (pushes_hard || far ? step_time : -step_time));
  if (time_not_following > .001f) return launchWeaker(SENSE_WRONG);

  last_current = reading.now;
  command.angle = _normalizeAngle(vector_angle + vector_speed * step_time * 1.5f);  // where it will be when it acts
  apply(command);
  // after the new voltage: a slow sensor (I2C) must not make it late
  if (with_sensor) readSensor();
  return true;
}

// Angle and speed of the frame of the current vector for this step.
void MotorCharacteriser::updateVector() {
  if (following) {  // on the rotor. rotor_angle is already one block ahead of the middle of the last block
    lead_angle -= _constrain(lead_angle, -60 * step_time, 60 * step_time);
    vector_speed = rotor_speed;
    vector_angle = rotor_angle - rotor_speed * block_time +
                   rotor_speed * (steps_in_block + steps_per_block * .5f) * step_time + lead_angle;
  } else if (with_sensor) {
    vector_angle = sensor_angle + sensor_error;
    vector_speed = max(rotor_speed, 0.f);
  } else if (current_level >= current_level_max) {  // the vector turns alone, once it has all its current
    vector_speed += launch_accel * step_time;
    vector_angle = wrap(vector_angle + vector_speed * step_time);
  }
  current_level = min(current_level_max, current_level + test_current * step_time / .1f);
  vector_angle = wrap(vector_angle);
}

// Current to ask for, in the frame of the vector. Vector that turns alone: all along it. Rotor known: across the
// magnets, one way then the other, and a little along them, which makes Ld - Lq act.
// Pushed back at speed, the rotor would send its energy to the supply, and a lab supply does not take it: the bus voltage
// rises. So it is braked only as much as the resistance can take:  back-EMF x iq < R x current^2,  with the rest of the
// current along the magnets, where it makes heat and no torque. (The dead time takes voltage, but no energy.)
DQCurrent_s MotorCharacteriser::wantedCurrent() {
  if (!following && !with_sensor) return {current_level, 0};
  const Direction dir = direction(lead_angle);
  const float most_change = test_current * step_time / .004f;
  float iq_part = .95f, id_part = .3f;
  if (push_direction < 0) {
    iq_part = min(iq_part, .65f * R * current_level / max(emf_forward, emf_visible));
    id_part = max(id_part, .9f * (1 - iq_part * iq_part));
    // every other time, no current at all: only the friction slows the rotor, and no error of the torque hides it
    if (reversals % 2 == 0 && (blocks - reversal_block) * block_time < FREE_TIME) iq_part = id_part = 0;
  }
  id_wanted += _constrain(id_part * current_level - id_wanted, -most_change, most_change);
  const float iq_level = push_direction * iq_part * current_level;
  iq_wanted += _constrain(iq_level - iq_wanted, -most_change, most_change);
  return {dir.cosine * id_wanted + dir.sine * iq_wanted, dir.cosine * iq_wanted - dir.sine * id_wanted};
}

// The sensor, and its error against the back-EMF, taken as
//   error = zero - speed x lag + once per turn (magnet or disc off centre, sine and cosine)
// Least squares over the test, solved in finish(). The speed is divided by 256 to keep the sums of similar sizes.
void MotorCharacteriser::readSensor() {
  motor.sensor->update();
  sensor_angle = motor.electricalAngle() - (kind == THREE_PHASES ? 0 : COILS_ANGLE);
  if (following && blocks * block_time > SETTLING_TIME && emf_forward > 1.5f * emf_visible) {
    // rotor_angle: middle of the block in progress
    const float error =
        sensor_angle - (rotor_angle - rotor_speed * block_time / 2 + rotor_speed * steps_in_block * step_time);
    if (!zero_count) zero_first = error;
    const Direction dir = direction(motor.sensor->getMechanicalAngle());
    const float x[5] = {1, rotor_speed / 256, dir.cosine, dir.sine, wrap(error - zero_first)};
    zero_count++;
    for (int p = 0; p < 5; p++)
      for (int q = 0; q < 5; q++) zero_sums[p][q] += x[p] * x[q];
  }
}

// ---------------------------------------------------------------------------------------------------------------------
// Rotor turning: end of a block
// ---------------------------------------------------------------------------------------------------------------------

void MotorCharacteriser::endOfBlock(const Reading& reading) {
  // mean of the block. The back-EMF turned meanwhile, so its mean is shorter by sin(x) / x, x = half of the angle
  const float half_turned = fabsf(vector_speed) * block_time / 2;
  const float shorter = 1 - half_turned * half_turned / 6;
  const float scale = 1 / (steps_per_block * shorter);
  const float emf_alpha =
      emf_sum.alpha * scale - Lq * (reading.now.alpha - block_start_current.alpha) / (block_time * shorter);
  const float emf_beta =
      emf_sum.beta * scale - Lq * (reading.now.beta - block_start_current.beta) / (block_time * shorter);
  const ABCurrent_s mean_current = {current_sum.alpha * scale, current_sum.beta * scale};
  const float emf_size = _sqrt(emf_alpha * emf_alpha + emf_beta * emf_beta);
  // the rotor is 90 degrees behind its back-EMF. _atan2(0, 0) can be NaN
  const float emf_angle = emf_size > 0 ? _atan2(-emf_alpha, emf_beta) : 0;

  emf_sum = current_sum = {0, 0};
  block_start_current = reading.now;
  steps_in_block = 0;
  blocks++;

  // before the back-EMF is clear, the sensor
  const bool by_sensor = with_sensor && (!following || emf_size < 1.5f * emf_visible);
  trackRotor(mean_current, emf_size, emf_angle, by_sensor);
  if (following)
    chooseDirection(mean_current, emf_size, emf_angle, by_sensor);
  else
    waitForEmf(emf_size, emf_angle);
  if (at != TURN) return;
  updateFeedForward(emf_size);
  rotor_angle = wrap(rotor_angle + rotor_speed * block_time);  // for the next block
}

// Angle, speed and acceleration of the rotor, from the back-EMF or the sensor.
void MotorCharacteriser::trackRotor(const ABCurrent_s& mean_current, float emf_size, float emf_angle, bool by_sensor) {
  const float error = wrap(emf_angle - rotor_angle), speed_before = rotor_speed;
  // Halls give no speed before their second step: the back-EMF does
  emf_speed =
      emf_size > emf_visible ? emf_speed + .3f * (wrap(emf_angle - last_emf_angle) / block_time - emf_speed) : 0;
  last_emf_angle = emf_angle;

  if (by_sensor) {
    if (fabsf(rotor_speed) < 5)
      sensor_error *= .95f;  // rotor stopped: no back-EMF, only the current that sets in
    else if (emf_size > emf_visible)
      sensor_error += .2f * wrap(emf_angle - sensor_angle - sensor_error);
    rotor_angle = wrap(sensor_angle + sensor_error);
    // an encoder that trembles on an edge announces absurd speeds: never far above what the back-EMF allows
    const float fastest = following ? 2 * (emf_size + emf_visible) / emf_per_speed : MAX_SPEED;
    float sensor_speed = motor.sensor_direction * motor.pole_pairs * motor.sensor->getVelocity();
    sensor_speed = _constrain(sensor_speed, -fastest, fastest);
    rotor_speed = blocks > 4 ? rotor_speed + SENSOR_SPEED_GAIN * (sensor_speed - rotor_speed) : 0;
    angle_error_squared = 0;

  } else if (!following && angle_error_squared > .6f && emf_size > emf_visible) {  // first sight of the back-EMF
    rotor_angle = emf_angle;
    rotor_speed = vector_speed;
    angle_error_squared = .5f;

  } else if (emf_size > emf_visible / 2) {
    // The current says in advance how the speed changes. How much an ampere accelerates the rotor is learnt on the way.
    // So the gains stay small, and the noise too
    const float iq = motor.current_sense->getDQCurrents(mean_current, _normalizeAngle(rotor_angle)).q;
    if (following)
      accel_per_amp = max(0.f, accel_per_amp + .15f * SPEED_GAIN * error / (block_time * block_time) * iq /
                                                   (test_current * test_current));
    rotor_angle += ANGLE_GAIN * error;
    rotor_speed += SPEED_GAIN * error / block_time + accel_per_amp * iq * block_time;
    angle_error_squared += (error * error - angle_error_squared) / 16;

  } else {
    angle_error_squared = 1;
  }
  rotor_accel += ((rotor_speed - speed_before) / block_time - rotor_accel) / 8;
}

// Launch: is the back-EMF clear enough to follow the rotor with it? It must be so for several blocks in a row.
void MotorCharacteriser::waitForEmf(float emf_size, float emf_angle) {
  const bool agrees =
      with_sensor ? emf_size > 2 * emf_visible && fabsf(sensor_error) < 1.2f : rotor_speed > .3f * vector_speed;
  const bool clear = emf_size > emf_visible && angle_error_squared < .05f && max(rotor_speed, emf_speed) > 0 && agrees;
  good_blocks = clear ? good_blocks + 1 : 0;

  // the current rises until the rotor starts: enough, if it then speeds up fast
  if (kind != THREE_PHASES && with_sensor)
    current_level_max = rotor_speed > 50 ? current_level : launch_part * test_current;

  if (good_blocks > (with_sensor ? 3 : 20)) {
    following = true;
    rotor_angle = emf_angle;
    if (with_sensor && rotor_speed < .1f * emf_speed) rotor_speed = emf_speed;
    emf_per_speed = emf_size / rotor_speed;
    blocks = 0;
    // without sensor the current was along the vector: it goes on from there, without a jump, and the vector then comes
    // on the rotor little by little
    lead_angle = with_sensor ? 0 : wrap(vector_angle - emf_angle);
    if (!with_sensor) {
      const Direction dir = direction(lead_angle);
      id_wanted = current_level * dir.cosine;
      iq_wanted = current_level * dir.sine;
      // gently at first: how fast an ampere accelerates this rotor is not known. chooseDirection() raises it if it is slow
      current_level = current_level_max = (kind == THREE_PHASES ? FOLLOW_PART : .15f) * current_level;
    }
    push_direction = 1;
    emf_target = min(emf_limit, max(emf_target, 1.5f * emf_size));
    reversal_block = 0;

  } else if (with_sensor && blocks * block_time > 2) {
    // a large inductance leaves no voltage to reach a clear back-EMF: less current
    // rotor that did not even start: more
    launch_part = fabsf(rotor_speed) < 20 ? min(1.f, 1.3f * launch_part) : max(.2f, .5f * launch_part);
    launchAgain();
  } else if (vector_speed >= min(MAX_SPEED, .35f / step_time) || seconds > 45) {
    launchAgain();
  }
}

// Rotor followed: the block goes into the sums, then forward or back? The rotor runs up until the back-EMF is high, is
// pushed back until it is low, and so on: large accelerations both ways, at many speeds, tell inertia from friction.
void MotorCharacteriser::chooseDirection(const ABCurrent_s& mean_current, float emf_size, float emf_angle,
                                         bool by_sensor) {
  bad_blocks = !by_sensor && (angle_error_squared > .15f || emf_size < emf_visible / 2) ? bad_blocks + 1 : 0;
  if (bad_blocks > 8) {
    launchAgain();
    return;
  }
  // stopped in the detent torque of a stepper motor: a new launch, with all the current
  if (kind != THREE_PHASES && by_sensor && fabsf(rotor_speed) < 5 && (blocks - reversal_block) * block_time > .3f) {
    launch_part = 1;
    launchAgain();
    return;
  }
  const DQCurrent_s current = motor.current_sense->getDQCurrents(mean_current, _normalizeAngle(emf_angle));
  const float time = blocks * block_time, time_same_way = (blocks - reversal_block) * block_time;
  if (time > SETTLING_TIME) saveBlock(current, emf_size, emf_angle);

  emf_limit = highestEmf();  // less current leaves more voltage for the speed
  // Light rotor: each run must last long enough to be followed. First more speed (below), then less current
  const float swing_time = pace() * SWING_TIME, less = kind == THREE_PHASES ? .95f : .85f;
  const float emf_change = emf_per_speed * fabsf(rotor_accel) * swing_time;
  if (blocks > 8 && emf_change > emf_limit)
    current_level_max = max((kind == THREE_PHASES ? .15f : .03f) * test_current, less * current_level_max);
  // but enough to beat the friction: more again if the rotor no longer speeds up
  const float most = launch_part * test_current;
  const bool barely_speeds_up = emf_per_speed * rotor_accel * swing_time < .3f * emf_limit;
  if (push_direction > 0 && time_same_way > .01f && barely_speeds_up)
    current_level_max = min(most, 1.05f * current_level_max);

  // back-EMF that it will reach anyway: the torque needs time to change side
  const float soon = emf_size * max(0.f, 1 + rotor_accel * .011f / max(rotor_speed, 1.f));
  const float speed_limit = min(MAX_SPEED, .35f / step_time);
  if (push_direction > 0 && (soon > emf_limit || voltage_size > .8f * voltage_room || rotor_speed > speed_limit ||
                             (soon > emf_target && time_same_way > 5 * swing_time))) {
    push_direction = -1;
    reversals++;
    reversal_block = blocks;
    emf_to_turn_back = max(1.5f * emf_visible, .45f * emf_size);
  } else if (push_direction < 0 && soon < emf_to_turn_back) {
    push_direction = 1;
    reversal_block = blocks;
  }

  if ((reversals >= 3 && push_direction > 0 && time > min(4.f, patience * (longer ? 4 : .8f))) || time > 6) {
    if (reversals)
      finish();
    else
      launchAgain();
  }
}

// Back-EMF that the supply still allows, once the resistance and the dead time have taken their part.
float MotorCharacteriser::highestEmf() const {
  return max(1.5f * emf_visible, .65f * voltage_room - R * current_level_max - dead_volts);
}

// Back-EMF given in advance to the current loop. A smoothed value: the one of the last block, fed back block by block,
// would make the current swing.
void MotorCharacteriser::updateFeedForward(float emf_size) {
  if (following) {
    const float before = emf_forward;
    if (rotor_speed * emf_per_speed > .4f * emf_size) emf_per_speed += (emf_size / rotor_speed - emf_per_speed) / 16;
    emf_forward = emf_per_speed * rotor_speed;
    // At first the speed is not known well enough, the back-EMF is. Never up quickly: with a dead current sensor the
    // back-EMF seen grows with the voltage, and the voltage would grow with it
    if (blocks < 50)
      emf_forward = min(_constrain(emf_forward, emf_size - emf_visible / 2, emf_size + emf_visible / 2),
                        before + .4f * emf_visible);
  } else {  // here emf_per_speed holds the smoothed back-EMF itself: the speed is not known yet
    emf_per_speed += (emf_size - emf_per_speed) / 4;
    const float gap = (angle_error_squared < .3f ? emf_per_speed : 0) - emf_forward;
    emf_forward += _constrain(gap, -.3f * emf_visible, .3f * emf_visible) + .3f * gap;
  }
  emf_forward_angle = rotor_angle;
}

// ---------------------------------------------------------------------------------------------------------------------
// Rotor turning: least squares
// ---------------------------------------------------------------------------------------------------------------------

// One block into the history, then one window into the sums.
void MotorCharacteriser::saveBlock(const DQCurrent_s& current, float emf_size, float emf_angle) {
  Row& row = history[rows % HISTORY];
  const float expected = rotor_speed * block_time;
  const float turned = rows ? expected + wrap(emf_angle - last_row_angle - expected) : 0;
  last_row_angle = emf_angle;
  if (!rows) {
    turned_in_all = 0;
    if (with_sensor) sensor_start = motor.sensor->getAngle();
  }
  turned_in_all += turned;
  mechanical_angle = fmodf(mechanical_angle + turned / motor.pole_pairs, _2PI);
  row = {current.d, current.q, emf_size, turned, mechanical_angle};
  rows++;

  // Ld and Lq differ: while id changes, the back-EMF seen is turned by a small angle. Taken out of the block before,
  // once its two neighbours are known
  if (rows > 2) {
    Row& middle = history[(rows - 2) % HISTORY];
    const float angle = (Ld - Lq) * (current.d - history[(rows - 3) % HISTORY].id) / (2 * block_time * middle.emf);
    middle.turned += angle - last_saliency_angle;
    middle.mechanical += (angle - last_saliency_angle) / motor.pole_pairs;
    last_saliency_angle = angle;
  }
  if (rows >= WINDOW + 2 * SLOPE + 3) addWindow();
}

// (2), integrated over a window of 12 blocks: no acceleration to calculate, only the change of speed. One row of the
// least squares, divided by the pole pairs and with unknowns that fitMotion() turns into inertia and friction:
//   change of speed = a x sum(iq) + b x sum(id iq) - c x time - d x angle turned + e x sum(cos) + f x sum(sin)
// cos and sin of the mechanical angle: a torque that comes back once per turn (cogging, wheel not balanced).
void MotorCharacteriser::addWindow() {
  auto ago = [&](long n) -> const Row& { return history[(rows - 1 - n) % HISTORY]; };  // n blocks ago
  // speed n blocks ago: slope of the angle, least squares over 2 x SLOPE blocks. 28 = sum of h^2, h from -3 to 3
  auto speed = [&](long n) {
    float sum = 0, after = 0, before = 0;
    for (int h = 1; h <= SLOPE; h++) {
      after += ago(n - h).turned;
      before += ago(n + h - 1).turned;
      sum += h * (after + before);
    }
    return sum / (28 * block_time);
  };
  const float speed_end = speed(SLOPE + 1), speed_start = speed(SLOPE + 1 + WINDOW);
  float x[UNKNOWNS] = {0, 0, WINDOW * block_time, 0, 0, 0, (speed_end - speed_start) / motor.pole_pairs};

  // The two slopes smooth the speed. The sums must be smoothed the same way, so the weights of the blocks fall by steps
  // at both ends of the window: else the inertia is 1.5 % too high
  static const uint8_t edge[5] = {3, 8, 14, 20, 25};  // of 28
  float turned = 0;
  for (int h = 0; h < WINDOW + 5; h++) {
    const Row& row = ago(SLOPE - 1 + h);
    const int from_edge = min(h, WINDOW + 4 - h);
    const float weight = from_edge < 5 ? edge[from_edge] * block_time / 28 : block_time;
    x[0] += row.iq * weight;
    x[1] += row.id * row.iq * weight;
    turned += (row.turned + ago(SLOPE - 2 + h).turned) / 2 * weight / block_time;
    const Direction dir = direction(row.mechanical);
    x[4] += dir.cosine * weight;
    x[5] += dir.sine * weight;
  }
  x[3] = turned / motor.pole_pairs;

  if (bin == BINS) mergeBins();
  Sums& sums = work.bins[bin];
  int n = 0;
  for (int p = 0; p < UNKNOWNS; p++)
    for (int q = p; q < UNKNOWNS; q++) sums.products[n++] += x[p] * x[q];

  // flux: back-EMF = speed x (flux + (Ld - Lq) id)
  const Row& end = ago(SLOPE + 1);
  // Two speeds, whose noises have nothing in common: the square of a single one would add its noise to the sum, and the
  // flux would come out too small
  // Not without current: what the dead time takes is not known well enough there
  if (length(end.id, end.iq) > .1f * test_current) {
    sums.emf_speed += (end.emf - (Ld - Lq) * end.id * speed_end) * speed_start;
    sums.speed_squared += speed_end * speed_start;
  }
  if (++sums.windows >= windows_per_bin) bin++;
}

// The bins are full: two by two, each then holds twice as many windows. So the test can last as long as needed.
void MotorCharacteriser::mergeBins() {
  for (int b = 0; b < BINS / 2; b++) {
    const Sums &first = work.bins[2 * b], &second = work.bins[2 * b + 1];
    Sums both;
    for (unsigned n = 0; n < sizeof both.products / sizeof *both.products; n++)
      both.products[n] = first.products[n] + second.products[n];
    both.emf_speed = first.emf_speed + second.emf_speed;
    both.speed_squared = first.speed_squared + second.speed_squared;
    both.windows = first.windows + second.windows;
    work.bins[b] = both;
  }
  memset(work.bins + BINS / 2, 0, sizeof work.bins / 2);
  bin = BINS / 2;
  windows_per_bin *= 2;
}

// Flux, inertia, dry and viscous friction from the bins `from` to `to`, without one of them if asked.
bool MotorCharacteriser::fitMotion(int from, int to, float (&result)[4], int without) const {
  float m[UNKNOWNS][UNKNOWNS] = {}, emf_speed_sum = 0, speed_squared_sum = 0;
  for (int b = from; b < to; b++) {
    if (b == without) continue;
    int n = 0;
    for (int p = 0; p < UNKNOWNS; p++)
      for (int q = p; q < UNKNOWNS; q++) m[p][q] += work.bins[b].products[n++];
    emf_speed_sum += work.bins[b].emf_speed;
    speed_squared_sum += work.bins[b].speed_squared;
  }
  if (speed_squared_sum <= 0) return false;
  for (int p = 0; p < UNKNOWNS; p++)
    for (int q = 0; q < p; q++) m[p][q] = m[q][p];
  const float measured_flux = emf_speed_sum / speed_squared_sum;

  // the torque is known now: the columns iq and id iq become one, the torque. 5 unknowns are left:
  // 1 / inertia, then dry friction, viscous friction, cosine and sine, all four divided by the inertia
  const float phases = kind == THREE_PHASES ? 1.5f : 1;  // half of their number
  const float per_iq = phases * motor.pole_pairs * measured_flux, per_idiq = phases * motor.pole_pairs * (Ld - Lq);
  float g[UNKNOWNS - 1][UNKNOWNS - 1], x[5];
  const auto torque = [&](int q) { return per_iq * m[0][q] + per_idiq * m[1][q]; };
  g[0][0] = per_iq * per_iq * m[0][0] + 2 * per_iq * per_idiq * m[0][1] + per_idiq * per_idiq * m[1][1];
  for (int p = 1; p < UNKNOWNS - 1; p++) {
    g[0][p] = g[p][0] = torque(p + 1);
    for (int q = 1; q < UNKNOWNS - 1; q++) g[p][q] = m[p + 1][q + 1];
  }
  if (!solve(g, 5, x) || x[0] <= 0) return false;
  result[0] = measured_flux;
  result[1] = 1 / x[0];
  result[2] = -x[1] / x[0];
  result[3] = -x[2] / x[0];
  return true;
}

// End of the turning test: results, margins, checks.
bool MotorCharacteriser::finish() {
  motor.disable();  // the calculation takes several steps
  // The steps must really come at the time announced: a sensor slower than that (I2C) would make every speed wrong, and
  // nothing in the sums shows it
  if (fabsf((_micros() - turn_start_us) * 1e-6f / (seconds - turn_start_seconds) - 1) > .01f) return stop(TOO_SLOW);

  // The same number of turns for the sensor and for the back-EMF? Halls cannot tell: they count the pole pairs too
  if (with_sensor) {
    const float travel = motor.sensor_direction * (motor.sensor->getAngle() - sensor_start);
    if (fabsf(turned_in_all - motor.pole_pairs * travel) > max(4.f, .4f / motor.pole_pairs * turned_in_all)) {
      // stepper motor: the rotor can stop for a moment in its detent torque, and the back-EMF is lost: once more
      if (kind != THREE_PHASES && !longer) {
        longer = true;
        return launchAgain();
      }
      pole_pairs_seen = turned_in_all / travel;
      return stop(SENSOR_DIFFERS);
    }
  }

  if (work.bins[bin < BINS ? bin : BINS - 1].windows > 0 && bin < BINS) bin++;
  float all[4], first[4], second[4];
  bool sure = fitMotion(0, bin, all) && fitMotion(0, bin / 2, first) && fitMotion(bin / 2, bin, second);
  sure = sure && addMargins(all);
  const Why cause = sure ? HALVES_DIFFER : BAD_FIT;
  // The flux is seen at once: if it differs, something changed (supply), and a longer test would hide it
  const bool changed = sure && fabsf(first[0] / second[0] - 1) > .025f;
  // the two halves tell something about the error too
  if (sure) inertia_margin = max(inertia_margin, .5f * fabsf(first[1] - second[1]));
  sure = sure && fabsf(first[1] / second[1] - 1) < .08f * _sqrt(patience) && inertia_margin < (longer ? .12f : .06f) * inertia;
  if (!sure || changed) {
    if (longer || changed) return stop(cause);
    longer = true;  // not sure enough: once more, for 4 s
    return launchAgain();
  }

  // During the pulses across the magnets, the rotor trembled a little. Its back-EMF helped the current to rise, as if
  // the inductance were smaller: known now that flux and inertia are
  const float pulse_time = stepsOfHalfPulse(1) * step_time, pole_flux = motor.pole_pairs * flux;
  float freed = 1;
  if (kind != THREE_PHASES) {  // small pulses against the friction of a small motor: the rotor may not move at all
    const float most_torque = pole_flux * PULSE_PART * R * test_current * pulse_time / (2 * Lq);
    freed = _constrain(1 - 2 * dry / most_torque, 0.f, 1.f);
  }
  Lq += freed * pole_flux * pole_flux / inertia * pulse_time * pulse_time / 12;
  motor.axis_inductance.q = Lq;
  motor.phase_inductance = (Ld + Lq) / 2;

  float zero[4];
  if (zero_count > 0 && solve(zero_sums, 4, zero)) {
    sensor_lag = -zero[1] / 256;
    zero_shift = wrap(zero_first + zero[0]);
  }

  // under 2 degrees, the zero of initFOC() stays
  if (_isset(zero_shift) && fabsf(zero_shift) > .035f)
    motor.zero_electric_angle = _normalizeAngle(motor.zero_electric_angle + zero_shift);
  // SimpleFOC: KV is for the voltage between two wires of a three phase motor, and sqrt(2) x that of a coil for a stepper
  motor.KV_rating = 60 / (_2PI * (kind == THREE_PHASES ? _SQRT3 : _SQRT2) * flux * motor.pole_pairs);
  // All the results follow the supply voltage and the current sensors: only values known from elsewhere can tell that
  // one of them is wrong. The voltage changes KV; the voltage and the current change R
  if (_isset(given_KV) && given_KV > 0) {
    supply_scale = motor.KV_rating / given_KV;
    if (_isset(given_R) && given_R > 0) sense_scale = given_R / (R * supply_scale);
  }
  motor.inertia = inertia;
  restoreMotor();
  motor.deadtime_compensation = dead_volts;
  motor.deadtime_comp_threshold = knee;
  at = DONE;
  return true;
}

bool MotorCharacteriser::addMargins(const float (&all)[4]) {
  flux = all[0];
  inertia = all[1];
  dry = all[2];
  viscous = all[3];
  // the same without one of the bins, each in turn
  float mean[4] = {}, square[4] = {}, one[4];
  for (int b = 0; b < bin; b++) {
    if (!fitMotion(0, bin, one, b)) return false;
    for (int v = 0; v < 4; v++) {
      mean[v] += (one[v] - all[v]) / bin;
      square[v] += (one[v] - all[v]) * (one[v] - all[v]) / bin;
    }
  }
  float* margins[4] = {&flux_margin, &inertia_margin, &dry_margin, &viscous_margin};
  for (int v = 0; v < 4; v++) *margins[v] = 2.4f * _sqrt(max(0.f, square[v] - mean[v] * mean[v]) * (bin - 1));

  // What the spread cannot show, the same error in all the parts: a rest of dead time in the voltage, against the
  // back-EMF, and the lag of the angle. Sizes set on the simulator
  float speed_squared_sum = 0;
  long windows = 0;
  for (int b = 0; b < bin; b++) {
    speed_squared_sum += work.bins[b].speed_squared;
    windows += work.bins[b].windows;
  }
  const float common = .004f + .12f * dead_volts / (flux * _sqrt(speed_squared_sum / windows));
  flux_margin = length(flux_margin, common * flux);
  inertia_margin = length(inertia_margin, (.012f + 1.5f * common) * inertia);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Tools. noinline: used in many places, one copy of each keeps the program small
// ---------------------------------------------------------------------------------------------------------------------

__attribute__((noinline)) void MotorCharacteriser::apply(const Command& command) {
  motor.setPhaseVoltage(command.q, command.d, kind == THREE_PHASES ? command.angle : _normalizeAngle(command.angle + COILS_ANGLE));
  voltage_before = voltage_sent;
  if (kind == SHARED_LEG) {  // this motor class does not keep the voltages of its coils
    const HybridStepperMotor& hybrid = static_cast<HybridStepperMotor&>(motor);
    const ABCurrent_s sent = fromCoils(hybrid.Ua - hybrid.Uc, hybrid.Ub - hybrid.Uc);
    voltage_sent = {sent.alpha, sent.beta};
  } else if (kind == TWO_COILS) {
    const ABCurrent_s sent = fromCoils(motor.Ualpha, motor.Ubeta);
    voltage_sent = {sent.alpha, sent.beta};
  } else {
    voltage_sent = {motor.Ualpha, motor.Ubeta};
  }
  if (at == TURN) updateEdgeRipple();
}

// Voltage lost in the dead time: each phase loses dead_volts x i / (|i| + knee), i being the current at its two switching
// instants: a little above the mean current at one, a little below at the other (edge_ripple). The part common to the
// three phases does nothing to the motor.
__attribute__((noinline)) ABVoltage_s MotorCharacteriser::deadTimeLoss(const ABCurrent_s& current) const {
  float mean[3];
  if (kind == THREE_PHASES) {
    const float beta_part = _SQRT3_2 * current.beta;
    mean[0] = current.alpha, mean[1] = beta_part - current.alpha / 2, mean[2] = -beta_part - current.alpha / 2;
  } else {  // the leg of each coil, and the shared one if there is one, which carries both currents back
    mean[0] = (current.alpha - current.beta) * _SQRT1_2, mean[1] = (current.alpha + current.beta) * _SQRT1_2;
    mean[2] = kind == SHARED_LEG ? -mean[0] - mean[1] : 0;
  }
  float lost[3];
  for (int p = 0; p < 3; p++) {
    const float low = mean[p] - edge_ripple[p], high = mean[p] + edge_ripple[p];
    lost[p] = .5f * dead_volts *
              (low / max(fabsf(low) + knee, dead_ripple) + high / max(fabsf(high) + knee, dead_ripple));
  }
  if (kind != THREE_PHASES) {
    const ABCurrent_s both = fromCoils(lost[0] - lost[2], lost[1] - lost[2]);
    return {both.alpha, both.beta};
  }
  return {(2 * lost[0] - lost[1] - lost[2]) / 3, (lost[1] - lost[2]) * _1_SQRT3};
}

// How far the current of each phase is from its mean when this phase switches. The PWM is centred: from the middle of
// the period, phase x is high for the time t = duty x period / 2, and its current moves by
//   (time that x is high - mean of the times that the three phases are high - what the mean voltage gives) x supply / L.
// Small on a wheel, as large as the current itself with 20 uH: the dead time then takes much less.
void MotorCharacteriser::updateEdgeRipple() {
  const float supply = driver->voltage_power_supply;
  if (kind == TWO_COILS) {  // one leg switches: the coil sees a pulse of the supply voltage, duty x period long
    dead_ripple = dead_volts / (driver->pwm_frequency * (Ld + Lq));
    for (int p = 0; p < 2; p++) {
      const float duty = fabsf(p ? motor.Ubeta : motor.Ualpha) / supply;
      edge_ripple[p] = max(0.f, supply * duty * (1 - duty) / (driver->pwm_frequency * (Ld + Lq)) - .75f * dead_ripple);
    }
    return;
  }
  if (kind == SHARED_LEG) {  // coil A between legs 0 and 2, coil B between legs 1 and 2
    const HybridStepperMotor& hybrid = static_cast<HybridStepperMotor&>(motor);
    const float duty[3] = {hybrid.Ua / supply, hybrid.Ub / supply, hybrid.Uc / supply};
    dead_ripple = dead_volts / (driver->pwm_frequency * (Ld + Lq));
    const float scale = supply / (driver->pwm_frequency * (Ld + Lq));
    const auto moved = [&](int p, int q) { return duty[p] - min(duty[p], duty[q]) - duty[p] * (duty[p] - duty[q]); };
    edge_ripple[0] = scale * moved(0, 2);
    edge_ripple[1] = scale * moved(1, 2);
    edge_ripple[2] = scale * (moved(2, 0) + moved(2, 1));
    for (float& ripple : edge_ripple) ripple = max(0.f, ripple - .75f * dead_ripple);
    return;
  }
  const BLDCMotor& three = static_cast<BLDCMotor&>(motor);
  const float duty[3] = {three.Ua / supply, three.Ub / supply, three.Uc / supply};
  const float mean = (duty[0] + duty[1] + duty[2]) / 3;
  // the current also moves during the dead time itself, and stops at 0 there: a phase near 0 loses only a part
  dead_ripple = dead_volts / (1.5f * driver->pwm_frequency * (Ld + Lq));
  const float scale = supply / (driver->pwm_frequency * (Ld + Lq));
  for (int p = 0; p < 3; p++) {
    float together = 0;
    for (float other : duty) together += min(duty[p], other) / 3;
    edge_ripple[p] = max(0.f, scale * (duty[p] - together - duty[p] * (duty[p] - mean)) - .75f * dead_ripple);
  }
}

// Stepper motors: alpha and beta are turned by 45 degrees from the two coils. So the vector that holds the rotor, along
// alpha, puts the same current in both. Along one coil, the pulses across it would pass through 0 A in the other one, where
// the loss in the dead time is not known well.
__attribute__((noinline)) ABCurrent_s MotorCharacteriser::fromCoils(float a, float b) {
  return {(a + b) * _SQRT1_2, (b - a) * _SQRT1_2};
}

// The driver is in each motor class, not in the common one.
FOCDriver* MotorCharacteriser::linkedDriver() const {
  if (kind == THREE_PHASES) return static_cast<BLDCMotor&>(motor).driver;
  if (kind == TWO_COILS) return static_cast<StepperMotor&>(motor).driver;
  return static_cast<HybridStepperMotor&>(motor).driver;
}

__attribute__((noinline)) MotorCharacteriser::Direction MotorCharacteriser::direction(float angle) {
  angle = _normalizeAngle(angle);
  return {_cos(angle), _sin(angle)};
}

__attribute__((noinline)) float MotorCharacteriser::length(float a, float b) { return _sqrt(a * a + b * b); }

/** The same angle between -pi and pi. */
__attribute__((noinline)) float MotorCharacteriser::wrap(float angle) {
  return angle - _2PI * floorf(angle / _2PI + .5f);
}

// Least squares. m: symmetric matrix of the sums, n unknowns, the right side in the last column of each row. Changed in
// place: the unknowns are first scaled to similar sizes, then taken out one by one (Gauss-Jordan).
__attribute__((noinline)) bool MotorCharacteriser::solve(float* m, int row_size, int n, float* x) {
  const int right = row_size - 1;
  for (int p = 0; p < n; p++) {  // x holds the scales until the end
    const float square = m[p * row_size + p];
    if (square <= 0) return false;
    x[p] = 1 / _sqrt(square);
  }
  for (int p = 0; p < n; p++) {
    float* row = m + p * row_size;
    for (int q = 0; q < n; q++) row[q] *= x[p] * x[q];
    row[right] *= x[p];
  }
  for (int p = 0; p < n; p++) {
    const float* pivot = m + p * row_size;
    if (pivot[p] < 1e-5f) return false;  // two unknowns that the test cannot tell apart
    for (int q = 0; q < n; q++) {
      if (q == p) continue;
      float* row = m + q * row_size;
      const float factor = row[p] / pivot[p];
      for (int c = p; c < n; c++) row[c] -= factor * pivot[c];
      row[right] -= factor * pivot[right];
    }
  }
  for (int p = 0; p < n; p++) x[p] = m[p * row_size + right] / m[p * row_size + p] * x[p];
  return true;
}

// PWM periods per step that this MCU can hold: what a step takes, measured on its longest calculations, times 2.
int MotorCharacteriser::fastestPeriods() {
  const uint32_t from = _micros();
  for (int n = 0; n < 32; n++) {
    const DQCurrent_s current = motor.current_sense->getFOCCurrents(n * .1f);
    if (motor.sensor) motor.sensor->update();
    motor.PID_current_d(current.d);
    motor.PID_current_q(current.q);
    deadTimeLoss({current.d, current.q});
    motor.setPhaseVoltage(0, 0, n * .1f);
  }
  motor.PID_current_d.reset();
  motor.PID_current_q.reset();
  return _constrain((int)((_micros() - from) / 32 * 2.f * driver->pwm_frequency * 1e-6f) + 1, 1, 8);
}

// ---------------------------------------------------------------------------------------------------------------------
// Texts
// ---------------------------------------------------------------------------------------------------------------------

const char* MotorCharacteriser::reason() const {
  switch (why) {
    case OK:
      return at == DONE ? "measured" : "in progress";
    case NOT_READY:
      return "initFOC() did not succeed, or no driver or current sense";
    case OVERCURRENT:
      return "current above the limit";
    case NO_CURRENT:
      return "not enough current: phase or current sensor open, or voltage limits too low";
    case BAD_FIT:
      return "readings that no motor explains";
    case NOT_FOLLOWED:
      return "the rotor did not turn or was not followed";
    case HALVES_DIFFER:
      return "the two halves of the test disagree";
    case TOO_SLOW:
      return "step() came too late: more PWM periods per step";
    case SENSE_WRONG:
      return "current not where the voltage puts it: check the current sensors";
    case ROTOR_TURNS:
      return "the rotor was already turning";
    case SENSOR_DIFFERS:
      return "the angle sensor did not turn as the motor: number of pole pairs, or sensor stuck";
  }
  return "";
}

#ifndef SIMPLEFOC_DISABLE_DEBUG
static void printLine(const __FlashStringHelper* name, float value, float margin, float unit) {
  SimpleFOCDebug::print(name);
  SimpleFOCDebug::print(value * unit);
  SimpleFOCDebug::println(F(" +- "), margin * unit);
}
#endif

// Small units: SimpleFOCDebug prints two decimals.
void MotorCharacteriser::print() const {
#ifndef SIMPLEFOC_DISABLE_DEBUG
  if (at != DONE) {
    SimpleFOCDebug::print(F("CHAR: Refused: "));
    SimpleFOCDebug::println(reason());
    return;
  }
  printLine(F("CHAR: R [mOhm]: "), R, R_margin, 1e3f);
  printLine(F("CHAR: Ld [uH]: "), Ld, Ld_margin, 1e6f);
  printLine(F("CHAR: Lq [uH]: "), Lq, Lq_margin, 1e6f);
  printLine(F("CHAR: KV [rpm/V]: "), motor.KV_rating, flux_margin / flux * motor.KV_rating, 1);
  if (_isset(supply_scale) && fabsf(supply_scale - 1) > SUPPLY_DOUBT)
    SimpleFOCDebug::println(F("CHAR: CHECK supply voltage, pole pairs: KV / given = "), supply_scale);
  else if (_isset(sense_scale) && fabsf(sense_scale - 1) > SENSE_DOUBT)
    SimpleFOCDebug::println(F("CHAR: CHECK current sense gain: read / real = "), sense_scale);
  printLine(F("CHAR: Inertia [mg.m2]: "), inertia, inertia_margin, 1e6f);
  printLine(F("CHAR: Dry friction [mN.m]: "), dry, dry_margin, 1e3f);
  printLine(F("CHAR: Viscous friction [uN.m.s]: "), viscous, viscous_margin, 1e6f);
#endif
}
