/**
 * loopFOC() called by the interrupt of the current readings (-D SIMPLEFOC_FOC_INTERRUPT of our library branch, exploration of
 * simplefoc-work #134): time of the calculation, periods missed, time left to loop(). The sketch is the usual one: loop() calls
 * loopFOC(), which does nothing then, and move().
 * FASTIRQ_INTEGERS: FastBLDCMotor, FastDriver6PWM, FastLowsideCurrentSense and FastHallSensor of lib/testbench. Otherwise the
 * library's classes, in float (and SmoothingSensor).
 *
 * THE MOTOR CANNOT TURN: the timer, the ADC and the calculation are the real ones, but driver.enable() and motor.init() are never
 * called, so the driver keeps the six outputs off. The motor object is only told that it is enabled (a variable). USB supply is enough.
 * The hall edges are written in the sensor's variables by loop() at the rate of 20 rad/s, no hall pin is used.
 * Results in `fq`, read by tools/fastirq_read.py.
 */
#include <Arduino.h>
#include <SimpleFOC.h>
#include <SimpleFOCDrivers.h>
#include <encoders/smoothing/SmoothingSensor.h>
#include "../../lib/testbench/src/fast_driver.h"
#include "../../lib/testbench/src/fast_current_sense.h"
#include "../../lib/testbench/src/fast_hall_sensor.h"
#include "../../lib/testbench/src/fast_motor.h"
#ifdef ARDUINO_B_G431B_ESC1
#include "../../include/board_esc1.h"
#else
#include "../../include/board_stm32f103_split.h"
#endif

#define FQ_MAGIC 0xFA571240u
#define CASES 8                            // loopFOC every 1 to 4 PWM periods, without then with smoothing
#define LOG 24
struct Results {
  uint32_t magic, state, cpu_hz, pwm_hz;   // state 1: running, 5: done, 9: init failed
  uint32_t integers, attached, enabled_outputs;  // enabled_outputs: must stay 0
  struct Case {
    uint32_t every, smooth;
    uint32_t calls;                        // loopFOC in 1 s
    uint32_t mean, longest;                // [cycles]
    uint32_t overruns;                     // periods missed in 1 s
    uint32_t free_permille;                // of the time left to loop(), interrupt entry and exit included
    uint32_t moves, move_mean;             // loop() with move() only: turns in 0.5 s, [cycles] of move(), interrupts included
    uint32_t down;                         // calls that started while the timer was counting down: all or none, unless the readings
    uint32_t earliest, latest;             // moved to the other half of the PWM period; [ticks] of the counter at the start
  } c[CASES];
  uint32_t move_alone[4];                  // [cycles] of move() without interrupts, mean: velocity; fixed sampling time; same, angle;
                                           // integers only: fixed sampling time, velocity, display at each move()
  uint32_t rate_calls, rate_moves, rate_turns;  // integers only: setMoveRate(1000), in 1 s: loopFOC, move() that worked, turns of loop()
  // update event of the timer blocked (as _writeDutyCycle6PWM does while it writes) at the moment of the ADC trigger, once:
  uint32_t blocked[LOG][3];                // for each ADC interrupt: [cycles], counting down, counter
} fq;

static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }  // DWT_CYCCNT
static volatile uint32_t calls, sum, longest, down, earliest, latest;
template <class Motor> struct Timed : public Motor {
  using Motor::Motor;
  void loopFOC() override {
    const uint32_t t0 = cycles();
    const uint32_t counter = TIM1->CNT, dir = (TIM1->CR1 & TIM_CR1_DIR) != 0;
    const bool counted = this->foc_interrupt_running;
    Motor::loopFOC();
    if (!counted) return;
    const uint32_t t = cycles() - t0;
    calls++; sum += t; if (t > longest) longest = t;
    down += dir; if (counter < earliest) earliest = counter; if (counter > latest) latest = counter;
  }
};
struct Hall : public FastHallSensor {
  using FastHallSensor::FastHallSensor;
  uint32_t last = 0, updates = 0;
  void update() override { updates++; FastHallSensor::update(); }
  void edges() {                           // 20 rad/s x 15 pole pairs: 286 edges per second
    if (micros() - last < 3490) return;
    last += 3490;
    noInterrupts();
    electric_sector = (electric_sector + 1) % 6;
    if (electric_sector == 0) electric_rotations++;
    pulse_diff = 3490; pulse_timestamp = last; total_interrupts++;
    interrupts();
  }
};
#ifdef FASTIRQ_INTEGERS
static FastDriver6PWM driver(DRIVER_PINS);
static FastLowsideCurrentSense sense(CS_SHUNT, CS_GAIN, CS_PINS);
static Timed<FastBLDCMotor> motor(15);
#else
static BLDCDriver6PWM driver(DRIVER_PINS);
static LowsideCurrentSense sense(CS_SHUNT, CS_GAIN, CS_PINS);
static Timed<BLDCMotor> motor(15);
#endif
static Hall hall(1, 2, 3, 15);             // init() never called: no pin
static SmoothingSensor smoothing(hall, motor);

