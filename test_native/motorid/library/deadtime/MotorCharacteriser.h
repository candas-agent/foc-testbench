#pragma once

#include <SimpleFOC.h>

/**
 * Motor characteriser
 *
 * Measures phase resistance, Ld, Lq, KV, inertia and friction with the driver, the current sensing and, if there is
 * one, the sensor already linked to the motor. The motor turns, and must turn freely, alone or with its load.
 *
 *   motor.init();
 *   motor.initFOC();
 *   MotorCharacteriser meter(motor);
 *   if (meter.run()) motor.tuneCurrentController(200);   // 5 to 20 s
 *   meter.print();
 *
 * README.md, next to this file: what it needs, what it does with each setting, what a refusal means, its limits.
 * MotorCharacteriser.cpp: how it works, stage by stage.
 */
class MotorCharacteriser {
 public:
  /** Stages of the measurement, in order. COAST: the rotor was lost, it slows down before the next try. */
  enum Stage : uint8_t { REST, RAMP, HOLD, LEVELS, PULSES, STILL, TURN, COAST, DONE, REFUSED } stage = REFUSED;

  /** Why the measurement was refused, see also reason(). */
  enum RefusalCause : uint8_t {
    OK,
    NOT_READY,
    OVERCURRENT,
    NO_CURRENT,
    BAD_FIT,
    NOT_FOLLOWED,
    HALVES_DIFFER,
    TOO_SLOW,
    SENSE_WRONG,
    ROTOR_TURNS,
    SENSOR_DIFFERS
  } refusal_cause = OK;

  explicit MotorCharacteriser(BLDCMotor& motor) : motor(motor), motor_type(three_phases) {}
  explicit MotorCharacteriser(StepperMotor& motor) : motor(motor), motor_type(two_coils) {}  // two H-bridges
  explicit MotorCharacteriser(HybridStepperMotor& motor)
      : motor(motor), motor_type(shared_leg) {}  // stepper, three phase driver

  /**
   * The whole measurement, blocking.
   * @param limit   current limit for the measurement only [A]. By default motor.current_limit
   * @param periods PWM periods per step. By default what this MCU can hold
   * @return true if the motor was measured
   */
  bool run(float limit = NOT_SET, int periods = 0);

  /**
   * The same without blocking: start(), then step() every step_seconds until it returns false.
   * @param step_seconds a whole number of PWM periods [s]. The calls must keep this rate
   */
  void start(float step_seconds, float limit = NOT_SET);
  bool step();

  /** The cause of a refusal, in words. */
  const char* reason() const;

  /**
   * The results and their margins, or the cause of the refusal, on the debug output of the library: it needs
   * SimpleFOCDebug::enable(), and writes nothing with SIMPLEFOC_DISABLE_DEBUG.
   */
  void print() const;

  // ---- Results ----
  float phase_resistance = 0;     //!< resistance of a phase, or of a coil of a stepper motor [ohm]
  DQ_s axis_inductance = {0, 0};  //!< inductance along the magnets (d) and across them (q) [H]
  float flux_linkage = 0;         //!< flux linkage of the magnets [Wb]. KV is in motor.KV_rating
  float inertia = 0;              //!< [kg.m2]
  float dry_friction = 0;         //!< dry friction [N.m]
  float viscous_friction = 0;     //!< viscous friction [N.m.s/rad]
  float deadtime_voltage = 0;     //!< voltage that each leg of the driver loses in the dead time at high current [V]
  float deadtime_threshold = 0;   //!< phase current at which half of deadtime_voltage is lost [A]

  // The real value is within the margin about 9 times out of 10. The margins come from the spread between parts of the
  // test: they do not see an error of the current sense gain or of the bus voltage.
  float phase_resistance_margin = 0, flux_linkage_margin = 0;
  DQ_s axis_inductance_margin = {0, 0};
  float inertia_margin = 0, dry_friction_margin = 0, viscous_friction_margin = 0;

