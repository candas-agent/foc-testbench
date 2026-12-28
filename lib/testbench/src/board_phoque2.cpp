/**
 * Phoque2 board code (include/board_phoque2.h, BENCH_BOARD_HOOKS), Candas1/simplefoc-work#124:
 *  - brake MOSFET gate held low, DRV8323RS set up over SPI1 before the PWM init (current sense gain, gate drive,
 *    dead time, current sense amplifier calibration), nFAULT watched every loop (motor disabled on a fault);
 *  - SC60228 magnetic encoder on SPI3 read every loop as the REFERENCE angle (never linked to the motor), and its
 *    last sample stored with every hall edge, for the hall edge errors and the real vs estimated speed;
 *  - E command: E (encoder + DRV8323 status), E0 / E1 (encoder reading off / on, to measure its loop cost),
 *    EA (env phoque2_enc: link the encoder as the motor sensor and run the alignment, THE MOTOR MOVES).
 * Variables for tools/board_mem.py (C linkage): enc_t_us, enc_pos, enc_reads, enc_errors, hall_edge_enc_t,
 * hall_edge_enc_pos (same index as hall_edges). Angle at an edge = enc_pos + speed x (edge t_us - hall_edge_enc_t).
 */
#include "bench.h"

// BENCH_SIMULATOR (test_native/benchfw, build.sh phoque2): the same code on the PC, SPI devices and pins stubbed
#if defined(BOARD_PHOQUE2) && defined(BENCH_BOARD_HOOKS)
#include <SPI.h>
#include "drivers/drv832x/drv832x.h"
#include "encoders/sc60228/SC60228.h"

// Settings of the Moddingear example (Phoque.ino, branch Phoque_example of Moddingear/Arduino-FOC): CSA gain 40,
// IDRIVEP 1000 mA, IDRIVEN 2000 mA, TDRIVE 4000 ns; DRV dead time left at its default (100 ns), see board_phoque2.h
static SPIClass drv_spi(PHOQUE_SPI1_MOSI, PHOQUE_SPI1_MISO, PHOQUE_SPI1_SCK);
static DRV832xDriver drv(PHOQUE_DRV_CS, PHOQUE_DRV_NFAULT, 1000000);
// SPI3: MOSI is not connected, PB5_ALT1 only because the SPI class needs a MOSI pin. PB5 is also SPI1 MOSI (DRV8323):
// the encoder is set up first, the DRV8323 last, and drvSelectMosi() gives PB5 back to SPI1 before any DRV access.
static SPIClass enc_spi(PHOQUE_ENC_MOSI, PHOQUE_ENC_MISO, PHOQUE_ENC_SCK);
static SC60228 enc(SC60228SPISettings, PHOQUE_ENC_CS);

extern "C" {
volatile uint32_t enc_t_us = 0;     // micros() just before the last encoder read
volatile int32_t enc_pos = 0;       // unwrapped encoder counts since boot (SC60228_CPR = 4096 per mechanical turn)
volatile uint32_t enc_reads = 0;    // reads since boot
volatile uint32_t enc_errors = 0;   // reads with the error flag (not used for enc_pos)
#ifdef HALL_EDGE_N
uint32_t hall_edge_enc_t[HALL_EDGE_N];   // enc_t_us of the encoder sample before each hall edge
int32_t hall_edge_enc_pos[HALL_EDGE_N];  // enc_pos of that sample
#endif
}
static int32_t enc_last = -1;
#ifdef PHOQUE_NO_ENC
static int enc_on = 0;
#else
static int enc_on = 1;
#endif
static int nfault_seen = 0;

static void drvSelectMosi() {
  pinmap_pinout(digitalPinToPinName(PHOQUE_SPI1_MOSI), PinMap_SPI_MOSI);
}

static uint32_t enc_try_us = 0;  // micros() of the last read attempt (also on error)

static void encRead() {
  uint32_t t = micros();
  enc_try_us = t;
  SC60228Angle r = enc.readRawAngle();
  enc_reads++;
  if (r.err) { enc_errors++; return; }
  int32_t a = r.angle;
  if (enc_last >= 0) {
    int32_t d = a - enc_last;
    if (d > SC60228_CPR / 2) d -= SC60228_CPR;
    if (d < -SC60228_CPR / 2) d += SC60228_CPR;
    enc_pos += d;
  }
  enc_last = a;
  enc_t_us = t;
}

