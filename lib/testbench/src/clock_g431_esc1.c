// B-G431B-ESC1 at 170 MHz with 4 flash wait states instead of the 8 of the core variant (Candas1/simplefoc-work#134).
//
// The STM32 core variant (variant_B_G431B_ESC1.cpp, WEAK SystemClock_Config) passes FLASH_LATENCY_8 to
// HAL_RCC_ClockConfig(). RM0440 (table "Number of wait states according to CPU clock (HCLK) frequency") asks for
// 4 wait states up to 170 MHz in range 1 boost mode, which the variant selects: 0 WS <= 34 MHz, 1 <= 68, 2 <= 102,
// 3 <= 136, 4 <= 170. The 8 comes from the first revisions of the manual; ST lowered it to 4 for all STM32G4 after a
// new characterisation of the flash (RM0440 rev 3, ST community "STM32G474 flash wait states at 170 MHz CPU clock").
// The Phoque2 variant of the same MCU already uses FLASH_LATENCY_4.
// Measured on this board (docs/test-log.md, 2026-12-26, nettime): loopFOC of dev 28.1 us with the core setting,
// 17.7 us with 4 wait states and the prefetch.
//
// This is a copy of the variant clock (non-USB branch: HSI / 4 x 85 / 2 = 170 MHz, boost mode) with that one value
// changed. The prefetch stays off and the two caches on, as the core leaves them.
// -D BENCH_ESC1_FLASH_8WS keeps the variant clock, to compare with older measurements.
// Faster code shortens every delay made of instructions (e.g. the chip select high time of an SPI sensor,
// community.simplefoc.com/t/4244); delayMicroseconds() counts CPU cycles and does not change.
#if defined(ARDUINO_B_G431B_ESC1) && !defined(BENCH_ESC1_FLASH_8WS)

#include "stm32_def.h"

#if defined(USBCON)
#error "clock_g431_esc1.c: USB builds need the USB clock of the variant: add -D BENCH_ESC1_FLASH_8WS"
#endif

void SystemClock_Config(void) {
  RCC_OscInitTypeDef osc = {};
  RCC_ClkInitTypeDef clk = {};

  HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1_BOOST);

  osc.OscillatorType = RCC_OSCILLATORTYPE_HSI | RCC_OSCILLATORTYPE_HSI48;
  osc.HSIState = RCC_HSI_ON;
  osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  osc.HSI48State = RCC_HSI48_ON;
  osc.PLL.PLLState = RCC_PLL_ON;
  osc.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  osc.PLL.PLLM = RCC_PLLM_DIV4;
  osc.PLL.PLLN = 85;
  osc.PLL.PLLP = RCC_PLLP_DIV2;
  osc.PLL.PLLQ = RCC_PLLQ_DIV2;
  osc.PLL.PLLR = RCC_PLLR_DIV2;
  if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
    Error_Handler();
  }

  clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
  clk.APB1CLKDivider = RCC_HCLK_DIV1;
  clk.APB2CLKDivider = RCC_HCLK_DIV1;
  // the value the variant has at 8
  if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_4) != HAL_OK) {
    Error_Handler();
  }
}

#endif
