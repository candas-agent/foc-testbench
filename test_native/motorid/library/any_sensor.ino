// SensorMotorCharacteriser (trial, Candas1/simplefoc-work#139) with a sensor of the library: -DSENSOR_KIND 0 Halls, 1 encoder, 2 magnetic SPI, 3 magnetic I2C
#ifndef PERIODS
#define PERIODS 1
#endif
#define MID_STEP PERIODS
#include "SensorMotorCharacteriser.h"
BLDCMotor motor = BLDCMotor(15);
BLDCDriver3PWM driver = BLDCDriver3PWM(9, 5, 6, 8);
LowsideCurrentSense current_sense = LowsideCurrentSense(100.0f, A0, A2);
#if SENSOR_KIND == 0
HallSensor sensor = HallSensor(2, 3, 4, 15);
void doA() { sensor.handleA(); }
void doB() { sensor.handleB(); }
void doC() { sensor.handleC(); }
#elif SENSOR_KIND == 1
Encoder sensor = Encoder(2, 3, 2048);
void doA() { sensor.handleA(); }
void doB() { sensor.handleB(); }
#elif SENSOR_KIND == 2
MagneticSensorSPI sensor = MagneticSensorSPI(AS5147_SPI, 10);
#else
MagneticSensorI2C sensor = MagneticSensorI2C(AS5600_I2C);
#endif
SensorMotorCharacteriser meter(motor);

void setup() {
  Serial.begin(115200);
#if SENSOR_KIND == 3
  Wire.setClock(400000);
#endif
  sensor.init();
#if SENSOR_KIND == 0
  sensor.enableInterrupts(doA, doB, doC);
#elif SENSOR_KIND == 1
  sensor.enableInterrupts(doA, doB);
#endif
  motor.linkSensor(&sensor);
  driver.voltage_power_supply = 26; driver.pwm_frequency = 16000; driver.init(); motor.linkDriver(&driver);
  current_sense.linkDriver(&driver); current_sense.init(); motor.linkCurrentSense(&current_sense);
  meter.start(3, PERIODS / 16000.0f, .2f, .5e-3f);
}
void loop() {
  static bool said = false;
  if (meter.step() || said) return;
  said = true;
  const mid_result &h = meter.held, &f = meter.free;
  const float x[] = {(float)meter.code, h.r, h.lq * 1000, h.ld * 1000, meter.at == meter.DONE ? meter.KV() : 0, f.inertia, f.dry, f.viscous, meter.angle.peak, meter.seconds[0], meter.seconds[1], meter.seconds[2]};
  Serial.print("result"); for (float v : x) { Serial.print(" "); Serial.print(v, 6); } Serial.println();
}