// NTC 100k (B 4250) on PB12 (ADC1 IN11, free: the current sense uses ADC2 only). Assumed divider: NTC from 3.3 V to
// the pin, 22k to ground (the shipped firmware's ~100 °C on a cold board = raw 806 read with the other topology;
// with this one 806/4095 -> ~27 °C). Printed with both topologies until checked against a thermometer.
static void printTemperature() {
  analogReadResolution(12);
  uint32_t sum = 0;
  for (int k = 0; k < 16; k++) sum += analogRead(PHOQUE_TEMP_PIN);
  float raw = sum / 16.0f;
  analogReadResolution(10);
  float v = raw / 4095.0f * 3.3f;
  const float r_fix = 22000.0f, r25 = 100000.0f, beta = 4250.0f;
  float r_top = (v > 0.01f) ? r_fix * (3.3f / v - 1.0f) : NAN;          // NTC to 3.3 V
  float r_bot = (v < 3.29f) ? r_fix * v / (3.3f - v) : NAN;             // NTC to ground
  auto degc = [&](float r) { return 1.0f / (logf(r / r25) / beta + 1.0f / 298.15f) - 273.15f; };
  bench_io.print(F("temp raw ")); bench_io.print(raw, 0);
  bench_io.print(F(" (")); bench_io.print(v, 3);
  bench_io.print(F(" V): NTC high side ")); bench_io.print(degc(r_top), 1);
  bench_io.print(F(" C, NTC low side ")); bench_io.print(degc(r_bot), 1); bench_io.println(F(" C"));
#ifndef BENCH_SIMULATOR  // MCU registers
  if (motor.enabled) return;  // the check below blocks the loop for 80 ms: motor off only
  // Is the pin driven by the divider (#124)? Bias it with the internal pull (~40k), then read at once and 20 ms later: a
  // divider (~18k) brings the same value back, an open pin keeps the bias.
  analogReadResolution(12);
  for (int up = 0; up < 2; up++) {
    pinMode(PHOQUE_TEMP_PIN, up ? INPUT_PULLUP : INPUT_PULLDOWN);
    delay(20);
    int now = analogRead(PHOQUE_TEMP_PIN);   // back to analog mode, pull off
    delay(20);
    int later = analogRead(PHOQUE_TEMP_PIN);
    bench_io.print(up ? F(", after pull-up ") : F("temp pin after pull-down ")); bench_io.print(now);
    bench_io.print(F(" then ")); bench_io.print(later);
  }
  bench_io.println();
  analogReadResolution(10);
  { static GPIO_TypeDef* const g[3] = {GPIOA, GPIOB, GPIOC};
    for (int k = 0; k < 3; k++) {
      bench_io.print(F("GPIO")); bench_io.print((char)('A' + k)); bench_io.print(F(" mode ")); bench_io.print(g[k]->MODER, HEX);
      bench_io.print(F(" pull ")); bench_io.print(g[k]->PUPDR, HEX); bench_io.print(F(" in ")); bench_io.print(g[k]->IDR, HEX);
      bench_io.print(F(" out ")); bench_io.println(g[k]->ODR, HEX);
    }
    bench_io.print(F("OPAMP1-3 ")); bench_io.print(OPAMP1->CSR, HEX); bench_io.print(' '); bench_io.print(OPAMP2->CSR, HEX); bench_io.print(' ');
    bench_io.print(OPAMP3->CSR, HEX); bench_io.print(F(" COMP1-4 ")); bench_io.print(COMP1->CSR, HEX); bench_io.print(' ');
    bench_io.print(COMP2->CSR, HEX); bench_io.print(' '); bench_io.print(COMP3->CSR, HEX); bench_io.print(' '); bench_io.println(COMP4->CSR, HEX); }
#endif
}

static void printDrvStatus() {
  drvSelectMosi();
  DRV832xStatus s = drv.getStatus();
  bench_io.print(F("DRV8323 nFAULT pin ")); bench_io.print(digitalRead(PHOQUE_DRV_NFAULT));
  bench_io.print(F(" fault ")); bench_io.print(s.isFault());
  bench_io.print(F(" ocp ")); bench_io.print(s.isOverCurrent());
  bench_io.print(F(" gdf ")); bench_io.print(s.isGateDriveFault());
  bench_io.print(F(" uvlo ")); bench_io.print(s.isUndervoltageLockout());
  bench_io.print(F(" otsd ")); bench_io.print(s.isOverTemperature());
  bench_io.print(F(" cpuv ")); bench_io.print(s.isChargePumpUndervoltage());
  bench_io.print(F(" csa_gain ")); bench_io.println((int)drv.getCurrentSenseGain());
}

