/**
 * All-integer FOC firmware (src/intfoc) on the gen 1 hoverboard mainboard (STM32F103RC / GD32F103RC, right motor).
 * EXPERIMENTAL. This file is the board: registers of TIM1 (6 PWM outputs with dead time), ADC1 + ADC2 (the two phase
 * currents, sampled together while the low side MOSFETs conduct), ADC3 (bus voltage), the hall pins and the power latch.
 * No float, no SimpleFOC, no HAL driver: the Arduino core only starts the MCU (64 MHz from the internal oscillator).
 *
 * Timing of one PWM period (16 kHz, center aligned, the counter goes 0 -> 2000 -> 0):
 *   - the low sides conduct around the top of the counter; TIM1 channel 4 starts both ADCs a little before the top;
 *   - the end of the conversion calls ADC1_2_IRQHandler: currents, halls, fastStep(), new compare values;
 *   - the compare values are taken by the timer at the next top (preload, one update per period).
 *
 * Safety: starts with the outputs off (the six channels disabled: every MOSFET off, as the bench firmware at rest). The motor only runs after
 * an enable command, while the PC renews its heartbeat (HEARTBEAT_MS) and for at most `run_ms`; over-current, hall
 * and offset faults of the controller switch the outputs off. Commands and state: the globals `ifoc_cmd` and
 * `ifoc_state`, written and read over SWD (tools/intfoc_board.py). Pins and polarities: include/board_stm32f103_split.h
 * and the registers SimpleFOC sets on this board (tools/f103_regs.py compares them).
 */
#include <Arduino.h>
#include "../intfoc/intfoc.h"
using namespace ifoc;

// What starts the ADCs. Default: TIM1 channel 4, a little before the top of the counter (sampling centred on the top).
// IFOC_TRIGGER_UPDATE: the timer update itself, at the top, as SimpleFOC does on this board.
#ifdef IFOC_TRIGGER_UPDATE
#define IFOC_JEXTSEL 0u                      // TIM1 TRGO
#define IFOC_CR2_TRIGGER TIM_CR2_MMS_1       // TRGO = update
#else
#define IFOC_JEXTSEL 1u                      // TIM1 CC4
#define IFOC_CR2_TRIGGER 0u
#endif

// ---------------------------------------------------------------- board constants
static const uint32_t PWM_PERIOD = 2000;     // [timer ticks] 64 MHz / (2 x 2000) = 16 kHz
static const uint32_t DEAD_TICKS = 40;       // 0.625 us at 64 MHz (1 % of the period, as the bench firmware)
static const uint32_t ADC_LEAD_TICKS = 24;   // the ADCs start this long before the top of the counter (0.375 us)
static const uint32_t HEARTBEAT_MS = 500;
// bus voltage: PC2 through 30k / 1k after the supply switch (board 6427: true = 31.37 x pin + 0.76 V)
static const int32_t VBUS_MV_PER_CODE_X1000 = 25273;  // 3300 / 4096 x 31.37 x 1000
static const int32_t VBUS_OFFSET_MV = 760;

#define STATE_MAGIC 0x1F0CB0A2u
struct State {                 // read by the PC; layout mirrored in tools/intfoc_board.py
  uint32_t magic;
  uint32_t periods;            // fast steps done
  uint32_t isr_cycles_last, isr_cycles_max, isr_cycles_sum, isr_cycles_n;   // CPU cycles of the interrupt
  uint32_t update_dir;         // direction of the counter at the timer update: 1 = just after the top (expected)
  uint32_t isr_count_at;       // timer count when the interrupt starts (counting down from 2000)
  uint32_t enabled, ready, fault, mode;
  int32_t adc_a, adc_b, hall_code;
  int32_t offset_a_x8, offset_b_x8;
  int32_t iq_mA, id_mA, uq_mV, ud_mV, speed_mrad_s;
  int32_t vbus_mV;
  uint32_t compare[3];
  uint32_t bad_hall_codes, skipped_hall_edges;
  uint32_t stop_reason;        // 0 none, 1 command, 2 heartbeat lost, 3 run time over, 4 fault
  uint32_t cmd_seq_done;
  uint32_t settings_ok;
};
struct Command {               // written by the PC, then seq incremented
  uint32_t seq;
  uint32_t enable;             // 1: enable (zero of the currents first: motor at rest), 0: disable
  uint32_t mode;               // ifoc::Mode
  int32_t target;              // [mV], [mA] or [mrad/s] by mode
  uint32_t heartbeat;          // must change at least every HEARTBEAT_MS while enabled
  uint32_t run_ms;             // outputs off after this time, whatever happens (0: 10 s)
  uint32_t clear_fault;
};
volatile State ifoc_state;
volatile Command ifoc_cmd;
Settings ifoc_settings;        // can be changed over SWD while disabled; taken at the next enable

