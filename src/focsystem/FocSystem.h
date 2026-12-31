// One object that receives every part of a SimpleFOC motor and starts them: a layer ON TOP of the library, which is not
// changed. Trial, simulation only (Candas1/simplefoc-work#147).
//
//   FocSystem foc(motor, driver, Serial);            // globals, after the motor and the driver; where to write
//   void startSensor() { sensor.init(); }            // and its interrupts: every sensor class has its own init()
//   setup():  foc.linkSensor(sensor, startSensor);  foc.linkCurrentSense(current_sense);
//             ... settings of the motor and of the driver, as usual ...
//             foc.begin();                           // false: refused, foc.problem says why, the motor stays off
//   loop():   foc.run();                             // loopFOC() and move(), only once started
//
// With a board that is known (Esc1Board.h), FocSystem foc(motor, board, Serial) takes its driver and its current sense, and
// measures the supply voltage instead of believing the program.
//
// The parts stay public: the program can still call them directly, and nothing here can prevent it.
#pragma once
#include <SimpleFOC.h>

enum FocProblem : uint8_t {
  foc_ok = 0,
  foc_not_started,        // begin() was not called
  // refused before anything is powered
  foc_bad_pole_pairs, foc_bad_supply, foc_bad_limit, foc_bad_align_voltage, foc_sensor_start_missing, foc_sensor_missing,
  foc_current_sense_missing, foc_resistance_missing, foc_too_few_currents, foc_supply_out_of_range,
  // a part did not start
  foc_driver_failed, foc_current_sense_failed, foc_motor_failed, foc_alignment_failed,
};

// What a board knows, so that the program does not have to say it
class FocBoard {
 public:
  float supply_min = 0, supply_max = 0;  // [V], out of these the motor is not started
  virtual BLDCDriver& boardDriver() = 0;
  virtual LowsideCurrentSense& boardCurrentSense() = 0;
  virtual float currentGain() = 0;       // [A/V]
  virtual float supplyVoltage() = 0;     // [V], measured now; also right while the motor runs
};

class FocSystem {
 public:
  FocProblem problem = foc_not_started;

  FocSystem(BLDCMotor& m, BLDCDriver& d, Print& print) : motor(&m), driver(&d), out(&print) { m.linkDriver(&d); }
  FocSystem(StepperMotor& m, StepperDriver& d, Print& print) : motor(&m), driver(&d), out(&print) { m.linkDriver(&d); }
  FocSystem(HybridStepperMotor& m, BLDCDriver& d, Print& print) : motor(&m), driver(&d), out(&print), hybrid(&m) { m.linkDriver(&d); }
  FocSystem(BLDCMotor& m, FocBoard& b, Print& print) : FocSystem(m, b.boardDriver(), print) { board = &b; current_sense = &b.boardCurrentSense(); }

  void linkSensor(Sensor& s, void (*start)()) { sensor = &s; start_sensor = start; }
  void linkCurrentSense(CurrentSense& c) { current_sense = &c; }

  bool begin() {
    motor->useMonitoring(*out);  // the library says nothing at all without it
    motor->linkSensor(sensor);
    if (board) applyBoard();
    problem = checkSettings();
    if (!problem) {
      sayWhatWillChange();
      problem = start();
    }
    if (problem) {
      say(text(problem));
      say(F("not started"));
      return false;
    }
    if (check_pole_pairs && !motor->pp_check_result) say(F("warning: check the number of pole pairs"));
    remember();
    return true;
  }

  void run() {
    if (problem) {
      if (problem == foc_not_started && !told) say(text(problem));
      told = true;
      return;
    }
    if (board && driver->voltage_power_supply != supply) {
      driver->voltage_power_supply = supply;
      say(F("driver.voltage_power_supply was changed: the measured one is put back"));
    }
    if (settingsChanged() && !followSettings()) return;
    motor->loopFOC();
    motor->move();
  }