  float sensing_delay = 0;     //!< steps between a new voltage and the reading that shows it, less one
  float sensor_lag = 0;        //!< the angle sensor is this late, compared with the current readings [s]
  float zero_shift = NOT_SET;  //!< error of the zero found by initFOC() [rad, electrical]
  float pole_pairs_seen = 0;   //!< with SENSOR_DIFFERS: turns of the back-EMF for one turn of the sensor
  // Only if the program gave KV_rating (and phase_resistance) before the measurement; otherwise NOT_SET
  float supply_scale = NOT_SET;  //!< real supply voltage / voltage_power_supply, if the KV given is right
  float sense_scale = NOT_SET;   //!< current read / real current, if the resistance and the KV given are right
  float seconds = 0;             //!< duration of the measurement [s]
  float held_seconds = 0;        //!< part of it with the rotor held [s]
  uint8_t tries = 0;             //!< number of times the rotor was launched

 private:
  // ---- Sizes of the tables ----
  static const int LEVEL_PARTS = 4;  // the voltage levels in 4 parts: 2 directions x 2 times
  static const int PULSE_PARTS = 8;  // the voltage pulses in 8 parts
  static const int UNKNOWNS = 7;     // columns of the motion equation, see addWindow()
  static const int BINS = 8;         // the turning test in 8 parts at most
  static const int HISTORY = 24;     // blocks kept, for the slopes and the windows

  /**
   * What depends on the type of motor. One table per type, named by its constructor only: the linker leaves the code of
   * the other types out of the program.
   */
  struct MotorType_s {
    FOCDriver* (*driver)(FOCMotor& motor);
    void (*voltages)(FOCMotor& motor, float (&legs)[3]);             // of the legs of the driver [V]
    void (*currents)(const ABCurrent_s& current, float (&legs)[3]);  // in the legs, from alpha beta [A]
    ABVoltage_s (*fromLegs)(const float (&legs)[3]);                 // the other way
    float (*moved)(const float (&duty)[3], int leg);                 // see updateEdgeRipple()
    bool stepper;
    float phases;       // half of their number, two for a stepper motor
    float supply_part;  // highest voltage on each side of 0: a coil in its own H-bridge has the whole supply
    float voltage_ratio, threshold_ratio;  // see solveResistance()
  };
  static const MotorType_s three_phases, two_coils, shared_leg;

  /** One current reading, and the voltage that led to it. */
  struct Reading_s {
    ABCurrent_s now;      // current, offset removed [A]
    ABCurrent_s middle;   // mean of this reading and the one before [A]
    ABVoltage_s voltage;  // voltage between these two readings [V]
    float size_squared;   // of the current [A2]
    float time;           // since the beginning of the stage [s]
  };
  /** A voltage to send, in the frame turned by angle. */
  struct Command_s {
    float d, q, angle;
  };
  struct SinCos_s {
    float cosine, sine;
  };
  /** One block of the turning test (about 1 ms), in the frame of the rotor. */
  struct Block_s {
    float id, iq;      // mean current [A]
    float emf;         // size of the back-EMF [V]
    float turned;      // electrical angle since the block before [rad]
    float mechanical;  // mechanical angle [rad]
  };
  /** Sums of the least squares over one part of the turning test. */
  struct Sums_s {
    float products[UNKNOWNS * (UNKNOWNS + 1) / 2];  // upper triangle
    float emf_speed, speed_squared;                 // flux = emf_speed / speed_squared
    float windows;
  };
  static const int SUMS = sizeof(Sums_s) / sizeof(float);

  // All in MotorCharacteriser.cpp. inline: called from one place only, which makes the program smaller.

  // ---- Stages. bool: false when the measurement is refused ----
  inline void measureOffsets(const ABCurrent_s& raw);
  inline bool rampVoltage(const Reading_s& reading, Command_s& command);
  inline bool holdRotor(const Reading_s& reading, Command_s& command);
  inline bool measureLevels(const Reading_s& reading, Command_s& command);
  inline bool measurePulses(const Reading_s& reading, Command_s& command);
  inline void dampRotor(const Reading_s& reading, Command_s& command);
  inline bool turnRotor(const Reading_s& reading);