void board_preinit() {
  pinMode(PHOQUE_BRAKE_PIN, OUTPUT);  // brake MOSFET off (the comparator brake is not set up)
  digitalWrite(PHOQUE_BRAKE_PIN, LOW);
  pinMode(PHOQUE_LED_PIN, OUTPUT);
  digitalWrite(PHOQUE_LED_PIN, HIGH);  // off (active low)

  enc.init(&enc_spi);
  encRead();

  drv.init(&drv_spi);  // PB5 back to SPI1
  drv.clearFault();
  drv.setCurrentSenseGain(CSAGain_40);
  drv.setHighSideChargeCurrent(IDRIVEP_1000mA);
  drv.setHighSideDischargeCurrent(IDRIVEN_2000mA);
  drv.setLowSideChargeCurrent(IDRIVEP_1000mA);
  drv.setLowSideDischargeCurrent(IDRIVEN_2000mA);
  drv.setDriveTime(TDRIVE_4000ns);
  drv.calibrate_current_sense();  // amplifier offset calibration (no PWM yet: MOSFETs off)
  printDrvStatus();
}

// EI<ms>: mean phase currents over <ms> of control loops, without blocking the loop (no SWD on this board: the
// serial port is the only way to read them). Prints "I <ia> <ib> <ic> <max |i|> <loops> <enabled>" [A].
static uint32_t ei_t0 = 0, ei_ms = 0, ei_n = 0;
static float ei_s[3] = {0, 0, 0}, ei_max = 0;
static bool ei_on = false;

static void currentWindowStep() {
  if (!ei_on) return;
  ei_s[0] += dbg.ia; ei_s[1] += dbg.ib; ei_s[2] += dbg.ic;
  float m = max(fabsf(dbg.ia), max(fabsf(dbg.ib), fabsf(dbg.ic)));
  if (m > ei_max) ei_max = m;
  ei_n++;
  if (millis() - ei_t0 >= ei_ms) {
    ei_on = false;
    bench_io.print(F("I "));
    for (int k = 0; k < 3; k++) { bench_io.print(ei_n ? ei_s[k] / ei_n : 0.0f, 4); bench_io.print(' '); }
    bench_io.print(ei_max, 3); bench_io.print(' ');
    bench_io.print(ei_n); bench_io.print(' ');
    bench_io.println(motor.enabled ? 1 : 0);
  }
}

// --- Board log, dumped over USB (no SWD on this board), #124 sequence -------------------------------------------------
// EL<period_us>: log every <period_us> (encoder position + iq [mA], uq [mV], target [mA x 1000 / rad/s x 1000]),
// ED: dump. EV<period_us>: same with the three back-EMF divider pins instead (motor disabled only: bell turned by
// hand or with a drill), for the KV; EW: the same while driven (a static vector: phase voltage vs commanded, dead time).
// EJ<amps>,<ms>,<vmax>: inertia / friction run: torque mode at <amps> until <ms>
// or <vmax> rad/s, then the transistors off (coast) until the bell stops, logged at the EL period.
// EK<period_us>: as EL with Ud [mV] in place of the target (KV plateaus: an error of the zero angle gives Ud ~ speed).
// EN<period_us>: phase currents logged (ADC noise). EC<duty>: the 3 phases at one duty (no current, divider calibration), EC<duty>,<0..2>: one half bridge only, others off, EC: off. EU: commanded phase voltages.
// The board protections (overcurrent, overspeed, heartbeat, run timeout) stay active during EJ.
#ifdef PHOQUE_MOTOR_6427
#define EL_N 400  // RAM: the hall edge log and the EH means take 5 KB here
#else
#define EL_N 800
#endif
struct ElSample {
  uint32_t t_us;   // since the start of the log
  int32_t pos;     // enc_pos [counts, 4096 per turn]
  int16_t a, b, c; // EL/EJ: iq [mA], uq [mV], target [mA or mrad/s]; EV: ADC counts of the U, V, W dividers
  uint8_t en;      // motor enabled
  uint8_t kind;    // 0 EL/EJ, 1 EV/EW, 2 EN, 3 EK
};
static ElSample el_buf[EL_N];
static int el_n = 0;
static bool el_on = false;
static uint8_t el_kind = 0;
static uint32_t el_period = 200, el_t0 = 0, el_last = 0;

