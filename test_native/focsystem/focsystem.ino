// Start-up mistakes of a SimpleFOC program, played with the plain library and with src/focsystem/FocSystem.h on top of it
// (Candas1/simplefoc-work#147, run.py). object: 0 plain, 1 with FocSystem. trap: the mistake. quiet: no motor.useMonitoring().
// Build: KIND 0 BLDC, 1 stepper, 2 hybrid stepper; HALLS (else a magnetic sensor on SPI); PP pole pairs; LOW_SIDE;
// BOARD_ESC1: on the simulated B-G431B-ESC1, with src/focsystem/Esc1Board.h. SIM_BOARD: on the simulated STM32, with its pins.
#include <SimpleFOC.h>
#include "sim_truth.h"
#include "FocSystem.h"
#ifdef BOARD_ESC1
#include "Esc1Board.h"
#endif

enum Trap {
  none,
  driver_init_missing, cs_before_driver, motor_before_driver,
  cs_driver_link_missing, cs_motor_link_missing, cs_init_missing, hybrid_driver_link_last, one_current_pin,
  sensor_init_missing, sensor_link_missing,
  init_foc_missing, enable_after_failure, resistance_missing,
  limit_above_driver, supply_after_init, pid_limit_replaced, wrong_pole_pairs, magnets_for_pole_pairs, align_voltage_high,
  limit_changed_running, mode_changed_running, negative_limit_running, zero_limit_running,
  supply_wrong, current_gain_wrong, supply_absent,
};

#ifdef SIM_BOARD
#define PINS_PWM PA8, PA9, PA10
#define PINS_EN PB12, PB13, PB14
#define PIN_SPI_CS PA4
#ifdef STM32G4xx
#define CS_A PA0
#define CS_B PA1
#else
#define CS_A PC0
#define CS_B PC1
#endif
#else
#define PINS_PWM 9, 5, 6
#define PINS_EN 8, 7, 12
#define PIN_SPI_CS 10
#define CS_A A0
#define CS_B A2
#endif

#ifdef BOARD_ESC1
BLDCMotor motor = BLDCMotor(PP);
Esc1Board board;
BLDCDriver6PWM& driver = board.driver;
LowsideCurrentSense& current_sense = board.current_sense;
#elif KIND == 1
StepperMotor motor = StepperMotor(PP);
StepperDriver4PWM driver = StepperDriver4PWM(9, 5, 10, 6, 8);
#elif KIND == 2
HybridStepperMotor motor = HybridStepperMotor(PP);
BLDCDriver3PWM driver = BLDCDriver3PWM(PINS_PWM, PINS_EN);
#else
BLDCMotor motor = BLDCMotor(PP);
BLDCDriver3PWM driver = BLDCDriver3PWM(PINS_PWM, PINS_EN);
#endif
#ifdef HALLS
#ifdef BOARD_ESC1
#define PINS_HALL A_HALL1, A_HALL2, A_HALL3
#else
#define PINS_HALL 2, 3, 4
#endif
HallSensor sensor = HallSensor(PINS_HALL, PP);
void doA() { sensor.handleA(); }
void doB() { sensor.handleB(); }
void doC() { sensor.handleC(); }
void startSensor() { sensor.init(); sensor.enableInterrupts(doA, doB, doC); }
#else
MagneticSensorSPI sensor = MagneticSensorSPI(AS5147_SPI, PIN_SPI_CS);
void startSensor() { sensor.init(); }
#endif
#ifdef BOARD_ESC1
FocSystem foc(motor, board, Serial);
// its supply voltage, behind the resistors of the board (sim/stm32/board/motor_link.h does not know this pin)
static double (*other_pins)(int, int, double);
static double pins(int adc, int channel, double t) {
  return simAdcPin(adc, channel) == PA_0 ? sim_cfg("vbus", 12) * 18 / 187 * sim_cfg("divider_error", 1) : other_pins(adc, channel, t);
}
#else
#ifdef LOW_SIDE
LowsideCurrentSense current_sense = LowsideCurrentSense(100.0f, CS_A, CS_B);
#else
InlineCurrentSense current_sense = InlineCurrentSense(100.0f, CS_A, CS_B);
#endif
FocSystem foc(motor, driver, Serial);
#endif

static int trap;
static bool with_object;
static unsigned long t0;