  // ---- Calculations with the rotor held ----
  inline bool solveResistance();
  inline bool solveInductance();
  static bool solveLevels(const float (&sums)[4][4], float (&x)[3]);
  static bool solvePulses(const float* sums, float& late);

  // ---- Rotor turning ----
  inline void launchRotor();
  inline void endOfBlock(const Reading_s& reading);
  inline void trackRotor(const ABCurrent_s& mean_current, float emf_size, float emf_angle, bool by_sensor);
  inline void waitForEmf(float emf_size, float emf_angle);
  inline void chooseDirection(const ABCurrent_s& mean_current, float emf_size, float emf_angle, bool by_sensor);
  float getEmfLimit() const;
  inline void updateFeedForward(float emf_size);
  inline void updateVector();
  inline DQCurrent_s updateCurrentTarget();
  inline void readSensor();
  inline void saveBlock(const DQCurrent_s& current, float emf_size, float emf_angle);
  inline const Block_s& getBlock(long n) const;
  float getBlockSpeed(long n) const;
  inline void addWindow();
  inline void mergeBins();
  bool fitMotion(int from, int to, float (&result)[4], int without = -1) const;
  int getHalfPulseSteps(int axis) const;
  inline bool finishTest();
  inline bool addMargins(const float (&all)[4]);

  // ---- Tools ----
  void startStage(Stage new_stage);
  void startRest();
  void startRamp();
  bool refuse(RefusalCause cause);
  bool launchWeaker(RefusalCause cause);
  bool launchAgain();
  void enableMotor();
  void restoreMotor();
  int findPeriods();
  void setVoltage(const Command_s& command);
  inline void updateEdgeRipple(const float (&legs)[3]);
  float getPace() const { return motor_type.stepper ? .5f : 1; }
  float getSensorAngle() const;
  ABVoltage_s getDeadtimeLoss(const ABCurrent_s& current) const;
  static SinCos_s getSinCos(float angle);
  DQCurrent_s getDQCurrents(const ABCurrent_s& current, float angle) const;
  static float getMagnitude(float a, float b);
  static void rampTo(float& value, float target, float most);
  static void lowPass(float& value, float now, float share);
  static float relativeError(float a, float b);
  static void addScaled(float* sum, float factor, const float* vector);
  template <class Sum, class Vector>
  static void addScaled(Sum& sum, float factor, const Vector& vector) {
    addScaled(&sum.alpha, factor, &vector.alpha);
  }
  static void addRow(float* sums, const float* x, int n);
  static void addParts(const float* parts, int size, int from, int to, float* sums, int without = -1);
  static float standardError(const float* without, int n, int stride = 1);
  static float centerAngle(float angle);
  static bool solveEquations(float* m, int row_size, int n, float* x);
  template <int S>
  static bool solveEquations(float (&m)[S][S], int n, float* x) {
    return solveEquations(m[0], S, n, x);
  }

  // ---- State of the whole measurement ----
  FOCMotor& motor;
  const MotorType_s& motor_type;
  FOCDriver* driver = nullptr;
  PIDController saved_pid_d{0, 0, 0, 0, 0}, saved_pid_q{0, 0, 0, 0, 0};  // current loop of the program, given back
  float saved_filter_d, saved_filter_q, saved_compensation;                                  // at the end
  float measure_limit;                                                   // above it: stop [A]
  float given_R, given_KV;                                               // by the program: NOT_SET if unknown
  float test_current;                                                    // [A]
  float rest_moves;     // of the readings at rest, without their noise [A2]
  float current_noise;  // standard deviation of a reading [A]
  float step_time;      // [s]
  long step_count;      // in this stage
  bool with_sensor;
  uint8_t ramp_waits;                                             // longer and longer pauses before the ramp
  ABCurrent_s steady_current;                                     // readings smoothed over 5 ms
  ABCurrent_s current_offset, current_prev;                       // [A]
  ABVoltage_s voltage_sent = {0, 0}, voltage_sent_prev = {0, 0};  // the last two [V]