// back-EMF dividers (manual 5.3): Vphase = Vpin * 21 - 33 (10k / 1k / 1k), U PA0, V PA1, W PA3 (ADC1)
#define PHOQUE_BEMF_U PA0
#define PHOQUE_BEMF_V PA1
#define PHOQUE_BEMF_W PA3

static void elStart(uint8_t kind, uint32_t period) {
  el_kind = kind;
  el_period = period < 20 ? 20 : period;  // 20 us: every control loop (~47 us) for the current steps (#124)
  el_n = 0;
  el_t0 = el_last = micros();
  el_on = true;
  if (kind == 1) analogReadResolution(12);
}

static int16_t clip16(float x) { return (int16_t)_constrain(x, -32767.0f, 32767.0f); }

static void elStep() {
  if (!el_on) return;
  uint32_t now = micros();
  if (el_n > 0 && now - el_last < el_period) return;
  el_last = now;
  ElSample& e = el_buf[el_n];
  e.t_us = now - el_t0;
  e.pos = enc_pos;
  e.en = motor.enabled ? 1 : 0;
  e.kind = el_kind;
  if (el_kind == 1) {
    e.a = analogRead(PHOQUE_BEMF_U); e.b = analogRead(PHOQUE_BEMF_V); e.c = analogRead(PHOQUE_BEMF_W);
  } else if (el_kind == 2) {  // EN: phase currents [mA] (noise of the current sense, ADC sampling time)
    e.a = clip16(dbg.ia * 1000.0f); e.b = clip16(dbg.ib * 1000.0f); e.c = clip16(dbg.ic * 1000.0f);
  } else {
    e.a = clip16(motor.current.q * 1000.0f);
    e.b = clip16(motor.voltage.q * 1000.0f);
    e.c = clip16(el_kind == 3 ? motor.voltage.d * 1000.0f : motor.target * 1000.0f);
  }
  if (++el_n >= EL_N) {
    el_on = false;
    if (el_kind == 1) analogReadResolution(10);
    bench_io.println(F("EL full"));
  }
}

static void elDump() {
  bench_io.println(F("EL_BEGIN"));
  bench_io.println(el_n && el_buf[0].kind == 1 ? F("t_us,pos,u_adc,v_adc,w_adc,en")
                   : el_n && el_buf[0].kind == 2 ? F("t_us,pos,ia_ma,ib_ma,ic_ma,en")
                   : el_n && el_buf[0].kind == 3 ? F("t_us,pos,iq_ma,uq_mv,ud_mv,en") : F("t_us,pos,iq_ma,uq_mv,target_m,en"));
  for (int k = 0; k < el_n; k++) {
    const ElSample& e = el_buf[k];
    bench_io.print(e.t_us); bench_io.print(',');
    bench_io.print(e.pos); bench_io.print(',');
    bench_io.print(e.a); bench_io.print(',');
    bench_io.print(e.b); bench_io.print(',');
    bench_io.print(e.c); bench_io.print(',');
    bench_io.println(e.en);
  }
  bench_io.println(F("EL_END"));
}

#ifdef HALL_A_PIN
// EH<s>: means per electrical angle over <s> seconds of control loops (every loop, on the board: the USB dump of the EL
// log is too short for a ripple of 1 %), EHD: dump them. EG: dump the hall edge log (t_us, count, and the encoder position,
// or with PHOQUE_NO_ENC the FOC electrical angle [1e-4 rad], which is the commanded angle in open loop).
#define EH_BINS 60
struct EhBin { uint32_t n; float v, iq, id, uq, ud; };
static EhBin eh_bin[EH_BINS];
static uint32_t eh_t0 = 0, eh_ms = 0;
static bool eh_on = false;

static void ehStep() {
  if (!eh_on) return;
  if (!motor.enabled || millis() - eh_t0 >= eh_ms) {
    eh_on = false;
    bench_io.println(motor.enabled ? F("EH done") : F("EH stopped: motor disabled"));
    return;
  }
  int k = (int)(_normalizeAngle(dbg.electrical_angle) * (EH_BINS / _2PI));
  EhBin& b = eh_bin[k < 0 ? 0 : k >= EH_BINS ? EH_BINS - 1 : k];
  b.n++;
  b.v += dbg.velocity; b.iq += dbg.iq; b.id += dbg.id; b.uq += dbg.uq; b.ud += dbg.ud;
}

