// Low-side current sense of the library on a timer without repetition counter (TIM2), checked on a B-G431B-ESC1 on USB alone:
// no motor, no supply, the gate pins stay plain outputs at 0 and TIM1 is never started (simplefoc-work #102).
// The three "sensors" are the PWM pins themselves: PA0, PA1, PA2 are channels 1 to 3 of TIM2 and of ADC1. A reading made while
// the low side of a driver would conduct gives 0 V, one made on the other side of the PWM period gives 3.3 V.
// Built for the generic STM32G431CB: the ESC1 variant has other current sense code. Envs adcusb_*, run with tools/dacloop.py.
// The same file runs on the simulator (Arduino-FOC-sim, sim/stm32/board).
#include <Arduino.h>
#include <SimpleFOC.h>
#include <stdarg.h>
#include "current_sense/hardware_api.h"
#include "drivers/hardware_specific/stm32/stm32_mcu.h"
#ifdef SIM_BOARD
#include "sim_truth.h"
static double analogPin(int adc, int channel, double t) {
  const PinName p = simAdcPin(adc, channel);
  return (p == PA_0 || p == PA_1 || p == PA_2) && simPinHigh(p, t) ? 3.3 : 0;
}
#endif

static const int PINS[3] = {PA0, PA1, PA2}, GATES[6] = {PA8, PA9, PA10, PC13, PA12, PB15};
static const float SUPPLY = 12;
BLDCDriver3PWM driver(PINS[0], PINS[1], PINS[2]);
LowsideCurrentSense cs(1.0f, 1.0f, PINS[0], PINS[1], PINS[2]);  // "amperes" = volts on the pin

static void say(const char* fmt, ...) {
  char b[200];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(b, sizeof b, fmt, ap);
  va_end(ap);
  Serial.println(b);
}
static uint32_t seed = 1;
static uint32_t rnd(uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) % n; }

static bool high() {  // the last results come from the wrong side of the PWM period
  const PhaseCurrent_s c = cs.getPhaseCurrents();
  return c.a > 1.65f || c.b > 1.65f || c.c > 1.65f;
}
static bool quiet() { return TIM2->CNT > TIM2->ARR / 4 && TIM2->CNT < TIM2->ARR * 3 / 4; }
static void setQuiet(float v) { while (!quiet()) {} driver.setPwm(v, v, v); }

enum Way { NO_WRITE, LIBRARY, LIBRARY_QUIET, REGISTERS };
static void play(const char* name, Way way, int n) {
  setQuiet(6);
  delay(2);
  int wrong = 0, flips = 0;
  bool was = high();
  for (int i = 0; i < n; i++) {
    delayMicroseconds(90 + rnd(80));  // more than two PWM periods: the results are those of after the last write
    const bool h = high();
    wrong += h; flips += h != was; was = h;
    const float v = 5 + (i % 3);
    if (way == LIBRARY) { for (volatile uint32_t k = rnd(300); k; k = k - 1) {} driver.setPwm(v, 6, 12 - v); }
    if (way == LIBRARY_QUIET) { while (!quiet()) {} driver.setPwm(v, 6, 12 - v); }
    if (way == REGISTERS) {  // the same values without the library, so without UDIS
      for (volatile uint32_t k = rnd(300); k; k = k - 1) {}
      TIM2->CCR1 = v / SUPPLY * TIM2->ARR; TIM2->CCR2 = 0.5f * TIM2->ARR; TIM2->CCR3 = (1 - v / SUPPLY) * TIM2->ARR;
    }
  }
  say("RESULT %s: %d of %d readings on the wrong side, %d changes of side", name, wrong, n, flips);
}

static void run() {
  const int n =
#ifdef SIM_BOARD
      2000;
#else
      50000;
#endif
  say("BEGIN core %lu MHz, build %s", SystemCoreClock / 1000000,
#ifdef SIMPLEFOC_STM32_ADC_INTERRUPT
      "with SIMPLEFOC_STM32_ADC_INTERRUPT"
#else
      "without option"
#endif
  );
  for (int full = 0; full < 2; full++) {  // the pins can really be read while the timer drives them
    setQuiet(full ? 12 : 0);
    delay(5);
    const PhaseCurrent_s c = cs.getPhaseCurrents();
    say("CONTROL duty %d %%: %d %d %d mV", full * 100, (int)(c.a * 1000), (int)(c.b * 1000), (int)(c.c * 1000));
  }
  play("no write of the duty cycles", NO_WRITE, n);
  play("written by the library at any instant", LIBRARY, n);
  play("written by the library far from the ends of the count", LIBRARY_QUIET, n);
  play("written in the registers at any instant, without UDIS", REGISTERS, n);
  say("DACLOOP END");
}

void setup() {
#ifdef SIM_BOARD
  sim_analog = analogPin;
#else
  Serial.setRx(PB4); Serial.setTx(PB3);  // ST-Link of the ESC1
#endif
  for (int g : GATES) { digitalWrite(g, LOW); pinMode(g, OUTPUT); digitalWrite(g, LOW); }
  Serial.begin(115200);
#ifndef SIM_BOARD
  delay(100);
  const float bus = analogRead(PA0) * 3.3f / 1024 * (169 + 18) / 18;  // resistors of the ESC1
  if (bus > 6) { say("DACLOOP STOP: %d mV on the bus, this test is for USB alone", (int)(bus * 1000)); while (1) {} }
#endif
  driver.voltage_power_supply = SUPPLY;
  driver.pwm_frequency = 25000;
  bool ok = driver.init();
  cs.linkDriver(&driver);
  driver.enable();
  ok = ok && cs.init();
  cs.offset_ia = cs.offset_ib = cs.offset_ic = 0;
  for (int p : PINS) pinmap_pinout(digitalPinToPinName(p), PinMap_TIM);  // the ADC has taken the pins, the timer again
  if (!ok) { say("DACLOOP STOP: init failed"); while (1) {} }
  say("DACLOOP ready");
#ifdef SIM_BOARD
  run();
  sim_end();
#endif
}
void loop() {
  static uint32_t last = 0;
  if (Serial.read() == 'R') { run(); last = millis() + 5000; }
  if ((int32_t)(millis() - last) > 1000) { last = millis(); say("DACLOOP ready"); }  // no reset needed to run it again
}