  float edge_ripple[3] = {0, 0, 0};  // of the current of each phase when it switches, see updateEdgeRipple() [A]

  float deadtime_ripple = 0;  // move of the current during the dead time [A]

  // ---- Rotor held ----
  float held_voltage;                               // [V]
  float low_voltage = 0;                            // gives a quarter of the test current [V]
  bool rotor_placed;                                // false: vector still 120 degrees away
  float time_at_limit = 0;                          // of the voltage, during the ramp [s]
  int axis;                                         // of the pulses: 0 along the magnets, 1 across
  float level_voltage, level_current, level_count;  // sums of the level in progress

  // ---- Rotor turning: blocks ----
  int steps_per_block, steps_in_block;
  float block_time;     // [s]
  long blocks;          // since the launch, or since the rotor is followed
  ABVoltage_s emf_sum;  // of the block in progress
  ABCurrent_s current_sum, block_start_current;
  float turn_start_seconds;
  uint32_t turn_start_us;

  // ---- Rotor turning: where the rotor is (electrical angles and speeds) ----
  bool following;  // the back-EMF is clear: the current pushes the rotor. Before: launch
  float rotor_angle, rotor_speed, rotor_accel;
  float angle_error_squared;         // smoothed [rad2]: large = lost
  float accel_per_amp;               // learnt on the way [rad/s2/A]
  float emf_visible;                 // a smaller back-EMF is lost in the errors [V]
  float emf_speed, emf_angle_prev;   // speed from the back-EMF alone
  int good_blocks, bad_blocks;       // in a row
  float sensor_angle, sensor_error;  // sensor_error: angle of the back-EMF - angle of the sensor

  // ---- Rotor turning: what is sent ----
  float vector_angle, vector_speed;
  float lead_angle;      // of the vector on the rotor, taken back to 0 once the rotor is followed
  float launch_accel;    // of the vector without sensor [rad/s2]
  float push_direction;  // +1 forward, -1 back
  int reversals;
  long reversal_block;
  float current_level, current_level_limit;  // [A]
  float id_wanted, iq_wanted;                // [A]
  float emf_limit;                           // the voltage does not allow more [V]
  float emf_target;                          // the rotor is pushed back above this [V]
  float emf_to_turn_back;                    // and forward again below this [V]
  float emf_per_speed;                       // smoothed [V.s/rad]
  float emf_forward, emf_forward_angle;      // back-EMF given in advance to the current loop
  float voltage_room, voltage_size;          // available, used [V]
  float launch_part;                         // of the test current: less after an overcurrent, more if stuck
  float patience;                            // the stages last this many times longer, because of the noise
  float pulse_part;                          // length of the voltage pulses, part of the usual one
  bool longer;                               // turning test done again, for longer
  float time_not_following;                  // the current does not go where it is asked [s]
  uint8_t weaker;                            // launches with less current after an overcurrent, three at most

  // ---- Rotor turning: sums ----
  long rows;
  float turned_in_all;  // by the back-EMF, electrical [rad]
  float sensor_start;   // [rad], mechanical
  float mechanical_angle, row_angle_prev, saliency_angle_prev;
  int bin, windows_per_bin;
  float first_zero_error, zero_sums[5][5];  // error of the sensor, see readSensor()
  long zero_count;

  // The large tables last: the variables before them are then reached with shorter instructions
  Block_s history[HISTORY];
  union {  // sums of the stage in progress: one stage at a time, the same memory for all
    float level[LEVEL_PARTS][4][4];
    float pulse[2][PULSE_PARTS][6];
    Sums_s bins[BINS];
  } work;
};