static void ehDump() {
  bench_io.println(F("EH_BEGIN"));
  bench_io.println(F("bin,n,velocity,iq,id,uq,ud"));
  for (int k = 0; k < EH_BINS; k++) {
    const EhBin& b = eh_bin[k];
    float d = b.n ? 1.0f / b.n : 0.0f;
    bench_io.print(k); bench_io.print(','); bench_io.print(b.n);
    for (float x : {b.v, b.iq, b.id, b.uq, b.ud}) { bench_io.print(','); bench_io.print(x * d, 5); }
    bench_io.println();
  }
  bench_io.println(F("EH_END"));
}

#ifdef HALL_EDGE_N
static void edgeDump() {  // motor disabled only: the dump takes longer than the time between two edges
  uint32_t n = hall_edge_n, first = n > HALL_EDGE_N ? n - HALL_EDGE_N : 0;
  bench_io.println(F("EG_BEGIN"));
  bench_io.println(F("t_us,count,ref"));
  for (uint32_t k = first; k < n; k++) {
    const HallEdge& e = hall_edges[k % HALL_EDGE_N];
    bench_io.print(e.t_us); bench_io.print(','); bench_io.print(e.count); bench_io.print(',');
    bench_io.println(hall_edge_enc_pos[k % HALL_EDGE_N]);
  }
  bench_io.println(F("EG_END"));
}
#endif
#endif

#ifdef BENCH_BOARD_SENSOR
// EJ state: 0 idle, 1 driven, 2 coasting
static int ej_state = 0;
static float ej_amps = 0, ej_vmax = 0;
static uint32_t ej_ms = 0, ej_t0 = 0, ej_tc = 0, ej_still = 0, ej_vt = 0;
static int32_t ej_vpos = 0;
static float ej_v = 0;  // encoder speed over 10 ms [rad/s]
static MotionControlType ej_ctrl = MotionControlType::velocity;

static void ejEnd(const __FlashStringHelper* why) {
  motor.disable();
  motor.target = 0;
  motor.controller = ej_ctrl;
  ej_state = 0;
  bench_io.print(F("EJ done: ")); bench_io.println(why);
}

static void ejStep() {
  if (!ej_state) return;
  uint32_t now = millis();
  if (now - ej_vt >= 10) {
    ej_v = (enc_pos - ej_vpos) * _2PI / SC60228_CPR / ((now - ej_vt) * 1e-3f);
    ej_vpos = enc_pos; ej_vt = now;
  }
  if (ej_state == 1) {
    if (!motor.enabled) { ejEnd(F("motor disabled by a protection")); return; }
    if (fabsf(ej_v) >= ej_vmax || now - ej_t0 >= ej_ms) {
      motor.disable();  // transistors off: the bell coasts
      ej_state = 2; ej_tc = now; ej_still = 0;
    }
    return;
  }
  // coasting: until the bell has stopped for 200 ms, the log is full, or 5 s
  if (fabsf(ej_v) < 0.2f) { if (!ej_still) ej_still = now; } else ej_still = 0;
  if ((ej_still && now - ej_still > 200) || !el_on || now - ej_tc > 5000) ejEnd(F("coast end"));
}

static void ejStart(char* arg) {
  float amps = atof(arg);
  char* c1 = strchr(arg, ',');
  char* c2 = c1 ? strchr(c1 + 1, ',') : nullptr;
  uint32_t ms = c1 ? (uint32_t)atol(c1 + 1) : 300;
  float vmax = c2 ? atof(c2 + 1) : 8.0f;
  if (!cs_init_ok || !sensor_aligned) { bench_io.println(F("EJ refused: encoder not aligned (EA / EZ first)")); return; }
  if (motor.enabled || ej_state) { bench_io.println(F("EJ refused: motor enabled (ME0 first)")); return; }
  if (fabsf(amps) > CURRENT_LIMIT || amps == 0 || ms > 2000 || vmax <= 0 || vmax > VELOCITY_LIMIT) {
    bench_io.println(F("EJ refused: 0 < |amps| <= CURRENT_LIMIT, ms <= 2000, 0 < vmax <= VELOCITY_LIMIT"));
    return;
  }
  ej_amps = amps; ej_ms = ms; ej_vmax = vmax;
  ej_ctrl = motor.controller;
  motor.controller = MotionControlType::torque;
  motor.updateTorqueControlType(TorqueControlType::foc_current);
  motor.target = amps;
  elStart(0, el_period);
  ej_vpos = enc_pos; ej_vt = ej_t0 = millis(); ej_v = 0;
  ej_state = 1;
  motor.enable();
  bench_io.print(F("EJ: ")); bench_io.print(amps, 2); bench_io.print(F(" A for ")); bench_io.print(ms);
  bench_io.print(F(" ms or ")); bench_io.print(vmax, 1); bench_io.println(F(" rad/s, then coast"));
}
#endif

