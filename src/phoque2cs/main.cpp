/**
 * Phoque2 - the designer's own current sense, unchanged (simplefoc-work #124).
 *
 * Moddingear's Phoque2_CurrentSense (3 phases: U on ADC1, V and W on ADC2, regular conversions + DMA triggered by
 * TIM1, 6.5-cycle sampling, HAL ADC self-calibration, integer offset sums) and his DRV832xDriver6PWM, with the same
 * DRV8323 settings as his Phoque example. Goal: find the bugs of his code with his code, for a board-only feedback.
 *
 * NOT his example's motor setup: no BLDCMotor, no alignment, no initFOC (his example aligns at 3 V at boot, about
 * 30-100 A on the 0.03 Ohm bench motor). The power stage stays OFF (all MOSFETs off) until a command:
 *   S        status: Vbus (his formula and the bench gain), temperature (his LUT, raw, both NTC topologies), nFAULT,
 *            offsets [V] found by his calibration
 *   R        raw ADC values of the three currents, Vbus, temperature
 *   P<f>     the three phases at the same duty f (0..0.95): zero current, like his calibration. P alone: all off
 *   O        his calibrateOffsets() again, at the current P state (prints the new offsets)
 *   N<n>     n current reads (default 2000, one every 53 us): mean, sd, min, max per phase [mA], sd in ADC steps
 *   U<v> V<v> W<v>  static vector: that phase at <v> volts, the two others at 0 (v <= L, 0.6 V at boot). Motor current:
 *            needs the go. Lasts T ms (default 1000, max 3000), then all off. Cut on any |i| > 4 A or nFAULT low.
 *            Prints "VEC <phase> <v> <ms> ia ib ic (mean A) imax n reason"
 *   T<ms>    duration of the next static vectors
 *   L<v>     maximum vector voltage (0.6 V at boot, never above 1 V): the session tool raises it within the go line's maximum
 *   EB       restart into the USB DFU bootloader (power stage off first), as the bench firmware: tools/phoque/dfu_cycle.py
 * The DRV8323 nFAULT pin is checked in each loop: low = power stage off.
 */
#include <Arduino.h>
#include <SPI.h>
#include <SimpleFOC.h>
#include <SimpleFOCDrivers.h>
#include <drivers/drv832x/drv832x.h>
#include <current_sense/phoque2/Phoque2_CurrentSense.hpp>

// bench limits (include/board_phoque2.h): never the example's 3-6 V
#define VECTOR_MAX_V 0.6f        // at boot; L<v> raises it within the go line's maximum, never above VECTOR_CEILING_V
#define VECTOR_CEILING_V 1.0f
#define CUT_A 4.0f
#define VECTOR_MAX_MS 3000
#define BENCH_VBUS_GAIN 24.2f  // measured 21/12 against the meter (variant VBUS_MUL_FACTOR 23)

// exposes his protected calibration, nothing else changed
class BenchPhoque2CS : public Phoque2_CurrentSense {
public:
  using Phoque2_CurrentSense::Phoque2_CurrentSense;
  void recalibrate() { calibrateOffsets(); }
  float offA() const { return offset_ia; }
  float offB() const { return offset_ib; }
  float offC() const { return offset_ic; }
};

// as in his example (pins from the PHOQUE2 variant)
static DRV832xDriver6PWM driver(A_PHASE_UH, A_PHASE_UL, A_PHASE_VH, A_PHASE_VL, A_PHASE_WH, A_PHASE_WL, PIN_SS_DRIVER,
                                NOT_SET, NOT_SET, 2000000);
static BenchPhoque2CS cs(3e-3f, 40.f);
static Phoque_CurrentSense& csb = cs;  // calls through the base class, as the library does
static Commander command(Serial);

static float vec_max_v = VECTOR_MAX_V;
static float duty = 0;            // P state (0 = all off)
static uint32_t vec_ms = 1000;    // duration of the next static vector
static bool vec_on = false;
static char vec_phase = 0;
static float vec_v = 0;
static uint32_t vec_t0 = 0, vec_n = 0;
static float vec_s[3], vec_max = 0;

static void allOff() {
  driver.setPwm(0, 0, 0);
  driver.disable();
  duty = 0;
  vec_on = false;
}

