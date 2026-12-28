// Where the time of loopFOC() goes on the STM32G431 (B-G431B-ESC1): library unmodified, torque mode foc_current, SVPWM,
// three shunts read by the real ADC / DMA, computed angle. Env focparts_esc1, USB only, run with tools/dacloop.py.
//
// loopFOC() is timed as a whole, then a copy of its steps, calling the same library functions, with the cycle counter
// read between two steps. The same copy without these reads tells how close the copy is to the library.
//
// The motor cannot be driven: PinMap_TIM below replaces the core's table, so the six gate pins are never connected to
// TIM1 and stay plain outputs at 0; the main output enable of TIM1 is cleared; motor.enable() and driver.enable() are
// never called (only the software flags that make loopFOC() run its calculation are set). Checked before each step.
#include <Arduino.h>
#include <SimpleFOC.h>
#include "PeripheralPins.h"
#include "current_sense/hardware_api.h"
#include "drivers/hardware_api.h"

#define GATE(ch, inv) STM_PIN_DATA_EXT(STM_MODE_OUTPUT_PP, GPIO_NOPULL, 0, ch, inv)
extern const PinMap PinMap_TIM[];
const PinMap PinMap_TIM[] = {
  {PA_8,  TIM1, GATE(1, 0)}, {PA_9,  TIM1, GATE(2, 0)}, {PA_10, TIM1, GATE(3, 0)},
  {PC_13, TIM1, GATE(1, 1)}, {PA_12, TIM1, GATE(2, 1)}, {PB_15, TIM1, GATE(3, 1)},
  {NC, NP, 0}};

static const int GATES[6] = {A_PHASE_UH, A_PHASE_UL, A_PHASE_VH, A_PHASE_VL, A_PHASE_WH, A_PHASE_WL};
static const int N = 2000;  // calls per measurement, one electrical turn every 50 calls

class ComputedSensor : public Sensor {
 public:
  volatile float value = 0;
  float getSensorAngle() override { return value; }
} sensor;
struct Hall : HallSensor {  // state read from RAM: no pin, no interrupt
  Hall() : HallSensor(A_HALL1, A_HALL2, A_HALL3, 7) { use_interrupt = 1; }
} hall;
struct Motor : BLDCMotor {
  using BLDCMotor::BLDCMotor;
  using FOCMotor::updateLoopFOCTime;
} motor(7);
BLDCDriver6PWM driver(A_PHASE_UH, A_PHASE_UL, A_PHASE_VH, A_PHASE_VL, A_PHASE_WH, A_PHASE_WL);
LowsideCurrentSense cs(0.003f, -64.0f / 7.0f, A_OP1_OUT, A_OP2_OUT, A_OP3_OUT);

// ---- safety ----
static void stopForever(const char* why) {
  TIM1->BDTR &= ~TIM_BDTR_MOE;
  while (true) { Serial.print("DACLOOP STOP: "); Serial.println(why); delay(2000); }
}
static void checkGates() {
  for (int pin : GATES) {
    PinName p = digitalPinToPinName(pin);
    GPIO_TypeDef* g = get_GPIO_Port(STM_PORT(p));
    uint32_t n = STM_PIN(p);
    if (((g->MODER >> (2 * n)) & 3) != 1 || ((g->ODR >> n) & 1)) stopForever("a gate pin is not an output at 0");
  }
}
static float vbusOf(float v) { return v * (169.0f + 18.0f) / 18.0f; }
static void checkSafe() {
  if (!(vbusOf(_readADCVoltageLowSide(A_VBUS, cs.params)) < 8.0f)) stopForever("bus voltage present");
  if (TIM1->BDTR & TIM_BDTR_MOE) stopForever("TIM1 outputs enabled");
  checkGates();
}

// ---- cycle counter ----
static inline __attribute__((always_inline)) uint32_t cycles() {
  __asm volatile("" ::: "memory");
  uint32_t c = DWT->CYCCNT;
  __asm volatile("" ::: "memory");
  return c;
}
struct Stat {
  uint32_t n = 0, least = 0xFFFFFFFF, most = 0; uint64_t sum = 0;
  void add(uint32_t c) { n++; sum += c; if (c < least) least = c; if (c > most) most = c; }
  float mean() const { return n ? (float)((double)sum / n) : 0; }
};
static uint32_t empty;  // cycles between two reads with nothing between them

