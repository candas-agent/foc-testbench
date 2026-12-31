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
 *                  LEVELS   twelve voltage levels               -> R, deadtime_voltage, deadtime_threshold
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
static constexpr float COILS_ANGLE = _PI_2 / 2;  // stepper motors: of alpha, from the first coil, see stepperFromLegs()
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
static constexpr float REST_LIMIT = 6;           // for the rotor to stop before the measurement [s]
static constexpr float FREE_TIME = .3f;          // slowing down without current, at most [s]
static constexpr float FOLLOW_PART = .4f;        // of the current, when the rotor starts to be followed without sensor
static constexpr uint8_t MAX_LAUNCHES = 7;

// Windows of the least squares, in blocks
static constexpr int WINDOW = 12;  // length
static constexpr int SLOPE = 3;    // a speed is the slope over 2 x 3 blocks

// ---------------------------------------------------------------------------------------------------------------------
// The three types of motor. Only the one of the program takes room in it
// ---------------------------------------------------------------------------------------------------------------------

using Legs = float[3];

// The driver and the voltages are in each motor class, not in the common one.
template <class Motor>
static FOCDriver* driverOf(FOCMotor& motor) {
  return static_cast<Motor&>(motor).driver;
}

template <class Motor>
static void legVoltages(FOCMotor& motor, Legs& legs) {
  const Motor& m = static_cast<Motor&>(motor);
  legs[0] = m.Ua, legs[1] = m.Ub, legs[2] = m.Uc;
}

static void threePhasesCurrents(const ABCurrent_s& current, Legs& legs) {
  const float beta_part = _SQRT3_2 * current.beta;
  legs[0] = current.alpha, legs[1] = beta_part - current.alpha / 2, legs[2] = -beta_part - current.alpha / 2;
}

static ABVoltage_s threePhasesFromLegs(const Legs& legs) {
  return {(2 * legs[0] - legs[1] - legs[2]) / 3, (legs[1] - legs[2]) * _1_SQRT3};
}

static float threePhasesMoved(const Legs& duty, int leg) {
  const float mean = (duty[0] + duty[1] + duty[2]) / 3;
  float together = 0;
  for (float other : duty) together += min(duty[leg], other) / 3;
  return duty[leg] - together - duty[leg] * (duty[leg] - mean);
}

const MotorCharacteriser::MotorType_s MotorCharacteriser::three_phases = {driverOf<BLDCMotor>,
                                                                          legVoltages<BLDCMotor>,
                                                                          threePhasesCurrents,
                                                                          threePhasesFromLegs,
                                                                          threePhasesMoved,
                                                                          false,  // stepper
                                                                          1.5f,   // phases
                                                                          .5f,    // supply_part
                                                                          .75f,
                                                                          1.5f};

// Stepper motors: alpha and beta are turned by 45 degrees from the two coils. So the vector that holds the rotor, along
// alpha, puts the same current in both. Along one coil, the pulses across it would pass through 0 A in the other one, where
// the loss in the dead time is not known well.
static ABVoltage_s stepperFromLegs(const Legs& legs) {
  const float a = legs[0] - legs[2], b = legs[1] - legs[2];
  return {(a + b) * _SQRT1_2, (b - a) * _SQRT1_2};
}

// Two H-bridges, one leg of each switches: "leg" 0 is the first coil, 1 the second, there is no third.
static void twoCoilsVoltages(FOCMotor& motor, Legs& legs) {
  legs[0] = motor.Ualpha, legs[1] = motor.Ubeta, legs[2] = 0;
}

static void twoCoilsCurrents(const ABCurrent_s& current, Legs& legs) {
  legs[0] = (current.alpha - current.beta) * _SQRT1_2, legs[1] = (current.alpha + current.beta) * _SQRT1_2, legs[2] = 0;
}

static float twoCoilsMoved(const Legs& duty, int leg) {  // a pulse of the supply voltage, duty x period long
  return fabsf(duty[leg]) * (1 - fabsf(duty[leg]));
}

const MotorCharacteriser::MotorType_s MotorCharacteriser::two_coils = {driverOf<StepperMotor>,
                                                                       twoCoilsVoltages,
                                                                       twoCoilsCurrents,
                                                                       stepperFromLegs,
                                                                       twoCoilsMoved,
                                                                       true,  // stepper
                                                                       1,     // phases
                                                                       1,     // supply_part
                                                                       _SQRT1_2,
                                                                       _SQRT2};

// Three phase driver: coil A between legs 0 and 2, coil B between legs 1 and 2, which carries both currents back.
static void sharedLegCurrents(const ABCurrent_s& current, Legs& legs) {
  twoCoilsCurrents(current, legs);
  legs[2] = -legs[0] - legs[1];
}

static float sharedLegMoved(const Legs& duty, int leg) {
  const auto moved = [&](int p, int q) { return duty[p] - min(duty[p], duty[q]) - duty[p] * (duty[p] - duty[q]); };
  return leg < 2 ? moved(leg, 2) : moved(2, 0) + moved(2, 1);
}

const MotorCharacteriser::MotorType_s MotorCharacteriser::shared_leg = {driverOf<HybridStepperMotor>,
                                                                        legVoltages<HybridStepperMotor>,
                                                                        sharedLegCurrents,
                                                                        stepperFromLegs,
                                                                        sharedLegMoved,
                                                                        true,  // stepper
                                                                        1,     // phases
                                                                        .5f,   // supply_part
                                                                        _SQRT1_2 / 2,
                                                                        1.06f};

// ---------------------------------------------------------------------------------------------------------------------
// Start, stop, one step
// ---------------------------------------------------------------------------------------------------------------------

bool MotorCharacteriser::run(float limit, int periods) {
  driver = motor_type.driver(motor);
  if (!driver || !motor.current_sense) {
    refusal_cause = NOT_READY;
    return false;
  }
  if (periods < 1) periods = findPeriods();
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
  return stage == DONE;
}

void MotorCharacteriser::start(float step_seconds, float limit) {
  measure_limit = _isset(limit) ? limit : motor.current_limit;
  test_current = TEST_PART * measure_limit;
  step_time = step_seconds;
  seconds = 0;
  tries = 0;
  current_offset = current_prev = {0, 0};
  current_noise = 0;
  refusal_cause = OK;
  weaker = ramp_waits = 0;
  launch_part = 1;
  longer = false;
  driver = motor_type.driver(motor);
  if (!motor.current_sense || !driver || motor.motor_status != FOCMotorStatus::motor_ready) {
    refusal_cause = NOT_READY;
    stage = REFUSED;
    return;
  }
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

  enableMotor();
  startRest();
}

