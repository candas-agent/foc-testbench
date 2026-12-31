// The bench session of src/motorsession for the Phoque2 and the 5065, on the simulated board (session_sim.py --board phoque2)
#include <SimpleFOC.h>
#include <cstdlib>
float setting(const char* name, float otherwise) { const char* text = getenv(name); return text ? atof(text) : otherwise; }

// 12 bits as the SC60228 of the board. ENCODER_STOPS: from this second, the angle stays the same
struct BoardEncoder : MagneticSensorSPI {
  using MagneticSensorSPI::MagneticSensorSPI;
  float getSensorAngle() override {
    static float last = 0;
    if (micros() < setting("ENCODER_STOPS", 1e6) * 1e6f) last = floorf(MagneticSensorSPI::getSensorAngle() / _2PI * 4096) / 4096 * _2PI;
    return last;
  }
};

BLDCMotor motor = BLDCMotor(7);
BLDCDriver6PWM driver = BLDCDriver6PWM(9, 5, 6, 7, 10, 11);
LowsideCurrentSense current_sense = LowsideCurrentSense(120.0f, _NC, A1, A2);
BoardEncoder sensor = BoardEncoder(AS5147_SPI, 4);
float busVolts() { return _readADCVoltageLowSide(A3, current_sense.params) * 10; }
bool sensorSeen() { return !getenv("NO_ENCODER"); }
bool boardFault() { return micros() > setting("DRIVER_FAULT", 1e6) * 1e6f; }
void boardCommand(const char*) {}
void useSensor() {
  sensor.init();
  motor.linkSensor(&sensor);
  motor.controller = MotionControlType::torque;
  motor.sensor_direction = setting("DIRECTION", -1) > 0 ? Direction::CW : Direction::CCW;
  motor.zero_electric_angle = setting("ZERO", .33f);  // the right one is 0: 19 degrees wrong
  motor.torque_controller = TorqueControlType::voltage;
}
#include "../../../src/motorsession/limits_phoque2.h"
#include "../../../src/motorsession/session.h"

void setup() {
  Serial.begin(115200);
  SimpleFOCDebug::enable(&Serial);
  driver.voltage_power_supply = 12;
  driver.pwm_frequency = 25000;
  driver.dead_zone = .02f;
  driver.init();
  motor.linkDriver(&driver);
  current_sense.linkDriver(&driver);
  current_sense.init();
  motor.linkCurrentSense(&current_sense);
  sessionSetup();
}
void loop() { sessionLoop(); }