static void print(const char* kind, const char* name, const Stat& s) {
  const float mhz = SystemCoreClock / 1e6f, m = s.mean() - empty;
  Serial.print(kind); Serial.print(" ws="); Serial.print(FLASH->ACR & FLASH_ACR_LATENCY); Serial.print(' '); Serial.print(name);
  Serial.print(" cycles="); Serial.print(m, 1); Serial.print(" us="); Serial.print(m / mhz, 3);
  Serial.print(" min="); Serial.print((int32_t)(s.least - empty)); Serial.print(" max="); Serial.println((int32_t)(s.most - empty));
}

static void nextAngle(int i) { sensor.value = _2PI * ((i * 1.0f / 350) - (int)(i / 350)); }  // 7 pole pairs, 50 calls per electrical turn
static void between(int i) { delayMicroseconds(20 + i % 7); }  // the filters and the PIDs see a usual time step

template <class F> static void whole(const char* kind, const char* name, bool masked, F f) {
  Stat s;
  for (int i = 0; i < N; i++) {
    nextAngle(i); between(i);
    if (masked) noInterrupts();
    uint32_t a = cycles(); f(i); uint32_t b = cycles();
    if (masked) interrupts();
    s.add(b - a);
  }
  print(kind, name, s);
}

// ---- copy of FOCMotor::loopFOC() (foc_current), BLDCMotor::setPhaseVoltage() (SVPWM, centered) and setPwm() ----
enum { LOOP_TIME, SENSOR, ELECTRICAL_ANGLE, CONSTRAIN, READ_CURRENTS, CLARKE, PARK_SINCOS, PARK, FILTERS, PIDS, FEED_FORWARD,
       INV_SINCOS, INV_PARK_CLARKE, MIDPOINT, DUTY, TIMER, STEPS };
static const char* const NAMES[STEPS] = {"loop_time", "sensor_update", "electrical_angle", "setpoint_limit", "read_3_currents", "clarke",
  "park_sincos", "park", "two_filters", "two_PIDs", "feed_forward", "inverse_sincos", "inverse_park_clarke", "svpwm_midpoint",
  "setPwm_limits_and_duty", "setPwm_timer_registers"};
static uint32_t at[STEPS + 1];

template <bool LAPS> static __attribute__((noinline)) void copy() {
#define LAP(k) do { if (LAPS) at[(k) + 1] = cycles(); } while (0)
  if (LAPS) at[0] = cycles();
  motor.updateLoopFOCTime();
  if (motor.motor_status == FOCMotorStatus::motor_calibrating) return;
  LAP(LOOP_TIME);
  if (motor.sensor) motor.sensor->update();
  LAP(SENSOR);
  if (!motor.enabled) return;
  motor.electrical_angle = motor.electricalAngle();
  LAP(ELECTRICAL_ANGLE);
  motor.current_sp = _constrain(motor.current_sp, -motor.current_limit, motor.current_limit) + motor.feed_forward_current.q;
  LAP(CONSTRAIN);
  static PhaseCurrent_s abc; static ABCurrent_s ab; static float st, ct;
  abc = motor.current_sense->getPhaseCurrents();
  LAP(READ_CURRENTS);
  ab = motor.current_sense->getABCurrents(abc);
  LAP(CLARKE);
  _sincos(motor.electrical_angle, &st, &ct);
  LAP(PARK_SINCOS);
  motor.current.d = ab.alpha * ct + ab.beta * st;
  motor.current.q = ab.beta * ct - ab.alpha * st;
  LAP(PARK);
  motor.current.q = motor.LPF_current_q(motor.current.q);
  motor.current.d = motor.LPF_current_d(motor.current.d);
  LAP(FILTERS);
  motor.voltage.q = motor.PID_current_q(motor.current_sp - motor.current.q);
  motor.voltage.d = motor.PID_current_d(motor.feed_forward_current.d - motor.current.d);
  LAP(PIDS);
  motor.voltage.q += motor.feed_forward_voltage.q;
  motor.voltage.d += motor.feed_forward_voltage.d;
  LAP(FEED_FORWARD);
  _sincos(motor.electrical_angle, &st, &ct);
  LAP(INV_SINCOS);
  motor.Ualpha = ct * motor.voltage.d - st * motor.voltage.q;
  motor.Ubeta = st * motor.voltage.d + ct * motor.voltage.q;
  motor.Ua = motor.Ualpha;
  motor.Ub = -0.5f * motor.Ualpha + _SQRT3_2 * motor.Ubeta;
  motor.Uc = -0.5f * motor.Ualpha - _SQRT3_2 * motor.Ubeta;
  LAP(INV_PARK_CLARKE);
  float center = driver.voltage_limit / 2;
  float Umin = min(motor.Ua, min(motor.Ub, motor.Uc)), Umax = max(motor.Ua, max(motor.Ub, motor.Uc));
  center -= (Umax + Umin) / 2;
  motor.Ua += center; motor.Ub += center; motor.Uc += center;
  LAP(MIDPOINT);
  float ua = _constrain(motor.Ua, 0, driver.voltage_limit), ub = _constrain(motor.Ub, 0, driver.voltage_limit), uc = _constrain(motor.Uc, 0, driver.voltage_limit);
  driver.dc_a = _constrain(ua / driver.voltage_power_supply, 0.0f, 1.0f);
  driver.dc_b = _constrain(ub / driver.voltage_power_supply, 0.0f, 1.0f);
  driver.dc_c = _constrain(uc / driver.voltage_power_supply, 0.0f, 1.0f);
  LAP(DUTY);
  _writeDutyCycle6PWM(driver.dc_a, driver.dc_b, driver.dc_c, driver.phase_state, driver.params);
  LAP(TIMER);
}