  static const __FlashStringHelper* text(FocProblem p) {
    switch (p) {
      case foc_ok: return F("ok");
      case foc_not_started: return F("begin() not called");
      case foc_bad_pole_pairs: return F("motor: pole pairs must be 1 or more");
      case foc_bad_supply: return F("driver.voltage_power_supply must be above 0");
      case foc_bad_limit: return F("motor: a voltage, current or velocity limit is negative");
      case foc_bad_align_voltage: return F("motor.voltage_sensor_align must be above 0");
      case foc_sensor_start_missing: return F("linkSensor(): no function to start the sensor");
      case foc_sensor_missing: return F("this controller needs a sensor");
      case foc_current_sense_missing: return F("this torque controller needs a current sense");
      case foc_resistance_missing: return F("estimated_current needs the phase resistance");
      case foc_too_few_currents: return F("current sense: two phases at least");
      case foc_supply_out_of_range: return F("supply voltage out of the range of the board");
      case foc_driver_failed: return F("driver.init() failed");
      case foc_current_sense_failed: return F("current_sense.init() failed");
      case foc_motor_failed: return F("motor.init() failed");
      case foc_alignment_failed: return F("motor.initFOC() failed");
    }
    return F("?");
  }

 private:
  FOCMotor* motor;
  FOCDriver* driver;
  Print* out;
  HybridStepperMotor* hybrid = nullptr;
  Sensor* sensor = nullptr;
  void (*start_sensor)() = nullptr;
  CurrentSense* current_sense = nullptr;
  FocBoard* board = nullptr;
  float supply = 0;  // measured on the board
  bool check_pole_pairs = false, told = false;
  // the settings the library copies into its controllers, as they were at the last run()
  float voltage_limit = 0, current_limit = 0, velocity_limit = 0;
  TorqueControlType torque_controller = TorqueControlType::voltage;
  MotionControlType controller = MotionControlType::torque;

  static bool above0(float x) { return x > 0; }  // false for NaN and NOT_SET too

  void say(const __FlashStringHelper* message) {
    out->print(F("FOC: "));
    out->println(message);
  }

  // The board knows better than the program: the supply is the measured one. A gain close to the board's is a calibration, and kept
  void applyBoard() {
    supply = board->supplyVoltage();
    out->print(F("FOC: supply measured [V]: "));
    out->println(supply);
    float& said = driver->voltage_power_supply;
    if (said != DEF_POWER_SUPPLY && !(fabsf(said - supply) <= 0.1f * supply)) say(F("warning: driver.voltage_power_supply is not the measured one, replaced"));
    said = supply;
    const float gain = board->currentGain();
    bool replaced = false;
    for (float* g : {&current_sense->gain_a, &current_sense->gain_b, &current_sense->gain_c}) {
      if (fabsf(*g / gain - 1) <= 0.2f) continue;
      *g = gain;
      replaced = true;
    }
    if (replaced) say(F("warning: a current gain is far from the one of the board, replaced"));
  }

  FocProblem checkMode() {
    const bool open_loop = motor->controller == MotionControlType::velocity_openloop || motor->controller == MotionControlType::angle_openloop;
    if (!open_loop && !sensor) return foc_sensor_missing;
    switch (motor->torque_controller) {
      case TorqueControlType::foc_current:
      case TorqueControlType::dc_current: return current_sense ? foc_ok : foc_current_sense_missing;
      case TorqueControlType::estimated_current: return above0(motor->phase_resistance) ? foc_ok : foc_resistance_missing;
      default: return foc_ok;
    }
  }

  // 0 is a right limit: a way to stop the motor
  static bool limitOk(float x) { return x >= 0; }
  bool limitsOk() { return limitOk(motor->voltage_limit) && limitOk(motor->current_limit) && limitOk(motor->velocity_limit); }