static uint32_t spin(uint32_t duration) {  // turns of an empty loop
  uint32_t n = 0;
  const uint32_t t0 = cycles();
  while (cycles() - t0 < duration) { hall.edges(); n++; }
  return n;
}
static volatile uint32_t logged = 0;
static void logEvent(void*) {
  if (logged >= LOG) return;
  uint32_t* e = fq.blocked[logged];
  e[0] = cycles(); e[1] = (TIM1->CR1 & TIM_CR1_DIR) != 0; e[2] = TIM1->CNT;
  logged++;
}
static void blockOneUpdate() {             // from loop(), interrupts still served
  _attachLowSideCallback(sense.params, logEvent, nullptr);
  while (logged < 8) {}
  const uint32_t t0 = fq.blocked[7][0], period = SystemCoreClock / BENCH_PWM_FREQUENCY;
  // the trigger comes before the interrupt by the time of the conversions, 0 to 0.6 period: block from 0.05 to 0.95 period after the interrupt
  // contains the next trigger
  while (cycles() - t0 < period / 20) {}
  LL_TIM_DisableUpdateEvent(TIM1);
  while (cycles() - t0 < period - period / 20) {}
  LL_TIM_EnableUpdateEvent(TIM1);
  while (logged < LOG) {}
}
static bool outputsOn() {
  return (TIM1->CCER & (TIM_CCER_CC1E | TIM_CCER_CC1NE | TIM_CCER_CC2E | TIM_CCER_CC2NE | TIM_CCER_CC3E | TIM_CCER_CC3NE)) != 0;
}
static uint32_t moveAlone() {              // the interrupt is held
  uint32_t total = 0;
  for (int i = -20; i < 400; i++) {
    hall.edges();
    const uint32_t t0 = cycles();
    motor.move();
    if (i >= 0) total += cycles() - t0;
  }
  return total / 400;
}
static void timeMove() {
  _holdLowSideCallback(sense.params, true);
  motor.foc_interrupt_attached = false;    // move() of the library would release the interrupt
  hall.last = micros();
  fq.move_alone[0] = moveAlone();
  motor.PID_velocity.Ts = motor.LPF_velocity.Ts = motor.P_angle.Ts = motor.LPF_angle.Ts = 1e-3f;
  fq.move_alone[1] = moveAlone();
  motor.controller = MotionControlType::angle;
  fq.move_alone[2] = moveAlone();
  motor.controller = MotionControlType::velocity;
#ifdef FASTIRQ_INTEGERS
  motor.display_every = 1;
  fq.move_alone[3] = moveAlone();
  motor.display_every = 10;
#endif
  motor.foc_interrupt_attached = true;
#ifdef FASTIRQ_INTEGERS
  motor.foc_interrupt_every = 1;
  motor.PID_current_q.Ts = motor.PID_current_d.Ts = motor.LPF_current_q.Ts = motor.LPF_current_d.Ts = 1.0f / BENCH_PWM_FREQUENCY;
  motor.move();
  motor.setMoveRate(1000);
  calls = hall.updates = 0;
  _holdLowSideCallback(sense.params, false);
  const uint32_t t0 = cycles();
  while (cycles() - t0 < SystemCoreClock) { hall.edges(); motor.loopFOC(); motor.move(); fq.rate_turns++; }
  fq.rate_calls = calls; fq.rate_moves = hall.updates;
  if (outputsOn()) fq.enabled_outputs++;
#endif
  _holdLowSideCallback(sense.params, false);
}