void board_step() {
  currentWindowStep();
  if (enc_on) encRead();
  elStep();
#ifdef HALL_A_PIN
  ehStep();
#endif
#ifdef BENCH_BOARD_SENSOR
  ejStep();
#endif
  if (digitalRead(PHOQUE_DRV_NFAULT) == LOW) {
    if (!nfault_seen && motor.enabled) bench_disable(F("DRV8323 nFAULT"));
    nfault_seen = 1;
  } else {
    nfault_seen = 0;
  }
}

void board_hall_edge(uint32_t k) {
#ifdef HALL_EDGE_N
#ifdef PHOQUE_NO_ENC
  hall_edge_enc_t[k] = 0;
  hall_edge_enc_pos[k] = (int32_t)(motor.electrical_angle * 1e4f);
#else
  hall_edge_enc_t[k] = enc_t_us;
  hall_edge_enc_pos[k] = enc_pos;
#endif
#endif
}

#ifdef BENCH_BOARD_SENSOR
// the encoder as the motor sensor: angle of the read done in board_step (before loopFOC), no second SPI read
class EncSensor : public Sensor {
 public:
  void begin() { Sensor::init(); }  // init() is protected in this library version
  float getSensorAngle() override {
    // in the loop board_step has just read it; in blocking routines (initFOC alignment) the loop is paused: read here
    if (micros() - enc_try_us > 100) encRead();
    int32_t a = enc_last < 0 ? 0 : enc_last;
    return a * _2PI / SC60228_CPR;
  }
};
static EncSensor enc_sensor;
Sensor* board_sensor() { return &enc_sensor; }
#endif

// EB: restart into the STM32 system bootloader (USB DFU) without the BOOT / RESET buttons, motor disabled only.
// The USB device is detached first (internal D+ pull-up off) so the PC sees the DFU device enumerate.
static void jumpToBootloader() {
#ifdef BENCH_SIMULATOR
  driver.disable();
  bench_io.println(F("restarting into the USB DFU bootloader (simulator: nothing happens)"));
  return;
#endif
  const uint32_t sys = 0x1FFF0000u;  // G431 system memory
  driver.disable();
  bench_io.println(F("restarting into the USB DFU bootloader"));
  bench_io.flush();
  delay(100);
#ifndef BENCH_SIMULATOR
  USB->BCDR &= ~USB_BCDR_DPPU;  // D+ pull-up off: USB detach
  USB->CNTR = USB_CNTR_FRES | USB_CNTR_PDWN;
  delay(200);
  __disable_irq();
  SysTick->CTRL = 0;
  SysTick->LOAD = 0;
  SysTick->VAL = 0;
  for (int i = 0; i < 8; i++) { NVIC->ICER[i] = 0xFFFFFFFFu; NVIC->ICPR[i] = 0xFFFFFFFFu; }
  HAL_RCC_DeInit();
  __HAL_RCC_SYSCFG_CLK_ENABLE();
  __HAL_SYSCFG_REMAPMEMORY_SYSTEMFLASH();
  __set_MSP(*(volatile uint32_t*)sys);
  __enable_irq();
  void (*boot)(void) = (void (*)(void))(*(volatile uint32_t*)(sys + 4));
  boot();
  while (1) { }
#endif
}