static float vbusHis() { return csb.readMillivolt(A_VBUS) * VBUS_MUL_FACTOR; }

static void printTemperature() {
  uint16_t raw = csb.readRaw(A_TEMPERATURE);
  float v = raw / 4095.0f * 3.3f;
  const float r_fix = 22000.0f, r25 = 100000.0f, beta = 4250.0f;
  float r_top = (v > 0.01f) ? r_fix * (3.3f / v - 1.0f) : NAN;  // NTC to 3.3 V
  float r_bot = (v < 3.29f) ? r_fix * v / (3.3f - v) : NAN;     // NTC to ground (his LUT)
  auto degc = [&](float r) { return 1.0f / (logf(r / r25) / beta + 1.0f / 298.15f) - 273.15f; };
#if defined(NTC_B_CONSTANT) && defined(NTC_T0)
  Serial.print(F("temp his ")); Serial.print(csb.read_temperature());
#else
  Serial.print(F("temp his (no NTC_T0 in the variant)"));
#endif
  Serial.print(F(" C, raw ")); Serial.print(raw);
  Serial.print(F(", NTC high side ")); Serial.print(degc(r_top), 1);
  Serial.print(F(" C, NTC low side ")); Serial.print(degc(r_bot), 1); Serial.println(F(" C"));
}

static void printOffsets() {
  Serial.print(F("offsets V ")); Serial.print(cs.offA(), 5); Serial.print(' ');
  Serial.print(cs.offB(), 5); Serial.print(' '); Serial.print(cs.offC(), 5);
  Serial.print(F(" (steps ")); Serial.print(cs.offA() / 3.3f * 4096.0f, 1); Serial.print(' ');
  Serial.print(cs.offB() / 3.3f * 4096.0f, 1); Serial.print(' ');
  Serial.print(cs.offC() / 3.3f * 4096.0f, 1); Serial.println(')');
}

static void onStatus(char*) {
  float vh = vbusHis();
  Serial.print(F("vbus his ")); Serial.print(vh, 2);
  Serial.print(F(" V, bench gain ")); Serial.print(vh / VBUS_MUL_FACTOR * BENCH_VBUS_GAIN, 2);
  Serial.print(F(" V, nFAULT ")); Serial.print(digitalRead(PIN_NFAULT));
  Serial.print(F(", duty ")); Serial.println(duty, 3);
  printTemperature();
  printOffsets();
}

static void onRaw(char*) {
  Serial.print(F("raw U ")); Serial.print(csb.readRaw(A_CURRU));
  Serial.print(F(" V ")); Serial.print(csb.readRaw(A_CURRV));
  Serial.print(F(" W ")); Serial.print(csb.readRaw(A_CURRW));
  Serial.print(F(" vbus ")); Serial.print(csb.readRaw(A_VBUS));
  Serial.print(F(" temp ")); Serial.println(csb.readRaw(A_TEMPERATURE));
}

static void onDuty(char* a) {
  if (vec_on) { Serial.println(F("P refused: vector running")); return; }
  float f = (a && *a) ? atof(a) : 0;
  if (f <= 0) { allOff(); Serial.println(F("P off")); return; }
  f = _constrain(f, 0.0f, 0.95f);
  driver.voltage_power_supply = vbusHis();
  float u = f * driver.voltage_power_supply;
  driver.voltage_limit = driver.voltage_power_supply;  // equal duty on the 3 phases: no phase-to-phase voltage
  driver.enable();
  driver.setPwm(u, u, u);
  driver.voltage_limit = VECTOR_MAX_V;
  duty = f;
  Serial.print(F("P duty ")); Serial.print(f, 3); Serial.print(F(" phase ")); Serial.print(u, 3);
  Serial.print(F(" V vbus ")); Serial.println(driver.voltage_power_supply, 2);
}