  FocProblem checkSettings() {
    if (motor->pole_pairs < 1) return foc_bad_pole_pairs;
    if (board && !(supply >= board->supply_min && supply <= board->supply_max)) return foc_supply_out_of_range;
    if (!above0(driver->voltage_power_supply)) return foc_bad_supply;
    if (!limitsOk()) return foc_bad_limit;
    if (sensor && !start_sensor) return foc_sensor_start_missing;
    if (sensor && !above0(motor->voltage_sensor_align)) return foc_bad_align_voltage;
    // GenericCurrentSense has no pins: they stay 0, which counts as given
    if (current_sense && _isset(current_sense->pinA) + _isset(current_sense->pinB) + _isset(current_sense->pinC) < 2) return foc_too_few_currents;
    return checkMode();
  }

  // What the library changes without a word: allowed, but the program should know
  void sayWhatWillChange() {
    const float limit = _isset(driver->voltage_limit) ? min(driver->voltage_limit, driver->voltage_power_supply) : driver->voltage_power_supply;
    if (motor->voltage_limit > limit) say(F("warning: motor.voltage_limit is above the driver's, reduced"));
    const float used = min(motor->voltage_limit, limit);
    if (own(motor->PID_current_q.limit, used, DEF_POWER_SUPPLY) || own(motor->PID_current_d.limit, used, DEF_POWER_SUPPLY) ||
        own(motor->PID_velocity.limit, motor->torque_controller == TorqueControlType::voltage ? used : motor->current_limit, DEF_PID_VEL_LIMIT) ||
        own(motor->P_angle.limit, motor->velocity_limit, DEF_VEL_LIM))
      say(F("warning: a PID limit is replaced by a limit of the motor"));
    if (sensor && above0(motor->phase_resistance)) {
      out->print(F("FOC: alignment current, about [A]: "));
      out->println(min(motor->voltage_sensor_align, used) / motor->phase_resistance);
    }
  }
  static bool own(float limit, float replaced_by, float by_default) { return limit != by_default && limit != replaced_by; }

  FocProblem start() {
    if (sensor) start_sensor();
    if (!driver->init()) return foc_driver_failed;
    if (current_sense) {
      current_sense->linkDriver(driver);
      if (!current_sense->init()) return foc_current_sense_failed;
      if (hybrid) hybrid->linkCurrentSense(current_sense);  // not virtual: the one of FOCMotor would forget that the motor is a hybrid
      else motor->linkCurrentSense(current_sense);
    }
    if (!motor->init()) return foc_motor_failed;
    check_pole_pairs = sensor && motor->sensor_direction == Direction::UNKNOWN;
    return motor->initFOC() ? foc_ok : foc_alignment_failed;
  }

  void remember() {
    voltage_limit = motor->voltage_limit;
    current_limit = motor->current_limit;
    velocity_limit = motor->velocity_limit;
    torque_controller = motor->torque_controller;
    controller = motor->controller;
  }

  bool settingsChanged() {
    return motor->voltage_limit != voltage_limit || motor->current_limit != current_limit || motor->velocity_limit != velocity_limit ||
           motor->torque_controller != torque_controller || motor->controller != controller;
  }

  // A public setting was changed while running: a wrong limit is put back, the controllers follow a right one, and the
  // motor stops when its new mode cannot run (the library would hold the last voltage)
  bool followSettings() {
    if (!limitsOk()) {
      // through the functions of the library: Commander has already copied the wrong one into the controllers
      if (!limitOk(motor->voltage_limit)) motor->updateVoltageLimit(voltage_limit);
      if (!limitOk(motor->current_limit)) motor->updateCurrentLimit(current_limit);
      if (!limitOk(motor->velocity_limit)) motor->updateVelocityLimit(velocity_limit);
      say(F("a limit cannot be negative: the last one is kept"));
    }
    problem = checkMode();
    if (problem) {
      motor->disable();
      say(text(problem));
      say(F("stopped"));
      return false;
    }
    if (motor->velocity_limit != velocity_limit) motor->updateVelocityLimit(motor->velocity_limit);
    if (motor->current_limit != current_limit) motor->updateCurrentLimit(motor->current_limit);
    if (motor->voltage_limit != voltage_limit) motor->updateVoltageLimit(motor->voltage_limit);
    if (motor->torque_controller != torque_controller) motor->updateTorqueControlType(motor->torque_controller);
    remember();
    return true;
  }
};