static void settings() {
  driver.voltage_power_supply = sim_cfg("vbus_said", sim_cfg("vbus", 12)) * (trap == supply_wrong ? 2 : 1);
  if (trap == supply_after_init) driver.voltage_power_supply = DEF_POWER_SUPPLY;  // set after driver.init()
  if (trap == limit_above_driver) driver.voltage_limit = 4;
#ifdef BOARD_ESC1
  if (trap == none && !with_object) driver.voltage_power_supply = board.supplyVoltage();  // a careful program
  if (trap == current_gain_wrong) for (float* g : {&current_sense.gain_a, &current_sense.gain_b, &current_sense.gain_c}) *g /= 3;
#else
  current_sense.gain_a = current_sense.gain_b = 1 / (float)sim_cfg("cs_gain", 0.1) / (trap == current_gain_wrong ? 3 : 1);
#endif
  if (trap == one_current_pin) current_sense.pinB = _NC;
  if (trap == wrong_pole_pairs) motor.pole_pairs = PP + 1;
  if (trap == magnets_for_pole_pairs) motor.pole_pairs = 2 * PP;
  motor.torque_controller = trap == resistance_missing ? TorqueControlType::estimated_current : TorqueControlType::foc_current;
  motor.controller = MotionControlType::velocity;
  motor.voltage_sensor_align = trap == align_voltage_high ? DEF_VOLTAGE_SENSOR_ALIGN : trap == enable_after_failure ? 0.01 : sim_cfg("align_v", 3);
  if (trap == align_voltage_high) motor.phase_resistance = sim_cfg("R", 5);
  motor.voltage_limit = sim_cfg("voltage_limit", 6);
#ifndef BOARD_ESC1  // there every run asks for them
  if (trap == supply_after_init) motor.voltage_limit = sim_cfg("vbus", 12);
#endif
  motor.current_limit = sim_cfg("current_limit", 2);
  motor.velocity_limit = 100;
  motor.PID_current_q.P = motor.PID_current_d.P = sim_cfg("cur_p", 3);
  motor.PID_current_q.I = motor.PID_current_d.I = sim_cfg("cur_i", 300);
  if (trap == pid_limit_replaced) motor.PID_current_q.limit = motor.PID_current_d.limit = 1;  // "1 V at most"
  motor.PID_velocity.P = sim_cfg("vel_p", 0.2);
  motor.PID_velocity.I = sim_cfg("vel_i", 2);
#ifndef BOARD_ESC1
  motor.target = trap == supply_after_init ? 25 : sim_cfg("speed", 10);
#else
  motor.target = sim_cfg("speed", 10);
#endif
}

static void plain() {
  if (sim_cfg("quiet", 0) == 0) motor.useMonitoring(Serial);
  if (trap != sensor_init_missing) startSensor();
  if (trap != sensor_link_missing) motor.linkSensor(&sensor);
  motor.linkDriver(&driver);
  const bool late = trap == cs_before_driver || trap == motor_before_driver;
  if (trap != driver_init_missing && !late) driver.init();
  if (trap == supply_after_init) driver.voltage_power_supply = sim_cfg("vbus", 12);
  if (trap != cs_driver_link_missing && trap != hybrid_driver_link_last) current_sense.linkDriver(&driver);
  if (trap == motor_before_driver) { motor.init(); driver.init(); }
  if (trap != cs_init_missing) current_sense.init();
  if (trap == cs_before_driver) driver.init();
  if (trap != cs_motor_link_missing) motor.linkCurrentSense(&current_sense);
  if (trap == hybrid_driver_link_last) current_sense.linkDriver(&driver);
  if (trap != motor_before_driver) motor.init();
  if (trap != init_foc_missing) motor.initFOC();
}

static void object() {
  if (trap != sensor_link_missing) foc.linkSensor(sensor, trap == sensor_init_missing ? nullptr : startSensor);
  if (trap != cs_motor_link_missing) foc.linkCurrentSense(current_sense);
  if (trap != init_foc_missing) foc.begin();
}

void setup() {
#ifdef BOARD_ESC1
  SimMotorPins p = {{A_PHASE_UH, A_PHASE_VH, A_PHASE_WH}, {-1, -1, -1}, {PA1, PA7, PB0}, true, {PINS_HALL, -1, -1, -1, -1}, -1, {A_PHASE_UL, A_PHASE_VL, A_PHASE_WL}};
  p.opamp = 16;
  simConnectMotor(p);
  other_pins = sim_analog;
  sim_analog = pins;
#elif defined(SIM_BOARD)
  SimMotorPins p = {{PINS_PWM}, {PINS_EN}, {CS_A, CS_B, -1}, false, {-1, -1, -1, -1, -1, -1}, PIN_SPI_CS};
#ifdef LOW_SIDE
  p.low_side = true;
#endif
  simConnectMotor(p);
#endif
  Serial.begin(115200);
  trap = sim_cfg("trap", 0);
  with_object = sim_cfg("object", 0) != 0;
  settings();
  if (with_object) object(); else plain();
  if (with_object && trap == supply_after_init) driver.voltage_power_supply = sim_cfg("vbus", 12);
  if (trap == enable_after_failure) motor.enable();  // as the command ME1 does
  t0 = millis();
}

void loop() {
  static bool changed = false;
  if (!changed && millis() - t0 > 1000) {
    changed = true;
#ifdef BOARD_ESC1
    if (trap == none && with_object) { Serial.print("supply while running [V]: "); Serial.println(board.supplyVoltage()); }
#endif
    if (trap == limit_changed_running) motor.voltage_limit = 1;
    if (trap == mode_changed_running) motor.torque_controller = TorqueControlType::estimated_current;
    if (trap == zero_limit_running) motor.updateVoltageLimit(0);  // MLU0, to stop the motor
    if (trap == negative_limit_running) motor.updateVoltageLimit(-1);  // as the command MLU-1 does
  }
  if (with_object) foc.run();
  else { motor.loopFOC(); motor.move(); }
}