// G: ADC1 set-up seen by the temperature channel (#124). G<n>: sampling time code n (0..7 = 2.5..640.5 cycles) for that
// channel only
static void onTempDiag(char* c) {
  if (c[0] >= '0' && c[0] <= '7') {
    uint32_t n = c[0] - '0';
    ADC1->CR |= ADC_CR_ADSTP;
    uint32_t t0 = millis();
    while ((ADC1->CR & ADC_CR_ADSTART) && millis() - t0 < 10) {}
    MODIFY_REG(ADC1->SMPR2, 7UL << 3, n << 3);  // channel 11
    ADC1->CR |= ADC_CR_ADSTART;
    delay(20);
  }
  Serial.print(F("SQR1 ")); Serial.print(ADC1->SQR1, HEX);
  Serial.print(F(" SMPR1 ")); Serial.print(ADC1->SMPR1, HEX); Serial.print(F(" SMPR2 ")); Serial.print(ADC1->SMPR2, HEX);
  Serial.print(F(" DIFSEL ")); Serial.print(ADC1->DIFSEL, HEX); Serial.print(F(" CFGR ")); Serial.print(ADC1->CFGR, HEX);
  Serial.print(F(" CFGR2 ")); Serial.print(ADC1->CFGR2, HEX); Serial.print(F(" CCR ")); Serial.print(ADC12_COMMON->CCR, HEX);
  Serial.print(F(" PB12 mode ")); Serial.print((GPIOB->MODER >> 24) & 3); Serial.print(F(" pull ")); Serial.println((GPIOB->PUPDR >> 24) & 3);
  onRaw(nullptr);
}

// H: pin states, then PB12 converted alone (software start, 640.5 cycles), the PWM-triggered sequence stopped; the sequence
// is not restarted: flash or restart after it
static uint16_t single(uint32_t ch) {
  ADC1->SQR1 = ch << 6;
  ADC1->ISR = ADC_ISR_EOC | ADC_ISR_EOS | ADC_ISR_OVR;
  ADC1->CR |= ADC_CR_ADSTART;
  uint32_t t0 = millis();
  while (!(ADC1->ISR & ADC_ISR_EOC) && millis() - t0 < 10) {}
  return ADC1->DR;
}

static void onAlone(char*) {
  { static GPIO_TypeDef* const g[3] = {GPIOA, GPIOB, GPIOC};
    for (int k = 0; k < 3; k++) {
      Serial.print(F("GPIO")); Serial.print((char)('A' + k)); Serial.print(F(" mode ")); Serial.print(g[k]->MODER, HEX);
      Serial.print(F(" pull ")); Serial.print(g[k]->PUPDR, HEX); Serial.print(F(" in ")); Serial.print(g[k]->IDR, HEX);
      Serial.print(F(" out ")); Serial.println(g[k]->ODR, HEX);
    }
    Serial.print(F("OPAMP1-3 ")); Serial.print(OPAMP1->CSR, HEX); Serial.print(' '); Serial.print(OPAMP2->CSR, HEX); Serial.print(' ');
    Serial.print(OPAMP3->CSR, HEX); Serial.print(F(" COMP1-4 ")); Serial.print(COMP1->CSR, HEX); Serial.print(' ');
    Serial.print(COMP2->CSR, HEX); Serial.print(' '); Serial.print(COMP3->CSR, HEX); Serial.print(' '); Serial.println(COMP4->CSR, HEX); }
  ADC1->CR |= ADC_CR_ADSTP;
  uint32_t t0 = millis();
  while ((ADC1->CR & ADC_CR_ADSTART) && millis() - t0 < 10) {}
  CLEAR_BIT(ADC1->CFGR, ADC_CFGR_EXTEN | ADC_CFGR_DMAEN | ADC_CFGR_DMACFG);
  SET_BIT(ADC1->SMPR2, 7UL << 3);
  // same readings on PB12 (channel 11) and, as a control, on PB0 (channel 15, bus voltage divider)
  const struct { const char* name; uint32_t ch, pos; } pins[] = {{"PB12", 11, 12}, {"PB0", 15, 0}};
  SET_BIT(ADC1->SMPR2, 7UL << 15);
  for (auto& q : pins) {
    Serial.print(q.name); Serial.print(F(" after a pause [ms]"));
    for (int w : {1, 20, 200}) { delay(w); Serial.print(' '); Serial.print(w); Serial.print(':'); Serial.print(single(q.ch)); }
    uint16_t v = 0;
    for (int k = 0; k < 1000; k++) v = single(q.ch);
    Serial.print(F(", x1000 ")); Serial.print(v);
    single(3); Serial.print(F(", after U ")); Serial.print(single(q.ch));
    for (uint32_t pull = 1; pull <= 2; pull++) {   // 1 = up, 2 = down, input mode; then analog again
      MODIFY_REG(GPIOB->MODER, 3UL << (2 * q.pos), 0);
      MODIFY_REG(GPIOB->PUPDR, 3UL << (2 * q.pos), pull << (2 * q.pos));
      delay(5);
      MODIFY_REG(GPIOB->PUPDR, 3UL << (2 * q.pos), 0);
      SET_BIT(GPIOB->MODER, 3UL << (2 * q.pos));
      delay(1);
      Serial.print(pull == 1 ? F(", 1 ms after pull-up ") : F(", after pull-down ")); Serial.print(single(q.ch));
    }
    Serial.println();
  }
}