static Controller ctl;
static volatile bool outputs_on = false;

static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }
static void cycleCounterOn() {  // a debug probe that disconnects switches it off: called again now and then
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);
  *(volatile uint32_t*)0xE0001000 |= 1u;
}

// ---------------------------------------------------------------- outputs
// The outputs are switched by the channel enable bits, with MOE always 1, exactly as the bench firmware (SimpleFOC)
// leaves this board when its motor is disabled: channels off = high side pins low, low side pins high = every MOSFET
// off (read on the board, tools/f103_regs.py). MOE cannot be used for it: with MOE = 0 the timer does not start the
// ADCs any more (seen on the GD32F103: no conversion at all).
// high sides (CHx) active high, low sides (CHxN) active LOW; channel 4 has no pin, it starts the ADCs
static const uint32_t CCER_OFF = TIM_CCER_CC1NP | TIM_CCER_CC2NP | TIM_CCER_CC3NP | TIM_CCER_CC4E;
static const uint32_t CCER_ON = CCER_OFF | TIM_CCER_CC1E | TIM_CCER_CC1NE | TIM_CCER_CC2E | TIM_CCER_CC2NE |
                                TIM_CCER_CC3E | TIM_CCER_CC3NE;
static inline void outputsOff() {
  TIM1->CCER = CCER_OFF;
  outputs_on = false;
}
static inline void outputsOn() {
  TIM1->CCR1 = TIM1->CCR2 = TIM1->CCR3 = PWM_PERIOD / 2;
  TIM1->CCER = CCER_ON;
  outputs_on = true;
}

// ---------------------------------------------------------------- the control interrupt
extern "C" void ADC1_2_IRQHandler(void) {
  const uint32_t t0 = cycles();
  ifoc_state.isr_count_at = TIM1->CNT | ((TIM1->CR1 & TIM_CR1_DIR) ? 0 : 0x10000u);  // + 65536 if counting up
  ADC1->SR = ~ADC_SR_JEOC;                              // the flags are cleared by writing 0
  const int32_t adc_a = (int32_t)ADC1->JDR1;            // PC5, phase A
  const int32_t adc_b = (int32_t)ADC2->JDR1;            // PC4, phase B
  const int hall_code = (int)((GPIOC->IDR >> 10) & 7);  // PC10 = bit 0 (A), PC11 = bit 1 (B), PC12 = bit 2 (C)
  int32_t compare[3];
  const bool on = ctl.fastStep(adc_a, adc_b, hall_code, compare);
  if (on) {
    TIM1->CCR3 = (uint32_t)compare[0];                  // phase A: PA10 / PB15
    TIM1->CCR2 = (uint32_t)compare[1];                  // phase B: PA9 / PB14
    TIM1->CCR1 = (uint32_t)compare[2];                  // phase C: PA8 / PB13
  } else if (outputs_on) {
    outputsOff();                                       // fault inside the controller
  }
  ifoc_state.adc_a = adc_a;
  ifoc_state.adc_b = adc_b;
  ifoc_state.hall_code = hall_code;
  ifoc_state.compare[0] = (uint32_t)compare[0];
  ifoc_state.compare[1] = (uint32_t)compare[1];
  ifoc_state.compare[2] = (uint32_t)compare[2];
  ifoc_state.periods++;
  const uint32_t t = cycles() - t0;
  ifoc_state.isr_cycles_last = t;
  if (t > ifoc_state.isr_cycles_max) ifoc_state.isr_cycles_max = t;
  ifoc_state.isr_cycles_sum += t;
  ifoc_state.isr_cycles_n++;
}