static void restart() {
  motor.PID_current_q.reset(); motor.PID_current_d.reset(); motor.PID_velocity.reset();
  motor.current_sp = 0.5f; motor.voltage.q = motor.voltage.d = 0;
}
static volatile float sink;

static void measure() {
  checkSafe();
  empty = 0xFFFFFFFF;
  for (int i = 0; i < 100; i++) { noInterrupts(); uint32_t a = cycles(), b = cycles(); interrupts(); empty = min(empty, b - a); }
  Serial.print("EMPTY cycles="); Serial.println(empty);

  motor.torque_controller = TorqueControlType::foc_current;
  motor.foc_modulation = FOCModulationType::SpaceVectorPWM;
  restart(); whole("WHOLE", "loopFOC_foc_current_svpwm", true, [](int) { motor.loopFOC(); });
  restart(); whole("WHOLE", "copy_without_reads", true, [](int) { copy<false>(); });
  restart();
  Stat s[STEPS], total;
  for (int i = 0; i < N; i++) {
    nextAngle(i); between(i);
    noInterrupts(); copy<true>(); interrupts();
    uint32_t sum = 0;
    for (int k = 0; k < STEPS; k++) { s[k].add(at[k + 1] - at[k]); sum += at[k + 1] - at[k] - empty; }
    total.add(sum + empty);
  }
  for (int k = 0; k < STEPS; k++) print("STEP", NAMES[k], s[k]);
  print("WHOLE", "sum_of_steps", total);
  checkSafe();

  // the same function in other settings
  restart(); whole("OTHER", "loopFOC_foc_current_svpwm_interrupts_on", false, [](int) { motor.loopFOC(); });
  motor.foc_modulation = FOCModulationType::SinePWM;
  restart(); whole("OTHER", "loopFOC_foc_current_sine", true, [](int) { motor.loopFOC(); });
  motor.foc_modulation = FOCModulationType::SpaceVectorPWM;
  motor.torque_controller = TorqueControlType::voltage;
  restart(); whole("OTHER", "loopFOC_voltage_svpwm", true, [](int) { motor.loopFOC(); });
  motor.torque_controller = TorqueControlType::foc_current;
  restart(); whole("OTHER", "move_velocity", true, [](int) { motor.move(5); });
  // parts already inside the steps above
  restart(); whole("PART", "micros", true, [](int) { sink = _micros(); });
  whole("PART", "sincos", true, [](int i) { float a, b; _sincos((i % 628) * 0.01f, &a, &b); sink = a + b; });
  whole("PART", "one_filter", true, [](int i) { sink = motor.LPF_current_q(i * 0.001f); });
  whole("PART", "one_PID", true, [](int i) { sink = motor.PID_current_q(i * 0.0001f); });
  whole("PART", "setPhaseVoltage_svpwm", true, [](int) { motor.setPhaseVoltage(1, 0.1f, sensor.value); });
  whole("PART", "setPwm", true, [](int i) { driver.setPwm(3 + (i % 7) * 0.1f, 4, 5); });
  whole("PART", "getFOCCurrents", true, [](int) { sink = cs.getFOCCurrents(sensor.value).q; });
  whole("PART", "hall_update", true, [](int) { hall.update(); });
  checkSafe();
}