// X: look for the NTC divider (2.68 V on the board, 23/12) on every analog pin that is not a driver, brake, SPI or current
// sense pin: each one converted alone, after a conversion of a low then of a high pin (a driven pin gives twice the same value)
static uint16_t convert(ADC_TypeDef* adc, uint32_t ch) {
  adc->SQR1 = ch << 6;
  adc->ISR = ADC_ISR_EOC | ADC_ISR_EOS | ADC_ISR_OVR;
  adc->CR |= ADC_CR_ADSTART;
  uint32_t t0 = millis();
  while (!(adc->ISR & ADC_ISR_EOC) && millis() - t0 < 10) {}
  return adc->DR;
}

static void onScan(char*) {
  for (ADC_TypeDef* adc : {ADC1, ADC2}) {
    adc->CR |= ADC_CR_ADSTP;
    uint32_t t0 = millis();
    while ((adc->CR & ADC_CR_ADSTART) && millis() - t0 < 10) {}
    CLEAR_BIT(adc->CFGR, ADC_CFGR_EXTEN | ADC_CFGR_DMAEN | ADC_CFGR_DMACFG);
  }
  const struct { const char* name; ADC_TypeDef* adc; uint32_t ch; GPIO_TypeDef* port; uint32_t pos; } pins[] = {
    {"PB12", ADC1, 11, GPIOB, 12}, {"PB11", ADC1, 14, GPIOB, 11}, {"PA0", ADC1, 1, GPIOA, 0}, {"PA1", ADC1, 2, GPIOA, 1},
    {"PA3", ADC1, 4, GPIOA, 3}, {"PB0", ADC1, 15, GPIOB, 0}, {"PA4", ADC2, 17, GPIOA, 4}, {"PA6", ADC2, 3, GPIOA, 6},
    {"PB2", ADC2, 12, GPIOB, 2}};
  for (auto& q : pins) {
    MODIFY_REG(q.port->PUPDR, 3UL << (2 * q.pos), 0);
    SET_BIT(q.port->MODER, 3UL << (2 * q.pos));
    __IO uint32_t* smpr = q.ch < 10 ? &q.adc->SMPR1 : &q.adc->SMPR2;
    SET_BIT(*smpr, 7UL << (3 * (q.ch % 10)));
    uint16_t v[2];
    for (uint32_t k = 0; k < 2; k++) {   // 640.5 cycles; the pin is charged low, then high by the internal pull
      MODIFY_REG(q.port->MODER, 3UL << (2 * q.pos), 0);
      MODIFY_REG(q.port->PUPDR, 3UL << (2 * q.pos), (k ? 1UL : 2UL) << (2 * q.pos));
      delay(5);
      MODIFY_REG(q.port->PUPDR, 3UL << (2 * q.pos), 0);
      SET_BIT(q.port->MODER, 3UL << (2 * q.pos));
      delay(1);
      v[k] = convert(q.adc, q.ch);
    }
    Serial.print(q.name); Serial.print(' '); Serial.print(v[0]); Serial.print('/'); Serial.print(v[1]); Serial.print(F("  "));
  }
  Serial.println();
}

static void onOffsets(char*) {
  if (vec_on) { Serial.println(F("O refused: vector running")); return; }
  cs.recalibrate();
  printOffsets();
}