// ---------------------------------------------------------------- set-up of the registers
// CRL / CRH hold 4 bits per pin: 0x4 floating input, 0x8 input with pull (ODR picks up or down), 0x0 analog,
// 0x2 output push-pull 2 MHz, 0x9 alternate function push-pull 10 MHz (the gate pins, as the bench firmware)
static void pinConfig(GPIO_TypeDef* port, int pin, uint32_t bits) {
  volatile uint32_t* reg = pin < 8 ? &port->CRL : &port->CRH;
  const int shift = (pin & 7) * 4;
  *reg = (*reg & ~(0xFu << shift)) | (bits << shift);
}

static void adcStart(ADC_TypeDef* adc) {  // power on, then the self calibration of the F1 ADC
  adc->CR2 |= ADC_CR2_ADON;
  delay(2);
  adc->CR2 |= ADC_CR2_RSTCAL;
  while (adc->CR2 & ADC_CR2_RSTCAL) {}
  adc->CR2 |= ADC_CR2_CAL;
  while (adc->CR2 & ADC_CR2_CAL) {}
}

static void boardInit() {
  RCC->APB2ENR |= RCC_APB2ENR_AFIOEN | RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPBEN | RCC_APB2ENR_IOPCEN |
                  RCC_APB2ENR_TIM1EN | RCC_APB2ENR_ADC1EN | RCC_APB2ENR_ADC2EN | RCC_APB2ENR_ADC3EN;
  // ADC clock 64 MHz / 6 = 10.7 MHz (the limit is 14 MHz; the variant leaves 32 MHz, docs/pitfalls.md)
  RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_ADCPRE) | RCC_CFGR_ADCPRE_DIV6;

  // power latch: the board holds its own supply
  GPIOA->BSRR = 1u << 5;
  pinConfig(GPIOA, 5, 0x2);

  // TIM1 first, outputs disabled, so that the pins get their idle levels the moment they become timer outputs
  TIM1->CR1 = 0;
  TIM1->PSC = 0;
  TIM1->ARR = PWM_PERIOD;
  TIM1->RCR = 1;                                         // one update per period (written before the start: at the top)
  TIM1->CR1 = TIM_CR1_CMS_0 | TIM_CR1_ARPE;              // center aligned
  // channels 1-3: PWM mode 1 (high side on while the counter is below the compare value), compare values preloaded
  TIM1->CCMR1 = (6u << TIM_CCMR1_OC1M_Pos) | TIM_CCMR1_OC1PE | (6u << TIM_CCMR1_OC2M_Pos) | TIM_CCMR1_OC2PE;
  // channel 4: PWM mode 2, its rising edge a little before the top starts the ADCs; no pin
  TIM1->CCMR2 = (6u << TIM_CCMR2_OC3M_Pos) | TIM_CCMR2_OC3PE | (7u << TIM_CCMR2_OC4M_Pos) | TIM_CCMR2_OC4PE;
  TIM1->CCR1 = TIM1->CCR2 = TIM1->CCR3 = PWM_PERIOD / 2;
  TIM1->CCR4 = PWM_PERIOD - ADC_LEAD_TICKS;
  TIM1->CCER = CCER_OFF;
  // idle levels, used if MOE ever falls: high sides 0, low sides 1 = every MOSFET off
  TIM1->CR2 = TIM_CR2_OIS1N | TIM_CR2_OIS2N | TIM_CR2_OIS3N | IFOC_CR2_TRIGGER;
  // dead time; OSSR / OSSI: the timer drives the pins of a disabled channel to their off level
  TIM1->BDTR = DEAD_TICKS | TIM_BDTR_OSSI | TIM_BDTR_OSSR;
  TIM1->EGR = TIM_EGR_UG;                                // load the preloaded registers
  TIM1->SR = 0;
  TIM1->BDTR |= TIM_BDTR_MOE;                            // stays 1: the channels are off through CCER

  pinConfig(GPIOA, 8, 0x9); pinConfig(GPIOA, 9, 0x9); pinConfig(GPIOA, 10, 0x9);     // high sides C, B, A
  pinConfig(GPIOB, 13, 0x9); pinConfig(GPIOB, 14, 0x9); pinConfig(GPIOB, 15, 0x9);   // low sides C, B, A
  pinConfig(GPIOC, 4, 0x0); pinConfig(GPIOC, 5, 0x0); pinConfig(GPIOC, 2, 0x0);      // currents B, A; bus voltage
  GPIOC->BSRR = 7u << 10;                                                            // halls: inputs with pull-up
  pinConfig(GPIOC, 10, 0x8); pinConfig(GPIOC, 11, 0x8); pinConfig(GPIOC, 12, 0x8);

  // ADC1 (master) + ADC2: one injected conversion each, at the same instant, started by TIM1 channel 4
  ADC1->CR1 = (5u << ADC_CR1_DUALMOD_Pos) | ADC_CR1_JEOCIE;          // injected simultaneous mode
  ADC2->CR1 = 0;
  ADC1->CR2 = (IFOC_JEXTSEL << ADC_CR2_JEXTSEL_Pos) | ADC_CR2_JEXTTRIG;
  ADC2->CR2 = (7u << ADC_CR2_JEXTSEL_Pos) | ADC_CR2_JEXTTRIG;        // slave: software selection, started by ADC1
  ADC1->JSQR = 15u << ADC_JSQR_JSQ4_Pos;                             // PC5 = channel 15: phase A
  ADC2->JSQR = 14u << ADC_JSQR_JSQ4_Pos;                             // PC4 = channel 14: phase B
  ADC1->SMPR1 = 1u << ADC_SMPR1_SMP15_Pos;                           // 7.5 ADC cycles = 0.7 us
  ADC2->SMPR1 = 1u << ADC_SMPR1_SMP14_Pos;
  // ADC3: bus voltage on PC2 = channel 12, one regular conversion on request, long sampling (high impedance divider)
  ADC3->CR1 = 0;
  ADC3->CR2 = (7u << ADC_CR2_EXTSEL_Pos) | ADC_CR2_EXTTRIG;
  ADC3->SQR3 = 12;
  ADC3->SMPR1 = 7u << ADC_SMPR1_SMP12_Pos;
  adcStart(ADC1); adcStart(ADC2); adcStart(ADC3);

  NVIC_SetPriority(ADC1_2_IRQn, 0);
  NVIC_EnableIRQ(ADC1_2_IRQn);
  TIM1->CR1 |= TIM_CR1_CEN;
  // The compare values must be loaded at the top of the counter (one update per period, RCR = 1), where the low
  // sides conduct and the currents are sampled. Which side the update falls on depends on the start: look at the
  // counting direction right after an update (down = just after the top). If it is at the bottom, one update is
  // made with RCR = 0 (the next one comes half a period later, at the top), then RCR = 1 again.
  noInterrupts();
  auto waitUpdate = []() { TIM1->SR = ~TIM_SR_UIF; while (!(TIM1->SR & TIM_SR_UIF)) {} };
  for (int attempt = 0; attempt < 3; attempt++) {
    waitUpdate();
    if (TIM1->CR1 & TIM_CR1_DIR) break;
    TIM1->RCR = 0;   // taken at the next update (bottom)
    waitUpdate();    // bottom: the repetition counter is now 0, the next update is the top
    TIM1->RCR = 1;   // taken at that update: from then on, one update per period, at the top
    waitUpdate();
  }
  waitUpdate();
  ifoc_state.update_dir = (TIM1->CR1 & TIM_CR1_DIR) ? 1 : 0;
  interrupts();
}