void setup() {
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);  // DEMCR.TRCENA
  *(volatile uint32_t*)0xE0001004 = 0;
  *(volatile uint32_t*)0xE0001000 |= 1u;          // DWT_CYCCNT on
  fq.magic = FQ_MAGIC; fq.cpu_hz = SystemCoreClock; fq.pwm_hz = BENCH_PWM_FREQUENCY; fq.state = 1;
  driver.voltage_power_supply = driver.voltage_limit = 26;
  driver.pwm_frequency = BENCH_PWM_FREQUENCY;
  if (!driver.init()) { fq.state = 9; return; }
  driver.disable();                        // never enabled
  sense.linkDriver(&driver);
  sense.skip_align = true;
  if (!sense.init()) { fq.state = 9; return; }

  hall.use_interrupt = true;               // update() copies the variables, reads no pin
  hall.direction = hall.old_direction = Direction::CW;
  hall.electric_sector = 0; hall.electric_rotations = 0;
  motor.linkDriver(&driver); motor.linkCurrentSense(&sense); motor.linkSensor(&hall);
  motor.foc_modulation = FOCModulationType::SpaceVectorPWM;
  motor.torque_controller = TorqueControlType::foc_current;
  motor.controller = MotionControlType::velocity;
  motor.voltage_limit = 15; motor.current_limit = 1; motor.target = 2;
  motor.PID_current_q = PIDController(0.25f, 120, 0, NOT_SET, 15); motor.PID_current_d = motor.PID_current_q;
  motor.LPF_current_q = LowPassFilter(318e-6f); motor.LPF_current_d = motor.LPF_current_q;
  motor.PID_velocity = PIDController(0.2f, 0.3f, 0, NOT_SET, 1); motor.LPF_velocity.Tf = 0.02f;
  motor.sensor_direction = Direction::CCW; motor.zero_electric_angle = 2.09f;  // known: initFOC() does not move the motor
#ifdef FASTIRQ_INTEGERS
  motor.useIntegers(&driver, &sense, &hall);
#endif
  motor.enabled = 0;
  if (!motor.initFOC() || !motor.foc_interrupt_attached) { fq.state = 9; return; }
  fq.attached = 1;
  motor.enabled = 1;                       // a variable: enable() is not called

  const uint32_t half = SystemCoreClock / 2;
  _holdLowSideCallback(sense.params, true);
  const uint32_t alone = spin(half);
  _holdLowSideCallback(sense.params, false);
  for (int k = 0; k < CASES; k++) {
    Results::Case& c = fq.c[k];
    c.every = k % 4 + 1; c.smooth = k / 4;
    _holdLowSideCallback(sense.params, true);
    motor.foc_interrupt_every = c.every;
    motor.PID_current_q.Ts = motor.PID_current_d.Ts = motor.LPF_current_q.Ts = motor.LPF_current_d.Ts = (float)c.every / BENCH_PWM_FREQUENCY;
#ifdef FASTIRQ_INTEGERS
    hall.smooth = c.smooth;
#else
    motor.linkSensor(c.smooth ? (Sensor*)&smoothing : (Sensor*)&hall);
#endif
    motor.move(); motor.move();            // takes the new settings
    calls = sum = longest = down = latest = 0; earliest = 0xFFFFFFFFu;
    _holdLowSideCallback(sense.params, false);
    const uint32_t missed = motor.focInterruptOverruns();
    c.free_permille = (uint64_t)spin(half) * 1000 / alone;
    uint32_t moving = 0;
    const uint32_t t0 = cycles();
    while (cycles() - t0 < half) {         // the usual loop() of a sketch
      hall.edges();
      motor.loopFOC();
      const uint32_t t = cycles();
      motor.move();
      moving += cycles() - t;
      c.moves++;
    }
    c.overruns = motor.focInterruptOverruns() - missed;
    noInterrupts();
    c.calls = calls; c.mean = calls ? sum / calls : 0; c.longest = longest; c.down = down; c.earliest = earliest; c.latest = latest;
    interrupts();
    c.move_mean = c.moves ? moving / c.moves : 0;
    if (outputsOn()) fq.enabled_outputs++;
#ifdef FASTIRQ_INTEGERS
    if (motor.integers()) fq.integers++;
#endif
  }
  timeMove();
  motor.disable();
  blockOneUpdate();
  fq.state = 5;
}

void loop() {}