static void onNoise(char* a) {
  if (vec_on) { Serial.println(F("N refused: vector running")); return; }
  int n = (a && *a) ? atoi(a) : 2000;
  n = _constrain(n, 10, 20000);
  double s[3] = {0, 0, 0}, q[3] = {0, 0, 0};
  float mn[3] = {1e9, 1e9, 1e9}, mx[3] = {-1e9, -1e9, -1e9};
  for (int k = 0; k < n; k++) {
    PhaseCurrent_s c = csb.getPhaseCurrents();
    float v[3] = {c.a * 1000.0f, c.b * 1000.0f, c.c * 1000.0f};
    for (int j = 0; j < 3; j++) {
      s[j] += v[j]; q[j] += (double)v[j] * v[j];
      mn[j] = min(mn[j], v[j]); mx[j] = max(mx[j], v[j]);
    }
    delayMicroseconds(53);  // not a multiple of the PWM period
  }
  const float step_ma = 3.3f / 4096.0f / (3e-3f * 40.f) * 1000.0f;
  Serial.print(F("N ")); Serial.print(n); Serial.print(F(" duty ")); Serial.println(duty, 3);
  const char* names = "UVW";
  for (int j = 0; j < 3; j++) {
    double m = s[j] / n, sd = sqrt(max(0.0, q[j] / n - m * m));
    Serial.print(F("  ")); Serial.print(names[j]);
    Serial.print(F(" mean ")); Serial.print(m, 1); Serial.print(F(" sd ")); Serial.print(sd, 1);
    Serial.print(F(" min ")); Serial.print(mn[j], 1); Serial.print(F(" max ")); Serial.print(mx[j], 1);
    Serial.print(F(" mA, sd ")); Serial.print(sd / step_ma, 2); Serial.println(F(" steps"));
  }
}

static void startVector(char phase, char* a) {
  if (vec_on) { Serial.println(F("vector refused: already running")); return; }
  float v = (a && *a) ? atof(a) : 0;
  if (!(v > 0) || v > vec_max_v) { Serial.println(F("vector refused: v out of 0..L")); return; }
  if (digitalRead(PIN_NFAULT) == LOW) { Serial.println(F("vector refused: nFAULT low")); return; }
  driver.voltage_power_supply = vbusHis();
  if (driver.voltage_power_supply < 8.0f) { Serial.println(F("vector refused: Vbus < 8 V")); return; }
  driver.voltage_limit = vec_max_v;
  vec_phase = phase; vec_v = v; vec_n = 0; vec_max = 0;
  vec_s[0] = vec_s[1] = vec_s[2] = 0;
  driver.enable();
  driver.setPwm(phase == 'U' ? v : 0, phase == 'V' ? v : 0, phase == 'W' ? v : 0);
  duty = 0;
  vec_t0 = millis();
  vec_on = true;
}
static void onU(char* a) { startVector('U', a); }
static void onV(char* a) { startVector('V', a); }
static void onW(char* a) { startVector('W', a); }
static void onL(char* a) {
  if (vec_on) { Serial.println(F("L refused: vector running")); return; }
  if (a && *a) {
    float v = atof(a);
    if (!(v > 0 && v <= VECTOR_CEILING_V)) { Serial.println(F("L refused: out of 0..1 V")); return; }
    vec_max_v = v;
  }
  Serial.print(F("L ")); Serial.println(vec_max_v, 3);
}
static void onT(char* a) {
  vec_ms = _constrain((uint32_t)atoi(a), (uint32_t)50, (uint32_t)VECTOR_MAX_MS);
  Serial.print(F("T ")); Serial.println(vec_ms);
}

static void endVector(const char* reason) {
  uint32_t ms = millis() - vec_t0;
  allOff();
  float n = vec_n ? vec_n : 1;
  Serial.print(F("VEC ")); Serial.print(vec_phase); Serial.print(' '); Serial.print(vec_v, 3); Serial.print(' ');
  Serial.print(ms); Serial.print(' ');
  Serial.print(vec_s[0] / n, 4); Serial.print(' '); Serial.print(vec_s[1] / n, 4); Serial.print(' ');
  Serial.print(vec_s[2] / n, 4); Serial.print(' '); Serial.print(vec_max, 3); Serial.print(' ');
  Serial.print(vec_n); Serial.print(' '); Serial.println(reason);
}