bool MotorCharacteriser::step() {
  if (stage >= DONE) return false;

  if (stage == COAST) {  // the driver is off and the rotor may still turn fast: longer pause at each try
    step_count++;
    seconds += step_time;
    if (step_count * step_time > .4f * max(1, tries + ramp_waits)) {
      enableMotor();
      if (tries)
        startRamp();
      else
        startRest();
    }
    return true;
  }

  // 1. the reading
  Reading_s reading;
  reading.now = motor.current_sense->getABCurrents(motor.current_sense->getPhaseCurrents());
  if (motor_type.stepper) {
    const ABVoltage_s turned = motor_type.fromLegs({reading.now.alpha, reading.now.beta, 0});
    reading.now = {turned.alpha, turned.beta};
  }
  reading.time = step_count * step_time;
  step_count++;
  seconds += step_time;
  if (stage == REST) {
    if (getMagnitude(reading.now.alpha, reading.now.beta) > measure_limit) {
      // a rotor that turns fast is short-circuited by the driver: let it slow down alone
      if (seconds > REST_LIMIT) return refuse(ROTOR_TURNS);
      motor.disable();
      startStage(COAST);
      return true;
    }
    measureOffsets(reading.now);
    return stage < DONE;
  }
  addScaled(reading.now, -1, current_offset);
  reading.size_squared = reading.now.alpha * reading.now.alpha + reading.now.beta * reading.now.beta;

  // the same without most of the noise, for the checks
  const float share = min(1.f, step_time / .005f);
  lowPass(steady_current.alpha, reading.now.alpha, share);
  lowPass(steady_current.beta, reading.now.beta, share);

  // 2. too much current: stop, or start again more gently
  if (reading.size_squared > measure_limit * measure_limit) {
    if (stage == TURN) return launchWeaker(OVERCURRENT);
    // in the ramp after a pause: the rotor still turns and makes this current itself, wait longer
    if (stage == RAMP && tries && ++ramp_waits < 8) return launchAgain();
    return refuse(OVERCURRENT);
  }

  // 3. what happened between the last reading and this one. A new voltage only shows after `sensing_delay` steps more
  reading.middle = {(reading.now.alpha + current_prev.alpha) / 2, (reading.now.beta + current_prev.beta) / 2};
  reading.voltage = {voltage_sent.alpha + sensing_delay * (voltage_sent_prev.alpha - voltage_sent.alpha),
                     voltage_sent.beta + sensing_delay * (voltage_sent_prev.beta - voltage_sent.beta)};

  // 4. the stage: it uses the reading, and gives the next voltage
  if (stage == TURN) return turnRotor(reading);
  Command_s command = {0, 0, 0};
  bool goes_on = true;
  switch (stage) {
    case RAMP:
      goes_on = rampVoltage(reading, command);
      break;
    case HOLD:
      goes_on = holdRotor(reading, command);
      break;
    case LEVELS:
      goes_on = measureLevels(reading, command);
      break;
    case PULSES:
      goes_on = measurePulses(reading, command);
      break;
    default:  // STILL. At the first launch the rotor is already in place
      command.d = held_voltage;
      if (reading.time <= (tries ? .5f : .15f)) break;
      // a sensor that died meanwhile: with the current loop it would be dangerous
      if (steady_current.alpha <
          max(.5f * test_current, .9f * getMagnitude(steady_current.alpha, steady_current.beta))) {
        if (reading.time < 2) break;
        return refuse(SENSE_WRONG);
      }
      // launched before: the same voltage must still give the same current, else the supply changed
      const float expected = phase_resistance * steady_current.alpha + getDeadtimeLoss(steady_current).alpha;
      if (tries && relativeError(expected, held_voltage) > .12f) {
        if (reading.time < 2) break;
        return refuse(HALVES_DIFFER);
      }
      launchRotor();
  }
  if (!goes_on) return false;
  if (stage == RAMP || stage == HOLD || stage == STILL) dampRotor(reading, command);
  current_prev = reading.now;
  setVoltage(command);
  return true;
}

void MotorCharacteriser::startStage(Stage new_stage) {
  stage = new_stage;
  step_count = 0;
  edge_ripple[0] = edge_ripple[1] = edge_ripple[2] = deadtime_ripple = 0;
  time_at_limit = 0;
}

bool MotorCharacteriser::refuse(RefusalCause cause) {
  refusal_cause = cause;
  stage = REFUSED;
  restoreMotor();
  return false;
}

void MotorCharacteriser::enableMotor() {
  motor.enable();
  motor.setPhaseVoltage(0, 0, 0);
  voltage_sent = voltage_sent_prev = {0, 0};
  current_prev = {0, 0};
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
void MotorCharacteriser::measureOffsets(const ABCurrent_s& raw) {
  addScaled(current_offset, 1, raw);
  if (step_count > 1) {
    const float a = raw.alpha - current_prev.alpha, b = raw.beta - current_prev.beta;
    current_noise += a * a;
    rest_moves -= .6f * (a * a + b * b);  // .5 takes out the noise, a little more to be sure
  }
  rest_moves += raw.alpha * raw.alpha + raw.beta * raw.beta;
  current_prev = raw;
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
        refuse(ROTOR_TURNS);
        return;
      }
      startRest();
      return;
    }
    // small current for these sensors: longer, for the noise to cancel
    patience = _constrain(current_noise / (USUAL_NOISE * test_current), 1.f, MOST_PATIENCE);
    steps_per_block = max(4, (int)(_sqrt(patience) * getPace() * BLOCK_TIME / step_time + .5f));
    block_time = steps_per_block * step_time;
    current_prev = steady_current = {0, 0};
    rotor_placed = false;
    low_voltage = 0;  // not known yet
    startRamp();
  }
}

void MotorCharacteriser::startRest() {
  current_offset = {0, 0};
  current_noise = rest_moves = 0;
  startStage(REST);
}

__attribute__((noinline)) void MotorCharacteriser::startRamp() {
  held_voltage = FIRST_VOLTAGE * driver->voltage_power_supply;
  startStage(RAMP);
}

// RAMP: the voltage rises, always in the same proportion, until the current is there: no need to know the resistance.
// Done twice. First at 120 degrees and up to 40 % of the current, for the rotor to come. Then in place, from nothing up
// to the full current: the rotor no longer moves, so the voltages seen are those of the current alone.
bool MotorCharacteriser::rampVoltage(const Reading_s& reading, Command_s& command) {
  held_voltage *= 1 + step_time / RAMP_TIME;
  command.d = held_voltage;
  command.angle = rotor_placed ? 0 : FIRST_ANGLE;

  // never far above a voltage known to be safe
  const float highest = tries ? 1.5f * (phase_resistance * test_current + 1.5f * deadtime_voltage)
                              : min(.6f * motor.voltage_limit, 1.5f * motor.voltage_sensor_align);
  if (held_voltage < highest) {
    time_at_limit = 0;
  } else {
    held_voltage = highest;
    time_at_limit += step_time;
  }
  if (time_at_limit > .3f) {
    if (rotor_placed) return refuse(NO_CURRENT);
    startStage(HOLD);  // a rotor that still swings takes a part of the voltage: go on
  }

  const float enough = rotor_placed ? 1 : .16f;  // part of the current, squared
  if (reading.size_squared > enough * test_current * test_current && (!tries || held_voltage > low_voltage))
    startStage(HOLD);
  return true;
}

// HOLD: constant voltage, not constant current. A rotor that swings makes its own current, which brakes it when the
// voltage is constant; a current loop would cancel this current, and the swings would last.
bool MotorCharacteriser::holdRotor(const Reading_s& reading, Command_s& command) {
  command.d = held_voltage;
  command.angle = rotor_placed ? 0 : FIRST_ANGLE * max(0.f, 1 - reading.time / .4f);  // from 120 degrees to 0
  if (reading.time <= (rotor_placed ? HOLD_TIME : FIRST_PLACE_TIME)) return true;

  // rotor in place: the current must be along the voltage, else a sensor is dead, swapped or inverted
  // (looked at before the way down below: small currents are full of noise)
  const bool way_down = rotor_placed && !tries && low_voltage > 0;
  if (rotor_placed && !way_down &&
      steady_current.alpha < .92f * getMagnitude(steady_current.alpha, steady_current.beta)) {
    if (tries && reading.time < 2) return true;  // launched before, it may swing for longer
    return refuse(SENSE_WRONG);
  }
  if (tries) {
    startStage(STILL);  // R and L are known already
  } else if (rotor_placed) {
    // Down to a quarter of the current: under it, the dead time takes nearly everything. Lowest level of LEVELS. On the
    // way down, in place: a rotor that swings, during the ramp, would give another voltage
    if (!way_down) low_voltage = held_voltage;
    low_voltage *= 1 - step_time / RAMP_TIME;
    command.d = low_voltage;
    if (low_voltage < .01f * held_voltage) return refuse(SENSE_WRONG);  // a current without voltage: stuck reading
    if (reading.size_squared > .06f * test_current * test_current) return true;
    memset(&work, 0, sizeof work);
    startStage(LEVELS);
  } else {
    rotor_placed = true;
    startRamp();
  }
  return true;
}

