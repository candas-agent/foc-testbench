// GD32F103 at 108 MHz on the STM32 core (genericSTM32F103RC), only with -D BENCH_GD32F103_108M.
// Candas1/simplefoc-work#63.
//
// Replaces the WEAK SystemClock_Config() of the variant (generic_clock.c: HSI/2 x 16 = 64 MHz).
// The board has no crystal (#21): 108 MHz = HSI/2 x 27. The GD32F103 has a 5th PLL multiplier bit (bit 27 of
// RCC_CFGR, PLLMF[4]) that the STM32 HAL does not know:
// - x27 is written as bit 27 + RCC_PLL_MUL12 (bits 21:18 = 1010, GD32 PLLMF = 0b11010).
// - The HAL reads only the 4 low bits: HAL_RCC_ClockConfig() sets SystemCoreClock to 48 MHz (x12).
//   SystemCoreClock is then set by hand and the SysTick restarted. Everything else (micros(), UART baud rate,
//   SimpleFOC timer clock -> PWM frequency and dead time) is computed from SystemCoreClock.
//   Nothing may call SystemCoreClockUpdate() or HAL_RCC_GetSysClockFreq() afterwards (the core and SimpleFOC
//   do not, checked in #63).
// - ADC clock: PCLK2 / 8 = 13.5 MHz (limit 14 MHz on STM32F103, not verified on GD32F103). The generic variant
//   never sets it (reset value: / 2).
// On an STM32F103 bit 27 is reserved and assumed to read back 0 (not verified): the 64 MHz config is kept.
#if defined(BENCH_GD32F103_108M)

#include "stm32_def.h"

#if defined(USBCON)
#error "BENCH_GD32F103_108M: no 48 MHz USB clock at 108 MHz (the variant uses HSI/2 x 12 with USB)"
#endif

#define GD32_RCC_CFGR_PLLMF4 (1UL << 27)

void SystemClock_Config(void) {
  RCC_OscInitTypeDef osc = {};
  RCC_ClkInitTypeDef clk = {};
  RCC_PeriphCLKInitTypeDef periph = {};

  // the PLL is off after reset: its multiplier can be changed now
  RCC->CFGR |= GD32_RCC_CFGR_PLLMF4;
  int gd32 = (RCC->CFGR & GD32_RCC_CFGR_PLLMF4) != 0;

  osc.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  osc.HSIState = RCC_HSI_ON;
  osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  osc.PLL.PLLState = RCC_PLL_ON;
  osc.PLL.PLLSource = RCC_PLLSOURCE_HSI_DIV2;
  // the HAL only writes bits 21:18 (and PLLSRC): bit 27 stays set
  osc.PLL.PLLMUL = gd32 ? RCC_PLL_MUL12 : RCC_PLL_MUL16;  // GD32: x27 = 108 MHz, else x16 = 64 MHz (variant)
  if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
    Error_Handler();
  }

  clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
  clk.APB1CLKDivider = RCC_HCLK_DIV2;  // APB1 max 54 MHz on GD32F103 (36 MHz on STM32F103)
  clk.APB2CLKDivider = RCC_HCLK_DIV1;
  if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2) != HAL_OK) {
    Error_Handler();
  }

  periph.PeriphClockSelection = RCC_PERIPHCLK_ADC;
  periph.AdcClockSelection = RCC_ADCPCLK2_DIV8;
  if (HAL_RCCEx_PeriphCLKConfig(&periph) != HAL_OK) {
    Error_Handler();
  }

  if (gd32) {
    // HAL_RCC_ClockConfig() computed 48 MHz from the 4 bits it knows
    SystemCoreClock = 108000000;
    HAL_InitTick(uwTickPrio);
  }
}

#endif