static void vectorStep() {
  if (!vec_on) return;
  PhaseCurrent_s c = csb.getPhaseCurrents();
  float m = max(fabsf(c.a), max(fabsf(c.b), fabsf(c.c)));
  if (m > vec_max) vec_max = m;
  if (m > CUT_A) { endVector("CUT_overcurrent"); return; }
  if (digitalRead(PIN_NFAULT) == LOW) { endVector("CUT_nFAULT"); return; }
  // first 100 ms not averaged (current rise, L/R ~ 0.5 ms)
  if (millis() - vec_t0 > 100) { vec_s[0] += c.a; vec_s[1] += c.b; vec_s[2] += c.c; vec_n++; }
  if (millis() - vec_t0 >= vec_ms) endVector("done");
}

// EB: same code as lib/testbench/src/board_phoque2.cpp (D+ pull-up off, then jump to the G431 system memory)
static void onE(char* a) {
  if (!a || a[0] != 'B') { Serial.println(F("E: only EB here")); return; }
  allOff();
  Serial.println(F("restarting into the USB DFU bootloader"));
  Serial.flush();
  delay(100);
  USB->BCDR &= ~USB_BCDR_DPPU;
  USB->CNTR = USB_CNTR_FRES | USB_CNTR_PDWN;
  delay(200);
  const uint32_t sys = 0x1FFF0000u;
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
}

void setup() {
  // brake MOSFET off: the comparator brake is not set up here (his example sets it to INFINITY = never on)
  pinMode(BRAKE_RESISTOR, OUTPUT);
  digitalWrite(BRAKE_RESISTOR, LOW);
  pinMode(LED_BUILTIN, OUTPUT);
  pinMode(A_VBUS, INPUT_ANALOG);
  pinMode(PIN_NFAULT, INPUT);  // not given to his driver (NOT_SET in his example): read here
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) {}
  SimpleFOCDebug::enable(&Serial);

  // his example: supply voltage read once with analogRead, then driver.init + DRV8323 settings
  analogReadResolution(12);
  driver.voltage_power_supply = analogRead(A_VBUS) * VBUS_MUL_FACTOR * 3.3f / ((1 << 12) - 1);
  driver.voltage_limit = VECTOR_MAX_V;
  driver.init();
  driver.setCurrentSenseGain(CSAGain_40);
  driver.setHighSideChargeCurrent(IDRIVEP_1000mA);
  driver.setHighSideDischargeCurrent(IDRIVEN_2000mA);
  driver.setLowSideChargeCurrent(IDRIVEP_1000mA);
  driver.setLowSideDischargeCurrent(IDRIVEN_2000mA);
  driver.setDriveTime(TDRIVE_4000ns);
  driver.calibrate_current_sense();

  // his current sense: init() sets the three phases to voltage_limit/2 (0.3 V), calibrates, then setPwm(0,0,0)
  cs.linkDriver(&driver);
  int ok = cs.init();
  allOff();
  Serial.print(F("Phoque2 designer current sense (his code, motor never aligned): init "));
  Serial.println(ok);
  command.add('S', onStatus, "status");
  command.add('R', onRaw, "raw ADC");
  command.add('G', onTempDiag, "temperature channel set-up, G<n> sampling time");
  command.add('H', onAlone, "pin states, PB12 converted alone (restart after)");
  command.add('X', onScan, "look for the NTC on the other analog pins (restart after)");
  command.add('P', onDuty, "equal duty P<f>, P = off");
  command.add('O', onOffsets, "recalibrate offsets");
  command.add('N', onNoise, "noise N<n>");
  command.add('U', onU, "vector U<v>");
  command.add('V', onV, "vector V<v>");
  command.add('W', onW, "vector W<v>");
  command.add('T', onT, "vector duration T<ms>");
  command.add('L', onL, "vector voltage maximum L<v> (<= 1 V)");
  command.add('E', onE, "EB: DFU bootloader");
#ifdef BENCH_SAMPLETIME_LABEL
  Serial.println(F("current sampling time: " BENCH_SAMPLETIME_LABEL));
#else
  Serial.println(F("current sampling time: 6.5 cycles (his code)"));
#endif
  onStatus(nullptr);
}

void loop() {
  vectorStep();
  if (!vec_on && digitalRead(PIN_NFAULT) == LOW && duty > 0) { allOff(); Serial.println(F("nFAULT low: all off")); }
  command.run();
}