// RAMP, HOLD and STILL, for motors of low resistance: a rotor that swings adds its own current to that of the voltage,
// and a rotor that moved during the ramp left the voltage too high. Above the test current the voltage acts like a
// resistance, and comes down.
void MotorCharacteriser::dampRotor(const Reading_s& reading, Command_s& command) {
  const float size = _sqrt(reading.size_squared), most = (stage == RAMP || rotor_placed ? 1 : .5f) * test_current;
  if (size <= most) return;
  const float resistance = .5f * held_voltage / test_current * (1 - most / size);
  const DQCurrent_s current = getDQCurrents(reading.now, command.angle);
  command.d -= resistance * current.d;
  command.q -= resistance * current.q;
  if (stage != STILL) held_voltage *= 1 - (size / most - 1) * step_time / .02f;
}

// LEVELS: twelve voltages from the highest to the lowest and back, twice. The mean voltage and current of each go into
// the sums of solveResistance(). Down then up, so that a slow change (heating) does not look like a resistance.
bool MotorCharacteriser::measureLevels(const Reading_s& reading, Command_s& command) {
  static const uint8_t height[12] = {15, 11, 8, 5, 2, 0, 0, 2, 5, 8, 11, 15};  // 0: low_voltage, 15: held_voltage
  const int steps = (int)(patience * LEVEL_TIME / step_time);
  const int level = (int)((step_count - 1) / steps), step_in_level = (int)((step_count - 1) % steps);
  if (level >= 24) {
    if (!solveResistance()) return refuse(BAD_FIT);
    memset(&work, 0, sizeof work);
    axis = 0;
    pulse_part = 1;
    startStage(PULSES);
    command.d = held_voltage - .4f * phase_resistance * test_current;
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
    if (current < .02f * test_current) return refuse(NO_CURRENT);
    const float row[4] = {1, current, -1 / current, voltage};  // see solveResistance()
    addRow(work.level[level / 6][0], row, 4);
  }
  return true;
}

// Least squares of   voltage = x0 + R x current - x2 / current   over the levels.
//
// Below, U = deadtime_voltage and k = deadtime_threshold.
// Phase A carries all the current, B and C half of it back. Each phase loses U x i / (|i| + k), about U (1 - k / |i|)
// when i is large. Seen along phase A:
//   voltage = R i + 4/3 U (1 - 3/2 k / i),   so x0 = 4/3 U and x2 = 2 U k.
// Stepper motor, see stepperFromLegs(): each coil carries i / sqrt(2).
//   two H-bridges, one leg of each switches:   voltage = R i + sqrt(2) U (1 - sqrt(2) k / i)
//   shared leg, which carries sqrt(2) i:       voltage = R i + 2 sqrt(2) U (1 - 1.06 k / i)
bool MotorCharacteriser::solveResistance() {
  float sums[4][4], x[3];
  addParts(work.level[0][0], 16, 0, LEVEL_PARTS, sums[0]);
  if (!solveLevels(sums, x)) return false;
  phase_resistance = x[1];
  deadtime_voltage = motor_type.voltage_ratio * x[0];
  deadtime_threshold = x[0] > 0 ? max(.003f * test_current, x[2] / x[0] / motor_type.threshold_ratio) : test_current;

  // margin: the same without one of the four parts, each in turn
  float without[LEVEL_PARTS];
  for (int part = 0; part < LEVEL_PARTS; part++) {
    float y[3];
    addParts(work.level[0][0], 16, 0, LEVEL_PARTS, sums[0], part);
    if (!solveLevels(sums, y)) return false;
    without[part] = y[1];
  }
  phase_resistance_margin = getMagnitude(3.2f * standardError(without, LEVEL_PARTS), .004f * phase_resistance);
  return true;
}

bool MotorCharacteriser::solveLevels(const float (&sums)[4][4], float (&x)[3]) {
  float m[4][4];
  memcpy(m, sums, sizeof m);
  if (!solveEquations(m, 3, x)) return false;
  if (x[0] <= 0 || x[2] <= 0) {  // no curve seen: a straight line
    memcpy(m, sums, sizeof m);
    x[2] = 0;
    if (!solveEquations(m, 2, x)) return false;
    if (x[0] < 0) x[0] = 0;
  }
  return x[1] > 0;
}

int MotorCharacteriser::getHalfPulseSteps(int axis) const {
  return max(5, (int)(pulse_part * (axis ? getPace() * PULSE_TIME_Q : PULSE_TIME_D) / step_time + .5f));
}

