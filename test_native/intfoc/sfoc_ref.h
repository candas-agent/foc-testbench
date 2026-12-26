// SimpleFOC itself (BLDCMotor in foc_current, HallSensor with or without the SmoothingSensor of the drivers library)
// behind the same interface as the integer firmware, to run the same scenarios on the same simulated board.
// The library sources are compiled unmodified; this file is the hardware: clock, hall pins and interrupts from the
// motor model, currents from the ADC codes, compare values in whole timer ticks. Its loop runs once every
// `every` PWM periods (1: the rate of the integer firmware; 8: 500 us, the real loop time of the F103 bench firmware).
#pragma once
#include "plant.h"
#include "BLDCMotor.h"
#include "common/base_classes/BLDCDriver.h"
#include "common/base_classes/CurrentSense.h"
#include "sensors/HallSensor.h"
#include "encoders/smoothing/SmoothingSensor.h"
#undef min
#undef max
#include "../../src/intfoc/intfoc.h"

static Stream sfoc_serial_;
Stream& Serial = sfoc_serial_;
static Plant* sfoc_plant = nullptr;
void pinMode(int, int) {}
void digitalWrite(int, int) {}
int analogRead(int) { return 0; }
unsigned long micros() { return sfoc_plant ? (unsigned long)(sfoc_plant->time() * 1e6) : 0; }
unsigned long millis() { return micros() / 1000; }
void delay(unsigned long) {}
void delayMicroseconds(unsigned int) {}
enum { SFOC_HALL_A = 1, SFOC_HALL_B = 2, SFOC_HALL_C = 3 };
int digitalRead(int pin) { return sfoc_plant ? (sfoc_plant->hallCode() >> (SFOC_HALL_C - pin)) & 1 : 0; }
void attachInterrupt(int, void (*)(), int) {}
static HallSensor* sfoc_hall = nullptr;
static void sfocHallEdge(int k) { if (!sfoc_hall) return; if (k == 0) sfoc_hall->handleA(); else if (k == 1) sfoc_hall->handleB(); else sfoc_hall->handleC(); }

struct SimpleFocCtl {
  int every = 1;
  bool smoothing = true;
  ifoc::Settings s;

  struct Driver : BLDCDriver {
    int init() override { initialized = true; return 1; }
    void enable() override {}
    void disable() override {}
    void setPhaseState(PhaseState, PhaseState, PhaseState) override {}
    void setPwm(float a, float b, float c) override {  // BLDCDriver6PWM::setPwm of dev
      a = _constrain(a, 0.0f, voltage_limit); b = _constrain(b, 0.0f, voltage_limit); c = _constrain(c, 0.0f, voltage_limit);
      dc_a = _constrain(a / voltage_power_supply, 0.0f, 1.0f);
      dc_b = _constrain(b / voltage_power_supply, 0.0f, 1.0f);
      dc_c = _constrain(c / voltage_power_supply, 0.0f, 1.0f);
    }
  } driver;
  struct Sense : CurrentSense {
    float a = 0, b = 0;
    int init() override { initialized = true; return 1; }
    PhaseCurrent_s getPhaseCurrents() override { return {a, b, 0.0f}; }
  } sense;
  BLDCMotor motor{15};
  HallSensor hall{SFOC_HALL_A, SFOC_HALL_B, SFOC_HALL_C, 15};
  SmoothingSensor smooth{hall, motor};
  int offset_left = 0, count = 0;
  double sum_a = 0, sum_b = 0, off_a = 2048, off_b = 2048;
  bool started = false;