// ---------------------------------------------------------------- main loop: commands, heartbeat, state
static void stop(uint32_t reason) {
  noInterrupts();
  ctl.disable();
  outputsOff();
  interrupts();
  ifoc_state.stop_reason = reason;
}

void setup() {
  ifoc_state.magic = 0;
  // gen 1 board, values of board 6427 until measured on the board in use: current gains (multimeter, 2026-12-13),
  // ideal hall table of the bench firmware (index = PC10 + 2 x PC11 + 4 x PC12)
  static const int16_t hall_deg[8] = {-1, 208, 328, 268, 88, 148, 28, -1};
  for (int c = 0; c < 8; c++) ifoc_settings.hall_lower[c] = hall_deg[c] < 0 ? HALL_UNUSED : hall_deg[c] * 65536 / 360;
  ifoc_settings.pwm_period = PWM_PERIOD;
  ifoc_settings.cur_ki_V_per_As = 120;
  ifoc_settings.speed_kp_mA_per_rad_s = 200;
  ifoc_settings.speed_ki_mA_per_rad = 300;
  ifoc_settings.current_limit_mA = 1500;   // bench limits (CLAUDE.md): never raised without asking
  ifoc_settings.trip_mA = 4000;
  ifoc_settings.voltage_limit_mV = 6000;
  ifoc_state.settings_ok = ctl.configure(ifoc_settings);
  cycleCounterOn();
  boardInit();
  ifoc_state.magic = STATE_MAGIC;
}