// PULSES: the voltage goes up and down a little around its steady value, and the current follows at a rate that depends
// on the inductance. Along the magnets (axis 0), then across (axis 1), always with the steady current that holds the
// rotor.
bool MotorCharacteriser::measurePulses(const Reading_s& reading, Command_s& command) {
  const int half = getHalfPulseSteps(axis), half_pulses = (int)(patience / pulse_part * HALF_PULSES);
  const int pulse = (int)((step_count - 1) / half);
  if (pulse >= half_pulses) {
    step_count = 0;
    command.d = held_voltage;
    if (axis) {
      // Small L / R: the current was steady most of the time, and that time only adds the errors of R and of the dead
      // time. Once more, with pulses of about 1.5 L / R
      const bool solved = solveInductance();
      const float part = solved ? 1.5f * motor.phase_inductance / phase_resistance / PULSE_TIME_D : .3f;
      if (pulse_part == 1 && part < .6f) {
        pulse_part = max(.2f, part);
        memset(&work, 0, sizeof work);
        axis = 0;
        return true;
      }
      if (!solved) return refuse(BAD_FIT);
      startStage(STILL);
    }
    axis++;
    return true;
  }

  // the reading shows the voltage of the step before: half a pulse that this reading ends
  const int seen = step_count < 2 ? 0 : (int)((step_count - 2) / half);
  const int used = seen % half_pulses - HALF_PULSES_UNUSED;
  if (used >= 0) {
    const float sign = seen & 1 ? 1 : -1;  // up and down are added, so what is constant cancels
    const auto along = [&](const auto& vector) { return axis ? vector.beta : vector.alpha; };
    const float sent = along(voltage_sent);
    const float on_inductance =
        sign * (sent - phase_resistance * along(reading.middle) - along(getDeadtimeLoss(reading.middle)));
    const float voltage_change = sign * (sent - along(voltage_sent_prev));
    const float current_change = sign * (along(reading.now) - along(current_prev));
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

  const float swing = PULSE_PART * phase_resistance * test_current;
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
  float late[2], inductance[2], margin[2], sums[6];
  for (int a = 0; a < 2; a++) {
    addParts(work.pulse[a][0], 6, 0, PULSE_PARTS, sums);
    if (!solvePulses(sums, late[a])) return false;
  }
  sensing_delay = _constrain((late[0] + late[1]) / 2, 0, 2);

  for (int a = 0; a < 2; a++) {
    // with all the parts, then, for the margin, without one of them, each in turn
    float without[PULSE_PARTS];
    for (int part = -1; part < PULSE_PARTS; part++) {
      addParts(work.pulse[a][0], 6, 0, PULSE_PARTS, sums, part);
      if (sums[2] <= 0) return false;
      (part < 0 ? inductance[a] : without[part]) = (sums[0] - sensing_delay * sums[1]) / sums[2] * step_time;
    }
    margin[a] = 2.4f * standardError(without, PULSE_PARTS);
  }
  axis_inductance.d = inductance[0];
  axis_inductance.q = inductance[1];
  axis_inductance_margin.d = getMagnitude(margin[0], .025f * axis_inductance.d);
  axis_inductance_margin.q = getMagnitude(margin[1], .025f * axis_inductance.q);
  if (axis_inductance.d <= 0 || axis_inductance.q <= 0 || axis_inductance_margin.d > .3f * axis_inductance.d ||
      axis_inductance_margin.q > .3f * axis_inductance.q)
    return false;

  motor.phase_resistance = phase_resistance;
  motor.axis_inductance = axis_inductance;
  motor.phase_inductance = (axis_inductance.d + axis_inductance.q) / 2;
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
void MotorCharacteriser::launchRotor() {
  turn_start_us = _micros();
  turn_start_seconds = seconds;
  tries++;
  if (tries > MAX_LAUNCHES) {
    refuse(NOT_FOLLOWED);
    return;
  }
  // where the rotor is
  following = false;
  rotor_angle = rotor_speed = rotor_accel = accel_per_amp = 0;
  emf_speed = emf_angle_prev = sensor_error = 0;
  angle_error_squared = 1;
  blocks = good_blocks = bad_blocks = 0;
  if (with_sensor) {
    motor.sensor->update();
    sensor_angle = getSensorAngle();
  }
  // the errors of (1) that look like a back-EMF: rest of the dead time, resistance, offset, noise through L di/dt
  emf_visible = 3 * (.05f * deadtime_voltage + .02f * phase_resistance * test_current + .03f +
                     1.4f * axis_inductance.q * current_noise / block_time);

  // what is sent
  launch_accel = MAX_SPEED / (1 << tries);  // slower at each try
  vector_angle = vector_speed = lead_angle = 0;
  push_direction = 1;
  reversals = 0;
  current_level = id_wanted = iq_wanted = 0;
  current_level_limit = launch_part * test_current;
  emf_per_speed = emf_forward = emf_forward_angle = 0;
  voltage_size = time_not_following = 0;
  voltage_room = min(motor.voltage_limit, motor_type.supply_part * driver->voltage_limit);
  emf_limit = getEmfLimit();
  emf_target = min(emf_limit, .12f * driver->voltage_power_supply);

  // sums
  steps_in_block = 0;
  emf_sum = current_sum = {0, 0};
  block_start_current = current_prev;
  rows = 0;
  mechanical_angle = row_angle_prev = saliency_angle_prev = 0;
  bin = 0;
  windows_per_bin = 32;
  memset(work.bins, 0, sizeof work.bins);
  zero_count = 0;
  first_zero_error = 0;
  memset(zero_sums, 0, sizeof zero_sums);

  motor.PID_current_d.reset();
  motor.PID_current_q.reset();
  startStage(TURN);
}

// The current got away while turning: once more with 60 % of the current, three times at most. The rotor is held again
// first, which shows a dead sensor.
bool MotorCharacteriser::launchWeaker(RefusalCause cause) {
  if (++weaker > 3) return refuse(cause);
  launch_part *= .6f;
  return launchAgain();
}

bool MotorCharacteriser::launchAgain() {
  if (seconds > 30) return refuse(NOT_FOLLOWED);
  motor.disable();
  startStage(COAST);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Rotor turning: one step
// ---------------------------------------------------------------------------------------------------------------------

// TURN. At each step the current loop sends a voltage. At the end of each block (about 1 ms) the back-EMF of the block
// tells where the rotor is, and what to do next.
bool MotorCharacteriser::turnRotor(const Reading_s& reading) {
  // (1), without the inductance: its part only depends on the current at both ends of the block
  const ABVoltage_s lost = getDeadtimeLoss(reading.middle);
  addScaled(emf_sum, 1, reading.voltage);
  addScaled(emf_sum, -1, lost);
  addScaled(emf_sum, -phase_resistance, reading.middle);
  addScaled(current_sum, 1, reading.middle);
  steps_in_block++;
  if (steps_in_block == steps_per_block) {
    endOfBlock(reading);
    if (stage != TURN) return stage < DONE;  // finished, refused, or to be launched again
  }

  updateVector();
  const DQCurrent_s current = getDQCurrents(reading.now, vector_angle);
  const DQCurrent_s wanted = updateCurrentTarget();

  // current loop of the library, plus what is known in advance: the other axis, the back-EMF
  Command_s command;
  command.d = motor.PID_current_d(wanted.d - current.d);
  command.q = motor.PID_current_q(wanted.q - current.q);
  float usual = 2 * (phase_resistance * test_current + 1.5f * deadtime_voltage) + emf_visible;
  // a stepper motor has a large back-EMF for its resistance, and changes speed fast: what is given in advance is late
  if (motor_type.stepper) usual += .4f * min(emf_forward, emf_limit);
  const bool pushes_hard = getMagnitude(command.d, command.q) > usual;
  const float inductance_speed = (axis_inductance.d + axis_inductance.q) / 2 * vector_speed;
  command.d -= inductance_speed * wanted.q;
  command.q += inductance_speed * wanted.d;
  if (emf_forward > emf_visible / 3) {
    const SinCos_s dir = getSinCos(emf_forward_angle + _PI_2 +
                                   (following ? rotor_speed : vector_speed) *
                                       (steps_in_block + steps_per_block * .5f + 1.5f) * step_time -
                                   vector_angle - vector_speed * step_time * 1.5f);
    command.d += emf_forward * dir.cosine;
    command.q += emf_forward * dir.sine;
  }
  voltage_size = getMagnitude(command.d, command.q);

  // The current no longer follows what is asked: a sensor that died or a phase that opened. Nothing else would stop the
  // voltage from rising, the overcurrent stop reads the same sensors.
  const bool far = getMagnitude(wanted.d - current.d, wanted.q - current.q) > .8f * test_current;
  time_not_following = max(0.f, time_not_following + (pushes_hard || far ? step_time : -step_time));
  if (time_not_following > .001f) return launchWeaker(SENSE_WRONG);

  current_prev = reading.now;
  command.angle = _normalizeAngle(vector_angle + vector_speed * step_time * 1.5f);  // where it will be when it acts
  setVoltage(command);
  // after the new voltage: a slow sensor (I2C) must not make it late
  if (with_sensor) readSensor();
  return true;
}

// Angle and speed of the frame of the current vector for this step.
void MotorCharacteriser::updateVector() {
  if (following) {  // on the rotor. rotor_angle is already one block ahead of the middle of the last block
    rampTo(lead_angle, 0, 60 * step_time);
    vector_speed = rotor_speed;
    vector_angle = rotor_angle - rotor_speed * block_time +
                   rotor_speed * (steps_in_block + steps_per_block * .5f) * step_time + lead_angle;
  } else if (with_sensor) {
    vector_angle = sensor_angle + sensor_error;
    vector_speed = max(rotor_speed, 0.f);
  } else if (current_level >= current_level_limit) {  // the vector turns alone, once it has all its current
    vector_speed += launch_accel * step_time;
    vector_angle = centerAngle(vector_angle + vector_speed * step_time);
  }
  current_level = min(current_level_limit, current_level + test_current * step_time / .1f);
  vector_angle = centerAngle(vector_angle);
}

// Current to ask for, in the frame of the vector. Vector that turns alone: all along it. Rotor known: across the
// magnets, one way then the other, and a little along them, which makes Ld - Lq act.
// Pushed back at speed, the rotor would send its energy to the supply, and a lab supply does not take it: the bus voltage
// rises. So it is braked only as much as the resistance can take:  back-EMF x iq < R x current^2,  with the rest of the
// current along the magnets, where it makes heat and no torque. (The dead time takes voltage, but no energy.)
DQCurrent_s MotorCharacteriser::updateCurrentTarget() {
  if (!following && !with_sensor) return {current_level, 0};
  const float most_change = test_current * step_time / .004f;
  float iq_part = .95f, id_part = .3f;
  if (push_direction < 0) {
    iq_part = min(iq_part, .65f * phase_resistance * current_level / max(emf_forward, emf_visible));
    id_part = max(id_part, .9f * (1 - iq_part * iq_part));
    // every other time, no current at all: only the friction slows the rotor, and no error of the torque hides it
    if (reversals % 2 == 0 && (blocks - reversal_block) * block_time < FREE_TIME) iq_part = id_part = 0;
  }
  rampTo(id_wanted, id_part * current_level, most_change);
  rampTo(iq_wanted, push_direction * iq_part * current_level, most_change);
  return getDQCurrents({id_wanted, iq_wanted}, lead_angle);
}

// The sensor, and its error against the back-EMF, taken as
//   error = zero - speed x lag + once per turn (magnet or disc off centre, sine and cosine)
// Least squares over the test, solved in finishTest(). The speed is divided by 256 to keep the sums of similar sizes.
void MotorCharacteriser::readSensor() {
  motor.sensor->update();
  sensor_angle = getSensorAngle();
  if (following && blocks * block_time > SETTLING_TIME && emf_forward > 1.5f * emf_visible) {
    // rotor_angle: middle of the block in progress
    const float error =
        sensor_angle - (rotor_angle - rotor_speed * block_time / 2 + rotor_speed * steps_in_block * step_time);
    if (!zero_count) first_zero_error = error;
    const SinCos_s dir = getSinCos(motor.sensor->getMechanicalAngle());
    const float x[5] = {1, rotor_speed / 256, dir.cosine, dir.sine, centerAngle(error - first_zero_error)};
    zero_count++;
    addRow(zero_sums[0], x, 5);
  }
}

// ---------------------------------------------------------------------------------------------------------------------
// Rotor turning: end of a block
// ---------------------------------------------------------------------------------------------------------------------

void MotorCharacteriser::endOfBlock(const Reading_s& reading) {
  // mean of the block. The back-EMF turned meanwhile, so its mean is shorter by sin(x) / x, x = half of the angle
  const float half_turned = fabsf(vector_speed) * block_time / 2;
  const float shorter = 1 - half_turned * half_turned / 6;
  const float scale = 1 / (steps_per_block * shorter);
  ABVoltage_s emf = {0, 0};
  addScaled(emf, scale, emf_sum);
  addScaled(emf, -axis_inductance.q / (block_time * shorter), reading.now);
  addScaled(emf, axis_inductance.q / (block_time * shorter), block_start_current);
  ABCurrent_s mean_current = {0, 0};
  addScaled(mean_current, scale, current_sum);
  const float emf_size = getMagnitude(emf.alpha, emf.beta);
  // the rotor is 90 degrees behind its back-EMF. _atan2(0, 0) can be NaN
  const float emf_angle = emf_size > 0 ? _atan2(-emf.alpha, emf.beta) : 0;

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
  if (stage != TURN) return;
  updateFeedForward(emf_size);
  rotor_angle = centerAngle(rotor_angle + rotor_speed * block_time);  // for the next block
}

// Angle, speed and acceleration of the rotor, from the back-EMF or the sensor.
void MotorCharacteriser::trackRotor(const ABCurrent_s& mean_current, float emf_size, float emf_angle, bool by_sensor) {
  const float error = centerAngle(emf_angle - rotor_angle), rotor_speed_prev = rotor_speed;
  // Halls give no speed before their second step: the back-EMF does
  if (emf_size > emf_visible)
    lowPass(emf_speed, centerAngle(emf_angle - emf_angle_prev) / block_time, .3f);
  else
    emf_speed = 0;
  emf_angle_prev = emf_angle;

  if (by_sensor) {
    if (fabsf(rotor_speed) < 5)
      sensor_error *= .95f;  // rotor stopped: no back-EMF, only the current that sets in
    else if (emf_size > emf_visible)
      sensor_error += .2f * centerAngle(emf_angle - sensor_angle - sensor_error);
    rotor_angle = centerAngle(sensor_angle + sensor_error);
    // an encoder that trembles on an edge announces absurd speeds: never far above what the back-EMF allows
    const float fastest = following ? 2 * (emf_size + emf_visible) / emf_per_speed : MAX_SPEED;
    float sensor_speed = motor.sensor_direction * motor.pole_pairs * motor.sensor->getVelocity();
    sensor_speed = _constrain(sensor_speed, -fastest, fastest);
    lowPass(rotor_speed, sensor_speed, SENSOR_SPEED_GAIN);
    if (blocks <= 4) rotor_speed = 0;
    angle_error_squared = 0;

  } else if (!following && angle_error_squared > .6f && emf_size > emf_visible) {  // first sight of the back-EMF
    rotor_angle = emf_angle;
    rotor_speed = vector_speed;
    angle_error_squared = .5f;

  } else if (emf_size > emf_visible / 2) {
    // The current says in advance how the speed changes. How much an ampere accelerates the rotor is learnt on the way.
    // So the gains stay small, and the noise too
    const float iq = getDQCurrents(mean_current, rotor_angle).q;
    if (following)
      accel_per_amp = max(0.f, accel_per_amp + .15f * SPEED_GAIN * error / (block_time * block_time) * iq /
                                                   (test_current * test_current));
    rotor_angle += ANGLE_GAIN * error;
    rotor_speed += SPEED_GAIN * error / block_time + accel_per_amp * iq * block_time;
    lowPass(angle_error_squared, error * error, 1 / 16.f);

  } else {
    angle_error_squared = 1;
  }
  lowPass(rotor_accel, (rotor_speed - rotor_speed_prev) / block_time, 1 / 8.f);
}

// Launch: is the back-EMF clear enough to follow the rotor with it? It must be so for several blocks in a row.
void MotorCharacteriser::waitForEmf(float emf_size, float emf_angle) {
  const bool agrees =
      with_sensor ? emf_size > 2 * emf_visible && fabsf(sensor_error) < 1.2f : rotor_speed > .3f * vector_speed;
  const bool clear = emf_size > emf_visible && angle_error_squared < .05f && max(rotor_speed, emf_speed) > 0 && agrees;
  good_blocks = clear ? good_blocks + 1 : 0;

  // the current rises until the rotor starts: enough, if it then speeds up fast
  if (motor_type.stepper && with_sensor)
    current_level_limit = rotor_speed > 50 ? current_level : launch_part * test_current;

  if (good_blocks > (with_sensor ? 3 : 20)) {
    following = true;
    rotor_angle = emf_angle;
    if (with_sensor && rotor_speed < .1f * emf_speed) rotor_speed = emf_speed;
    emf_per_speed = emf_size / rotor_speed;
    blocks = 0;
    // without sensor the current was along the vector: it goes on from there, without a jump, and the vector then comes
    // on the rotor little by little
    lead_angle = with_sensor ? 0 : centerAngle(vector_angle - emf_angle);
    if (!with_sensor) {
      const SinCos_s dir = getSinCos(lead_angle);
      id_wanted = current_level * dir.cosine;
      iq_wanted = current_level * dir.sine;
      // gently at first: how fast an ampere accelerates this rotor is not known. chooseDirection() raises it if it is slow
      current_level = current_level_limit = (motor_type.stepper ? .15f : FOLLOW_PART) * current_level;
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
  if (motor_type.stepper && by_sensor && fabsf(rotor_speed) < 5 && (blocks - reversal_block) * block_time > .3f) {
    launch_part = 1;
    launchAgain();
    return;
  }
  const DQCurrent_s current = getDQCurrents(mean_current, emf_angle);
  const float time = blocks * block_time, time_same_way = (blocks - reversal_block) * block_time;
  if (time > SETTLING_TIME) saveBlock(current, emf_size, emf_angle);

  emf_limit = getEmfLimit();  // less current leaves more voltage for the speed
  // Light rotor: each run must last long enough to be followed. First more speed (below), then less current
  const float swing_time = getPace() * SWING_TIME, less = motor_type.stepper ? .85f : .95f;
  const float emf_change = emf_per_speed * fabsf(rotor_accel) * swing_time;
  if (blocks > 8 && emf_change > emf_limit)
    current_level_limit = max((motor_type.stepper ? .03f : .15f) * test_current, less * current_level_limit);
  // but enough to beat the friction: more again if the rotor no longer speeds up
  const float most = launch_part * test_current;
  const bool barely_speeds_up = emf_per_speed * rotor_accel * swing_time < .3f * emf_limit;
  if (push_direction > 0 && time_same_way > .01f && barely_speeds_up)
    current_level_limit = min(most, 1.05f * current_level_limit);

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
      finishTest();
    else
      launchAgain();
  }
}

// Back-EMF that the supply still allows, once the resistance and the dead time have taken their part.
float MotorCharacteriser::getEmfLimit() const {
  return max(1.5f * emf_visible, .65f * voltage_room - phase_resistance * current_level_limit - deadtime_voltage);
}

// Back-EMF given in advance to the current loop. A smoothed value: the one of the last block, fed back block by block,
// would make the current swing.
void MotorCharacteriser::updateFeedForward(float emf_size) {
  if (following) {
    const float before = emf_forward;
    if (rotor_speed * emf_per_speed > .4f * emf_size) lowPass(emf_per_speed, emf_size / rotor_speed, 1 / 16.f);
    emf_forward = emf_per_speed * rotor_speed;
    // At first the speed is not known well enough, the back-EMF is. Never up quickly: with a dead current sensor the
    // back-EMF seen grows with the voltage, and the voltage would grow with it
    if (blocks < 50)
      emf_forward = min(_constrain(emf_forward, emf_size - emf_visible / 2, emf_size + emf_visible / 2),
                        before + .4f * emf_visible);
  } else {  // here emf_per_speed holds the smoothed back-EMF itself: the speed is not known yet
    lowPass(emf_per_speed, emf_size, 1 / 4.f);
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
  Block_s& row = history[rows % HISTORY];
  const float expected = rotor_speed * block_time;
  const float turned = rows ? expected + centerAngle(emf_angle - row_angle_prev - expected) : 0;
  row_angle_prev = emf_angle;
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
    Block_s& middle = history[(rows - 2) % HISTORY];
    const float angle = (axis_inductance.d - axis_inductance.q) * (current.d - history[(rows - 3) % HISTORY].id) /
                        (2 * block_time * middle.emf);
    middle.turned += angle - saliency_angle_prev;
    middle.mechanical += (angle - saliency_angle_prev) / motor.pole_pairs;
    saliency_angle_prev = angle;
  }
  if (rows >= WINDOW + 2 * SLOPE + 3) addWindow();
}

// The block that ended n blocks ago.
const MotorCharacteriser::Block_s& MotorCharacteriser::getBlock(long n) const {
  return history[(rows - 1 - n) % HISTORY];
}

// Speed n blocks ago: slope of the angle, least squares over 2 x SLOPE blocks. 28 = sum of h^2, h from -3 to 3.
__attribute__((noinline)) float MotorCharacteriser::getBlockSpeed(long n) const {
  float sum = 0, after = 0, before = 0;
  for (int h = 1; h <= SLOPE; h++) {
    after += getBlock(n - h).turned;
    before += getBlock(n + h - 1).turned;
    sum += h * (after + before);
  }
  return sum / (28 * block_time);
}

// (2), integrated over a window of 12 blocks: no acceleration to calculate, only the change of speed. One row of the
// least squares, divided by the pole pairs and with unknowns that fitMotion() turns into inertia and friction:
//   change of speed = a x sum(iq) + b x sum(id iq) - c x time - d x angle turned + e x sum(cos) + f x sum(sin)
// cos and sin of the mechanical angle: a torque that comes back once per turn (cogging, wheel not balanced).
void MotorCharacteriser::addWindow() {
  const float speed_end = getBlockSpeed(SLOPE + 1), speed_start = getBlockSpeed(SLOPE + 1 + WINDOW);
  float x[UNKNOWNS] = {0, 0, WINDOW * block_time, 0, 0, 0, (speed_end - speed_start) / motor.pole_pairs};

  // The two slopes smooth the speed. The sums must be smoothed the same way, so the weights of the blocks fall by steps
  // at both ends of the window: else the inertia is 1.5 % too high
  static const uint8_t edge[5] = {3, 8, 14, 20, 25};  // of 28
  float turned = 0;
  for (int h = 0; h < WINDOW + 5; h++) {
    const Block_s& row = getBlock(SLOPE - 1 + h);
    const int from_edge = min(h, WINDOW + 4 - h);
    const float weight = from_edge < 5 ? edge[from_edge] * block_time / 28 : block_time;
    x[0] += row.iq * weight;
    x[1] += row.id * row.iq * weight;
    turned += (row.turned + getBlock(SLOPE - 2 + h).turned) / 2 * weight / block_time;
    const SinCos_s dir = getSinCos(row.mechanical);
    x[4] += dir.cosine * weight;
    x[5] += dir.sine * weight;
  }
  x[3] = turned / motor.pole_pairs;

  if (bin == BINS) mergeBins();
  Sums_s& sums = work.bins[bin];
  int n = 0;
  for (int p = 0; p < UNKNOWNS; p++)
    for (int q = p; q < UNKNOWNS; q++) sums.products[n++] += x[p] * x[q];

  // flux: back-EMF = speed x (flux + (Ld - Lq) id)
  const Block_s& end = getBlock(SLOPE + 1);
  // Two speeds, whose noises have nothing in common: the square of a single one would add its noise to the sum, and the
  // flux would come out too small
  // Not without current: what the dead time takes is not known well enough there
  if (getMagnitude(end.id, end.iq) > .1f * test_current) {
    sums.emf_speed += (end.emf - (axis_inductance.d - axis_inductance.q) * end.id * speed_end) * speed_start;
    sums.speed_squared += speed_end * speed_start;
  }
  sums.windows += 1;
  if (sums.windows >= windows_per_bin) bin++;
}

// The bins are full: two by two, each then holds twice as many windows. So the test can last as long as needed.
void MotorCharacteriser::mergeBins() {
  for (int b = 0; b < BINS / 2; b++) {
    Sums_s both;
    addParts(work.bins[0].products, SUMS, 2 * b, 2 * b + 2, both.products);
    work.bins[b] = both;
  }
  memset(work.bins + BINS / 2, 0, sizeof work.bins / 2);
  bin = BINS / 2;
  windows_per_bin *= 2;
}

// Flux, inertia, dry and viscous friction from the bins `from` to `to`, without one of them if asked.
bool MotorCharacteriser::fitMotion(int from, int to, float (&result)[4], int without) const {
  Sums_s sums;
  addParts(work.bins[0].products, SUMS, from, to, sums.products, without);
  if (sums.speed_squared <= 0) return false;
  float m[UNKNOWNS][UNKNOWNS];
  const float* product = sums.products;
  for (int p = 0; p < UNKNOWNS; p++)
    for (int q = p; q < UNKNOWNS; q++) m[p][q] = m[q][p] = *product++;
  const float measured_flux = sums.emf_speed / sums.speed_squared;

  // the torque is known now: the columns iq and id iq become one, the torque. 5 unknowns are left:
  // 1 / inertia, then dry friction, viscous friction, cosine and sine, all four divided by the inertia
  const float per_iq = motor_type.phases * motor.pole_pairs * measured_flux;
  const float per_idiq = motor_type.phases * motor.pole_pairs * (axis_inductance.d - axis_inductance.q);
  float g[UNKNOWNS - 1][UNKNOWNS - 1], x[5];
  const auto torque = [&](int q) { return per_iq * m[0][q] + per_idiq * m[1][q]; };
  g[0][0] = per_iq * per_iq * m[0][0] + 2 * per_iq * per_idiq * m[0][1] + per_idiq * per_idiq * m[1][1];
  for (int p = 1; p < UNKNOWNS - 1; p++) {
    g[0][p] = g[p][0] = torque(p + 1);
    for (int q = 1; q < UNKNOWNS - 1; q++) g[p][q] = m[p + 1][q + 1];
  }
  if (!solveEquations(g, 5, x) || x[0] <= 0) return false;
  result[0] = measured_flux;
  result[1] = 1 / x[0];
  result[2] = -x[1] / x[0];
  result[3] = -x[2] / x[0];
  return true;
}

// End of the turning test: results, margins, checks.
bool MotorCharacteriser::finishTest() {
  motor.disable();  // the calculation takes several steps
  // The steps must really come at the time announced: a sensor slower than that (I2C) would make every speed wrong, and
  // nothing in the sums shows it
  if (relativeError((_micros() - turn_start_us) * 1e-6f, seconds - turn_start_seconds) > .01f) return refuse(TOO_SLOW);

  // The same number of turns for the sensor and for the back-EMF? Halls cannot tell: they count the pole pairs too
  if (with_sensor) {
    const float travel = motor.sensor_direction * (motor.sensor->getAngle() - sensor_start);
    if (fabsf(turned_in_all - motor.pole_pairs * travel) > max(4.f, .4f / motor.pole_pairs * turned_in_all)) {
      // stepper motor: the rotor can stop for a moment in its detent torque, and the back-EMF is lost: once more
      if (motor_type.stepper && !longer) {
        longer = true;
        return launchAgain();
      }
      pole_pairs_seen = turned_in_all / travel;
      return refuse(SENSOR_DIFFERS);
    }
  }

  if (work.bins[bin < BINS ? bin : BINS - 1].windows > 0 && bin < BINS) bin++;
  float all[4], first[4], second[4];
  bool sure = fitMotion(0, bin, all) && fitMotion(0, bin / 2, first) && fitMotion(bin / 2, bin, second);
  sure = sure && addMargins(all);
  const RefusalCause cause = sure ? HALVES_DIFFER : BAD_FIT;
  // The flux is seen at once: if it differs, something changed (supply), and a longer test would hide it
  const bool changed = sure && relativeError(first[0], second[0]) > .025f;
  // the two halves tell something about the error too
  if (sure) inertia_margin = max(inertia_margin, .5f * fabsf(first[1] - second[1]));
  sure = sure && relativeError(first[1], second[1]) < .08f * _sqrt(patience) &&
         inertia_margin < (longer ? .12f : .06f) * inertia;
  if (!sure || changed) {
    if (longer || changed) return refuse(cause);
    longer = true;  // not sure enough: once more, for 4 s
    return launchAgain();
  }

  // During the pulses across the magnets, the rotor trembled a little. Its back-EMF helped the current to rise, as if
  // the inductance were smaller: known now that flux and inertia are
  const float pulse_time = getHalfPulseSteps(1) * step_time, pole_flux = motor.pole_pairs * flux_linkage;
  float freed = 1;
  if (motor_type.stepper) {  // small pulses against the friction of a small motor: the rotor may not move at all
    const float most_torque =
        pole_flux * PULSE_PART * phase_resistance * test_current * pulse_time / (2 * axis_inductance.q);
    freed = _constrain(1 - 2 * dry_friction / most_torque, 0.f, 1.f);
  }
  axis_inductance.q += freed * pole_flux * pole_flux / inertia * pulse_time * pulse_time / 12;
  motor.axis_inductance.q = axis_inductance.q;
  motor.phase_inductance = (axis_inductance.d + axis_inductance.q) / 2;

  float zero[4];
  if (zero_count > 0 && solveEquations(zero_sums, 4, zero)) {
    sensor_lag = -zero[1] / 256;
    zero_shift = centerAngle(first_zero_error + zero[0]);
  }

  // under 2 degrees, the zero of initFOC() stays
  if (_isset(zero_shift) && fabsf(zero_shift) > .035f)
    motor.zero_electric_angle = _normalizeAngle(motor.zero_electric_angle + zero_shift);
  // SimpleFOC: KV is for the voltage between two wires of a three phase motor, and sqrt(2) x that of a coil for a stepper
  motor.KV_rating = 60 / (_2PI * (motor_type.stepper ? _SQRT2 : _SQRT3) * flux_linkage * motor.pole_pairs);
  // All the results follow the supply voltage and the current sensors: only values known from elsewhere can tell that
  // one of them is wrong. The voltage changes KV; the voltage and the current change R
  if (_isset(given_KV) && given_KV > 0) {
    supply_scale = motor.KV_rating / given_KV;
    if (_isset(given_R) && given_R > 0) sense_scale = given_R / (phase_resistance * supply_scale);
  }
  motor.inertia = inertia;
  restoreMotor();
  motor.deadtime_compensation = deadtime_voltage;
  motor.deadtime_comp_threshold = deadtime_threshold;
  stage = DONE;
  return true;
}

bool MotorCharacteriser::addMargins(const float (&all)[4]) {
  flux_linkage = all[0];
  inertia = all[1];
  dry_friction = all[2];
  viscous_friction = all[3];
  // the same without one of the bins, each in turn
  float without[BINS][4];
  for (int b = 0; b < bin; b++)
    if (!fitMotion(0, bin, without[b], b)) return false;
  float* margins[4] = {&flux_linkage_margin, &inertia_margin, &dry_friction_margin, &viscous_friction_margin};
  for (int v = 0; v < 4; v++) *margins[v] = 2.4f * standardError(&without[0][v], bin, 4);

  // What the spread cannot show, the same error in all the parts: a rest of dead time in the voltage, against the
  // back-EMF, and the lag of the angle. Sizes set on the simulator
  Sums_s sums;
  addParts(work.bins[0].products, SUMS, 0, bin, sums.products);
  const float common = .004f + .12f * deadtime_voltage / (flux_linkage * _sqrt(sums.speed_squared / sums.windows));
  flux_linkage_margin = getMagnitude(flux_linkage_margin, common * flux_linkage);
  inertia_margin = getMagnitude(inertia_margin, (.012f + 1.5f * common) * inertia);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Tools. noinline: used in many places, one copy of each keeps the program small
// ---------------------------------------------------------------------------------------------------------------------

__attribute__((noinline)) void MotorCharacteriser::setVoltage(const Command_s& command) {
  motor.setPhaseVoltage(command.q, command.d, _normalizeAngle(command.angle + (motor_type.stepper ? COILS_ANGLE : 0)));
  float legs[3];
  motor_type.voltages(motor, legs);
  voltage_sent_prev = voltage_sent;
  voltage_sent = motor_type.fromLegs(legs);
  if (stage == TURN) updateEdgeRipple(legs);
}

// Voltage lost in the dead time: each phase loses deadtime_voltage x i / (|i| + deadtime_threshold), i being the current at its two switching
// instants: a little above the mean current at one, a little below at the other (edge_ripple). The part common to the
// three phases does nothing to the motor.
__attribute__((noinline)) ABVoltage_s MotorCharacteriser::getDeadtimeLoss(const ABCurrent_s& current) const {
  float mean[3];
  motor_type.currents(current, mean);
  float lost[3];
  for (int p = 0; p < 3; p++) {
    const float low = mean[p] - edge_ripple[p], high = mean[p] + edge_ripple[p];
    lost[p] = .5f * deadtime_voltage *
              (low / max(fabsf(low) + deadtime_threshold, deadtime_ripple) +
               high / max(fabsf(high) + deadtime_threshold, deadtime_ripple));
  }
  return motor_type.fromLegs(lost);
}

// How far the current of each phase is from its mean when this phase switches. The PWM is centred: from the middle of
// the period, phase x is high for the time t = duty x period / 2, and its current moves by
//   (time that x is high - mean of the times that the three phases are high - what the mean voltage gives) x supply / L.
// Small on a wheel, as large as the current itself with 20 uH: the dead time then takes much less.
// Stepper motors: see twoCoilsMoved() and sharedLegMoved().
void MotorCharacteriser::updateEdgeRipple(const float (&legs)[3]) {
  const float supply = driver->voltage_power_supply;
  const float duty[3] = {legs[0] / supply, legs[1] / supply, legs[2] / supply};
  const float per_volt = 1 / (driver->pwm_frequency * (axis_inductance.d + axis_inductance.q));
  // the current also moves during the dead time itself, and stops at 0 there: a phase near 0 loses only a part
  deadtime_ripple = deadtime_voltage * per_volt / motor_type.phases;
  for (int p = 0; p < 3; p++)
    edge_ripple[p] = max(0.f, supply * per_volt * motor_type.moved(duty, p) - .75f * deadtime_ripple);
}

/** Electrical angle of the sensor, in the frame alpha beta. */
__attribute__((noinline)) float MotorCharacteriser::getSensorAngle() const {
  return motor.electricalAngle() - (motor_type.stepper ? COILS_ANGLE : 0);
}

__attribute__((noinline)) MotorCharacteriser::SinCos_s MotorCharacteriser::getSinCos(float angle) {
  angle = _normalizeAngle(angle);
  return {_cos(angle), _sin(angle)};
}

/** A current in a frame turned by `angle`. */
__attribute__((noinline)) DQCurrent_s MotorCharacteriser::getDQCurrents(const ABCurrent_s& current, float angle) const {
  return motor.current_sense->getDQCurrents(current, _normalizeAngle(angle));
}

/** A ramp: one step of `value` towards `target`, never more than `most`. */
__attribute__((noinline)) void MotorCharacteriser::rampTo(float& value, float target, float most) {
  value += _constrain(target - value, -most, most);
}

/** A value smoothed: `share` of the way to the new one. */
__attribute__((noinline)) void MotorCharacteriser::lowPass(float& value, float now, float share) {
  value += share * (now - value);
}

/** 0 if a = b, .1 if a is 10 % above or below. */
__attribute__((noinline)) float MotorCharacteriser::relativeError(float a, float b) { return fabsf(a / b - 1); }

/** sum += factor x (a, b), for a vector. */
__attribute__((noinline)) void MotorCharacteriser::addScaled(float* sum, float factor, const float* vector) {
  sum[0] += factor * vector[0];
  sum[1] += factor * vector[1];
}

/** One equation into the sums of a least squares: x holds its n factors, the right side last. */
__attribute__((noinline)) void MotorCharacteriser::addRow(float* sums, const float* x, int n) {
  for (int p = 0; p < n; p++)
    for (int q = 0; q < n; q++) *sums++ += x[p] * x[q];
}

/** Sum of the parts `from` to `to` of a test, each one a table of `size` numbers, without one of them if asked. */
__attribute__((noinline)) void MotorCharacteriser::addParts(const float* parts, int size, int from, int to, float* sums,
                                                            int without) {
  memset(sums, 0, size * sizeof *sums);
  for (int part = from; part < to; part++)
    for (int n = 0; n < size && part != without; n++) sums[n] += parts[part * size + n];
}

/**
 * Standard error of a result, from the same calculation done without one of its n parts, each in turn (jackknife).
 * The results without[0], without[stride], without[2 x stride]...
 */
__attribute__((noinline)) float MotorCharacteriser::standardError(const float* without, int n, int stride) {
  float mean = 0, squares = 0;
  for (int part = 0; part < n; part++) mean += without[part * stride] / n;
  for (int part = 0; part < n; part++) {
    const float gap = without[part * stride] - mean;
    squares += gap * gap;
  }
  return _sqrt(squares * (n - 1) / n);
}

__attribute__((noinline)) float MotorCharacteriser::getMagnitude(float a, float b) { return _sqrt(a * a + b * b); }

/** The same angle between -pi and pi. */
__attribute__((noinline)) float MotorCharacteriser::centerAngle(float angle) {
  return angle - _2PI * floorf(angle / _2PI + .5f);
}

// Least squares. m: symmetric matrix of the sums, n unknowns, the right side in the last column of each row. Changed in
// place: the unknowns are first scaled to similar sizes, then taken out one by one (Gauss-Jordan).
__attribute__((noinline)) bool MotorCharacteriser::solveEquations(float* m, int row_size, int n, float* x) {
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
int MotorCharacteriser::findPeriods() {
  const uint32_t from = _micros();
  for (int n = 0; n < 32; n++) {
    const float angle = n * .1f;
    const DQCurrent_s current = motor.current_sense->getFOCCurrents(angle);
    if (motor.sensor) motor.sensor->update();
    motor.PID_current_d(current.d);
    motor.PID_current_q(current.q);
    getDeadtimeLoss({current.d, current.q});
    motor.setPhaseVoltage(0, 0, angle);
  }
  motor.PID_current_d.reset();
  motor.PID_current_q.reset();
  return _constrain((int)((_micros() - from) / 32 * 2.f * driver->pwm_frequency * 1e-6f) + 1, 1, 8);
}

// ---------------------------------------------------------------------------------------------------------------------
// Texts
// ---------------------------------------------------------------------------------------------------------------------

const char* MotorCharacteriser::reason() const {
  switch (refusal_cause) {
    case OK:
      return stage == DONE ? "measured" : "in progress";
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
  SimpleFOCDebug::print(F("CHAR: "));
  SimpleFOCDebug::print(name);
  SimpleFOCDebug::print(value * unit);
  SimpleFOCDebug::println(F(" +- "), margin * unit);
}
#endif

// Small units: SimpleFOCDebug prints two decimals.
void MotorCharacteriser::print() const {
#ifndef SIMPLEFOC_DISABLE_DEBUG
  if (stage != DONE) {
    SimpleFOCDebug::print(F("CHAR: Refused: "));
    SimpleFOCDebug::println(reason());
    return;
  }
  printLine(F("R [mOhm]: "), phase_resistance, phase_resistance_margin, 1e3f);
  printLine(F("Ld [uH]: "), axis_inductance.d, axis_inductance_margin.d, 1e6f);
  printLine(F("Lq [uH]: "), axis_inductance.q, axis_inductance_margin.q, 1e6f);
  printLine(F("KV [rpm/V]: "), motor.KV_rating, flux_linkage_margin / flux_linkage * motor.KV_rating, 1);
  if (_isset(supply_scale) && relativeError(supply_scale, 1) > SUPPLY_DOUBT)
    SimpleFOCDebug::println(F("CHAR: CHECK supply voltage, pole pairs: KV / given = "), supply_scale);
  else if (_isset(sense_scale) && relativeError(sense_scale, 1) > SENSE_DOUBT)
    SimpleFOCDebug::println(F("CHAR: CHECK current sense gain: read / real = "), sense_scale);
  printLine(F("Inertia [mg.m2]: "), inertia, inertia_margin, 1e6f);
  printLine(F("Dry friction [mN.m]: "), dry_friction, dry_friction_margin, 1e3f);
  printLine(F("Viscous friction [uN.m.s]: "), viscous_friction, viscous_friction_margin, 1e6f);
#endif
}