  SimpleFocCtl(int every_, bool smoothing_) : every(every_), smoothing(smoothing_) {}
  bool configure(const ifoc::Settings& set) { s = set; return true; }
  void attach(Plant& p) { sfoc_plant = &p; sfoc_hall = &hall; p.onHall = sfocHallEdge; }
  void enable(int) { offset_left = 1 << s.offset_periods_log2; sum_a = sum_b = 0; }
  bool ready() const { return started; }
  void start() {
    const float vbus = s.bus_mV * 1e-3f;
    driver.voltage_power_supply = vbus;
    driver.voltage_limit = vbus;
    driver.init();
    motor = BLDCMotor(s.pole_pairs);
    hall = HallSensor(SFOC_HALL_A, SFOC_HALL_B, SFOC_HALL_C, s.pole_pairs);
    hall.init();
    motor.linkDriver(&driver);
    sense.linkDriver(&driver);
    sense.skip_align = true;
    sense.init();
    motor.linkCurrentSense(&sense);
    motor.linkSensor(smoothing ? (Sensor*)&smooth : (Sensor*)&hall);
    motor.foc_modulation = FOCModulationType::SpaceVectorPWM;
    motor.torque_controller = TorqueControlType::foc_current;
    motor.controller = MotionControlType::torque;
    // hall alignment of the bench on this model (test_native/benchfw): CCW, zero 2 pi / 3
    motor.sensor_direction = Direction::CCW;
    motor.zero_electric_angle = 2.0943951f;
    motor.voltage_limit = s.voltage_limit_mV * 1e-3f;
    motor.current_limit = s.current_limit_mA * 1e-3f;
    motor.velocity_limit = 1000;
    motor.motion_downsample = s.slow_every / every > 1 ? s.slow_every / every : 0;
    motor.PID_current_q.P = motor.PID_current_d.P = s.cur_kp_mV_per_A * 1e-3f;
    motor.PID_current_q.I = motor.PID_current_d.I = (float)s.cur_ki_V_per_As;
    motor.PID_current_q.D = motor.PID_current_d.D = 0;
    motor.PID_current_q.limit = motor.PID_current_d.limit = motor.voltage_limit;
    motor.PID_current_q.output_ramp = motor.PID_current_d.output_ramp = 0;
    motor.LPF_current_q.Tf = motor.LPF_current_d.Tf = s.cur_filter_us * 1e-6f;
    motor.PID_velocity.P = s.speed_kp_mA_per_rad_s * 1e-3f;
    motor.PID_velocity.I = s.speed_ki_mA_per_rad * 1e-3f;
    motor.PID_velocity.D = 0;
    motor.PID_velocity.output_ramp = 0;
    motor.PID_velocity.limit = motor.current_limit;
    motor.LPF_velocity.Tf = s.speed_filter_ms * 1e-3f;
    motor.init();
    motor.initFOC();
    motor.target = 0;
    started = true;
  }
  void setMode(ifoc::Mode m) {
    const MotionControlType c = m == ifoc::MODE_SPEED ? MotionControlType::velocity : MotionControlType::torque;
    if (started && motor.controller != c) { motor.controller = c; motor.target = 0; }
  }
  void setVoltage_mV(int, int = 0) {}
  void setCurrent_mA(int q, int = 0) { if (started && motor.controller == MotionControlType::torque) motor.target = q * 1e-3f; }
  void setSpeed_mrad_s(int w) { if (started && motor.controller == MotionControlType::velocity) motor.target = w * 1e-3f; }

  bool fastStep(int adc_a, int adc_b, int, int compare[3]) {
    compare[0] = compare[1] = compare[2] = s.pwm_period / 2;
    if (offset_left > 0) {
      sum_a += adc_a; sum_b += adc_b;
      if (--offset_left == 0) { const double n = 1 << s.offset_periods_log2; off_a = sum_a / n; off_b = sum_b / n; start(); }
      return true;
    }
    if (!started) return false;
    if (count++ % every == 0) {
      sense.a = (float)((adc_a - off_a) * s.adc_uA_per_code_a * 1e-6);
      sense.b = (float)((adc_b - off_b) * s.adc_uA_per_code_b * 1e-6);
      motor.loopFOC();
      motor.move();
    }
    compare[0] = (int)(driver.dc_a * s.pwm_period);  // whole ticks, as _writeDutyCycle6PWM does
    compare[1] = (int)(driver.dc_b * s.pwm_period);
    compare[2] = (int)(driver.dc_c * s.pwm_period);
    return motor.enabled;
  }
};