void board_command(char* cmd) {
  if (cmd[0] == 'I') {
    long ms = atol(cmd + 1);
    ei_ms = ms > 0 ? (uint32_t)ms : 100;
    ei_s[0] = ei_s[1] = ei_s[2] = 0; ei_max = 0; ei_n = 0;
    ei_t0 = millis();
    ei_on = true;
    return;
  }
  if (cmd[0] == 'M') {  // EM<foc V>,<align V>: session voltages (#124), motor disabled, each <= PHOQUE_SESSION_MAX_V
    char* c2 = strchr(cmd + 1, ',');
    if (cmd[1] != 0) {
      float f = atof(cmd + 1), al = c2 ? atof(c2 + 1) : motor.voltage_sensor_align;
      if (motor.enabled) { bench_io.println(F("EM refused: motor enabled (ME0 first)")); return; }
      if (!(f > 0 && f <= PHOQUE_SESSION_MAX_V && al > 0 && al <= PHOQUE_ALIGN_MAX_V)) {
        bench_io.println(F("EM refused: out of 0..PHOQUE_SESSION_MAX_V / PHOQUE_ALIGN_MAX_V")); return;
      }
      bench_set_session_voltage(f, al);
    }
    bench_io.print(F("EM foc ")); bench_io.print(bench_foc_voltage_limit(), 3);
    bench_io.print(F(" align ")); bench_io.print(motor.voltage_sensor_align, 3);
    bench_io.print(F(" max ")); bench_io.println(PHOQUE_SESSION_MAX_V, 2);
    return;
  }
  if (cmd[0] == 'L') { long p = atol(cmd + 1); elStart(0, p > 0 ? (uint32_t)p : el_period); return; }
  if (cmd[0] == 'K') { long p = atol(cmd + 1); elStart(3, p > 0 ? (uint32_t)p : el_period); return; }
  if (cmd[0] == 'D') { elDump(); return; }
  if (cmd[0] == 'O') {  // EO: current sense offsets of the start-up calibration [V] (ideal: VREF/2 of the DRV8323 amplifiers)
    bench_io.print(F("O ")); bench_io.print(currentSense.offset_ia, 5); bench_io.print(' ');
    bench_io.print(currentSense.offset_ib, 5); bench_io.print(' '); bench_io.println(currentSense.offset_ic, 5);
    return;
  }
  if (cmd[0] == 'N') { long p = atol(cmd + 1); elStart(2, p > 0 ? (uint32_t)p : el_period); return; }
  if (cmd[0] == 'V' || cmd[0] == 'W') {  // EV: back-EMF, motor disabled only; EW: phase voltages while driven (dead time)
    if (cmd[0] == 'V' && motor.enabled) { bench_io.println(F("EV refused: motor enabled (ME0 first)")); return; }
    long p = atol(cmd + 1);
    elStart(1, p > 0 ? (uint32_t)p : 200);
    return;
  }
  if (cmd[0] == 'C') {  // EC<duty 0..1>: the 3 phases at the SAME duty (no current), motor disabled only: divider calibration
    if (motor.enabled) { bench_io.println(F("EC refused: motor enabled (ME0 first)")); return; }
    float f = atof(cmd + 1);
    if (cmd[1] < '0' || cmd[1] > '9' || f <= 0) { driver.disable(); bench_io.println(F("EC off")); return; }
    f = _constrain(f, 0.05f, 0.95f);
    float u = f * driver.voltage_power_supply;
    // EC<duty>,<0|1|2>: only that half bridge switches, the two others high impedance (#124, 23/12: tells a silent
    // output apart while the motor ties the three nodes together; no current path through the motor)
    const char* c = strchr(cmd, ',');
    int only = c ? atoi(c + 1) : -1;
    driver.enable();
    if (only >= 0 && only <= 2) {
      PhaseState on = PhaseState::PHASE_ON, off = PhaseState::PHASE_OFF;
      driver.setPhaseState(only == 0 ? on : off, only == 1 ? on : off, only == 2 ? on : off);
    }
    driver.setPwm(u, u, u);
    if (only >= 0 && only <= 2) { bench_io.print(F("EC only ")); bench_io.print("UVW"[only]); bench_io.print(' '); }
    bench_io.print(F("EC duty ")); bench_io.print(f, 3);
    bench_io.print(F(" phase ")); bench_io.print(u, 3);
    bench_io.print(F(" V vbus ")); bench_io.println(dbg.vbus, 3);
    return;
  }
  if (cmd[0] == 'U') {  // EU: commanded phase voltages (with the dead-time compensation), bus voltage, currents
    bench_io.print(F("U ")); bench_io.print(motor.Ua, 4); bench_io.print(' '); bench_io.print(motor.Ub, 4);
    bench_io.print(' '); bench_io.print(motor.Uc, 4); bench_io.print(' '); bench_io.print(dbg.vbus, 3);
    bench_io.print(' '); bench_io.print(dbg.ia, 3); bench_io.print(' '); bench_io.print(dbg.ib, 3);
    bench_io.print(' '); bench_io.print(dbg.ic, 3); bench_io.print(' '); bench_io.println(motor.enabled ? 1 : 0);
    return;
  }
#ifdef HALL_A_PIN
  if (cmd[0] == 'H') {
    if (cmd[1] == 'D') { ehDump(); return; }
    float s = atof(cmd + 1);
    if (!(s > 0 && s <= 28)) { bench_io.println(F("EH refused: 0 < s <= 28")); return; }
    memset(eh_bin, 0, sizeof eh_bin);
    eh_ms = (uint32_t)(s * 1000.0f); eh_t0 = millis(); eh_on = true;
    return;
  }
#ifdef HALL_EDGE_N
  if (cmd[0] == 'G') {
    if (motor.enabled) { bench_io.println(F("EG refused: motor enabled (ME0 first)")); return; }
    edgeDump();
    return;
  }
#endif
  if (cmd[0] == 'Z') {  // EZ<zero rad>,<1 CW | -1 CCW>: hall alignment found by the tool; the motor does not move
    char* c = strchr(cmd + 1, ',');
    int dir = c ? atoi(c + 1) : 0;
    if (motor.enabled) { bench_io.println(F("EZ refused: motor enabled (ME0 first)")); return; }
    bool arg = cmd[1] > ' ';  // not the end of line, which Commander leaves in cmd
    if (arg && (dir == 1 || dir == -1)) {
      motor.zero_electric_angle = _normalizeAngle(atof(cmd + 1));
      motor.sensor_direction = dir == 1 ? Direction::CW : Direction::CCW;
    } else if (arg) { bench_io.println(F("EZ refused: EZ<zero rad>,<1|-1>")); return; }
    bench_io.print(F("hall zero ")); bench_io.print(motor.zero_electric_angle, 4);
    bench_io.print(F(" direction ")); bench_io.println((int)motor.sensor_direction);
    return;
  }
#endif
#ifdef BENCH_BOARD_SENSOR
  if (cmd[0] == 'J') { ejStart(cmd + 1); return; }
#if defined(PHOQUE_ENC_ZERO) && defined(PHOQUE_ENC_DIRECTION)
  if (cmd[0] == 'Z') {  // EZ: link the encoder with the stored zero / direction: no alignment, THE MOTOR DOES NOT MOVE
    if (!cs_init_ok) { bench_io.println(F("EZ refused: current sense init failed")); return; }
    if (motor.enabled) { bench_io.println(F("EZ refused: motor enabled (ME0 first)")); return; }
    if (!enc_on) { enc_on = 1; encRead(); }
    enc_sensor.begin();
    motor.linkSensor(&enc_sensor);
    motor.updateVoltageLimit(bench_foc_voltage_limit());
    motor.zero_electric_angle = PHOQUE_ENC_ZERO;
    motor.sensor_direction = PHOQUE_ENC_DIRECTION;
    int ok = motor.initFOC();  // zero and direction known: the library skips the alignment (no motion)
    motor.disable();
    sensor_aligned = ok ? 1 : 0;
    bench_io.println(ok ? F("Stored alignment used") : F("ALIGNMENT FAILED"));
    bench_io.print(F("zero el. angle: ")); bench_io.println(motor.zero_electric_angle, 4);
    bench_io.print(F("direction: "));      bench_io.println((int)motor.sensor_direction);
    return;
  }
#endif
#endif
  if (cmd[0] == 'B') {
    if (motor.enabled) { bench_io.println(F("EB refused: motor enabled (ME0 first)")); return; }
    jumpToBootloader();
  }
#ifdef BENCH_BOARD_SENSOR
  if (cmd[0] == 'A' && !cs_init_ok) {
    bench_io.println(F("EA refused: current sense init failed"));
    return;
  }
  if (cmd[0] == 'A') {  // EA: link the encoder as the motor sensor and align it (THE MOTOR MOVES at ALIGN_VOLTAGE)
    if (!enc_on) { enc_on = 1; encRead(); }
    enc_sensor.begin();
    bench_align_sensor(&enc_sensor);
    return;
  }
#endif
  if (cmd[0] == '0' || cmd[0] == '1') {
#ifdef BENCH_BOARD_SENSOR
    if (cmd[0] == '0' && sensor_aligned) { bench_io.println(F("encoder is the motor sensor: stays on")); return; }
#endif
    enc_on = cmd[0] == '1';
    bench_io.print(F("encoder read every loop: ")); bench_io.println(enc_on);
    return;
  }
  bench_io.print(F("encoder pos ")); bench_io.print(enc_pos);
  bench_io.print(F(" (")); bench_io.print(enc_pos * 360.0f / SC60228_CPR, 2);
  bench_io.print(F(" deg) reads ")); bench_io.print(enc_reads);
  bench_io.print(F(" errors ")); bench_io.print(enc_errors);
  bench_io.print(F(" on ")); bench_io.println(enc_on);
  printDrvStatus();
  printTemperature();
}

#endif