void loop() {
  static bool was_enabled = false;
  static uint32_t last_seq = 0, last_heartbeat = 0, heartbeat_ms = 0, start_ms = 0, run_ms = 0, last_slow_ms = 0;
  const uint32_t now = millis();

  if (ifoc_cmd.seq != last_seq) {
    last_seq = ifoc_cmd.seq;
    const Mode mode = ifoc_cmd.mode <= MODE_SPEED ? (Mode)ifoc_cmd.mode : MODE_CURRENT;
    if (ifoc_cmd.clear_fault && !ctl.enabled()) ctl.clearFault();
    if (!ifoc_cmd.enable) {
      if (ctl.enabled()) stop(1);
    } else {
      if (!ctl.enabled()) {  // enable: settings taken now, zero of the currents measured at 50 % duty
        noInterrupts();
        ifoc_state.settings_ok = ctl.configure(ifoc_settings);
        if (ifoc_state.settings_ok && ctl.fault == FAULT_NONE) {
          ctl.setMode(mode);
          ctl.setVoltage_mV(0);
          ctl.setCurrent_mA(0);
          ctl.setSpeed_mrad_s(0);
          ctl.enable((int)((GPIOC->IDR >> 10) & 7));
          outputsOn();
        }
        interrupts();
        if (ctl.enabled()) {
          start_ms = heartbeat_ms = now;
          last_heartbeat = ifoc_cmd.heartbeat;
          run_ms = ifoc_cmd.run_ms ? ifoc_cmd.run_ms : 10000;
          ifoc_state.stop_reason = 0;
        }
      }
      if (ctl.enabled()) {
        noInterrupts();
        ctl.setMode(mode);
        if (mode == MODE_VOLTAGE) ctl.setVoltage_mV(ifoc_cmd.target);
        else if (mode == MODE_CURRENT) ctl.setCurrent_mA(ifoc_cmd.target);
        else ctl.setSpeed_mrad_s(ifoc_cmd.target);
        interrupts();
      }
    }
    ifoc_state.cmd_seq_done = last_seq;
  }

  if (ctl.enabled()) {
    if (ifoc_cmd.heartbeat != last_heartbeat) { last_heartbeat = ifoc_cmd.heartbeat; heartbeat_ms = now; }
    if (now - heartbeat_ms > HEARTBEAT_MS) stop(2);
    else if (now - start_ms > run_ms) stop(3);
  } else if (was_enabled && ifoc_state.stop_reason == 0) {
    stop(4);  // the controller stopped itself: fault
  }
  was_enabled = ctl.enabled();

  if (now - last_slow_ms >= 20) {  // state for the PC, bus voltage, 50 times per second
    last_slow_ms = now;
    cycleCounterOn();
    if (ADC3->SR & ADC_SR_EOC) ifoc_state.vbus_mV = (int32_t)(ADC3->DR * VBUS_MV_PER_CODE_X1000 / 1000) + VBUS_OFFSET_MV;
    ADC3->CR2 |= ADC_CR2_SWSTART;
    ifoc_state.enabled = ctl.enabled();
    ifoc_state.ready = ctl.ready();
    ifoc_state.fault = ctl.fault;
    ifoc_state.mode = ifoc_cmd.mode;
    ifoc_state.offset_a_x8 = ctl.offset_a_;
    ifoc_state.offset_b_x8 = ctl.offset_b_;
    ifoc_state.iq_mA = ctl.iq_mA();
    ifoc_state.id_mA = ctl.id_mA();
    ifoc_state.uq_mV = ctl.uq_mV();
    ifoc_state.ud_mV = ctl.ud_mV();
    ifoc_state.speed_mrad_s = ctl.speed_mrad_s();
    ifoc_state.bad_hall_codes = ctl.hall.bad_codes;
    ifoc_state.skipped_hall_edges = ctl.hall.skipped_edges;
  }
}