void setup() {
  for (int pin : GATES) { digitalWrite(pin, LOW); pinMode(pin, OUTPUT); }
  Serial.begin(115200);
  analogReadResolution(12);
  while (Serial.read() != 'R') { Serial.println("DACLOOP ready " FOCPARTS_LIB ", send R"); delay(1000); }
  float vbus = vbusOf(analogRead(A_VBUS) * 3.3f / 4096.0f);
  Serial.print("BEGIN " FOCPARTS_LIB " vbus="); Serial.print(vbus, 2); Serial.print(" MHz="); Serial.println(SystemCoreClock / 1e6f, 1);
  if (!(vbus < 8.0f)) stopForever("bus voltage present");
  checkGates();
  SimpleFOCDebug::enable(&Serial);
  driver.voltage_power_supply = 12; driver.pwm_frequency = 20000;
  if (!driver.init()) stopForever("driver.init");
  checkGates();
  cs.linkDriver(&driver);
  if (!cs.init()) stopForever("current sense init");
  TIM1->BDTR &= ~TIM_BDTR_MOE;
  checkSafe();

  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk; DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  uint32_t c = DWT->CYCCNT, u = micros();
  delay(100);
  float mhz = (float)(DWT->CYCCNT - c) / (micros() - u);
  Serial.print("COUNTER MHz="); Serial.println(mhz, 2);
  if (!(fabsf(mhz - SystemCoreClock / 1e6f) < 1)) stopForever("cycle counter");

  motor.linkDriver(&driver); motor.linkSensor(&sensor); motor.linkCurrentSense(&cs);
  motor.voltage_limit = 6; motor.current_limit = 2; motor.controller = MotionControlType::velocity;
  motor.PID_current_q.P = motor.PID_current_d.P = 0.35f; motor.PID_current_q.I = motor.PID_current_d.I = 146;
  motor.PID_current_q.limit = motor.PID_current_d.limit = 6;
  motor.LPF_current_q.Tf = motor.LPF_current_d.Tf = 0.0005f;
  motor.PID_velocity.limit = 2;
  motor.sensor_direction = Direction::CW; motor.zero_electric_angle = 0.5f;
  driver.setPhaseState(PhaseState::PHASE_ON, PhaseState::PHASE_ON, PhaseState::PHASE_ON);  // software flag of the calculation
  motor.motor_status = FOCMotorStatus::motor_ready;
  motor.enabled = 1;                                                                      // the same

  Serial.print("FLASH_ACR core 0x"); Serial.println(FLASH->ACR, HEX);
  measure();  // setting of the STM32 core: 8 wait states
  // 4 wait states: RM0440, up to 170 MHz in range 1 boost mode (see lib/testbench/src/clock_g431_esc1.c)
  if ((PWR->CR1 & PWR_CR1_VOS) != PWR_CR1_VOS_0 || (PWR->CR5 & PWR_CR5_R1MODE)) stopForever("not in range 1 boost mode");
  __HAL_FLASH_SET_LATENCY(FLASH_LATENCY_4);
  while ((FLASH->ACR & FLASH_ACR_LATENCY) != FLASH_LATENCY_4) {}
  Serial.print("FLASH_ACR 0x"); Serial.println(FLASH->ACR, HEX);
  measure();
  motor.enabled = 0;
  Serial.println("FOCPARTS ok");
}

void loop() {
  checkSafe();
  Serial.println("DACLOOP END");
  delay(2000);
}
