// STM32F103 at 64 MHz with the ADC clock inside its limit (Candas1/simplefoc-work#64).
//
// The generic F103RC variant of the STM32 core (generic_clock.c, WEAK SystemClock_Config) never sets the ADC
// prescaler: it stays at its reset value, PCLK2 / 2 = 32 MHz, above the 14 MHz maximum of the STM32F103 datasheet.
// Neither the core (analog.cpp leaves it to the variant on F1) nor SimpleFOC (stm32f1_hal.cpp) sets it.
// This copy of the variant clock (non-USB branch: HSI/2 x 16 = 64 MHz, APB1 / 2, APB2 / 1, 2 flash wait states)
// adds the ADC clock: PCLK2 / 6 = 10.7 MHz, as the Nucleo-F103RB variant and EFeru (#58) do.
//
// Not with -D BENCH_GD32F103_108M (clock_gd32f103.c has its own SystemClock_Config, ADC / 8).
// -D BENCH_F103_ADC_RESET keeps the variant clock (ADC at 32 MHz) to compare with older measurements.
// The bench command XN changes the ADC clock at run time (motor disabled).
#if defined(STM32F1xx) && !defined(BENCH_GD32F103_108M) && !defined(BENCH_F103_ADC_RESET)

#include "stm32_def.h"

#if defined(USBCON)
#error "clock_f103_adc.c: USB builds use another variant clock (HSI/2 x 12): add -D BENCH_F103_ADC_RESET"
#endif

void SystemClock_Config(void) {
  RCC_OscInitTypeDef osc = {};
  RCC_ClkInitTypeDef clk = {};
  RCC_PeriphCLKInitTypeDef periph = {};

  osc.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  osc.HSIState = RCC_HSI_ON;
  osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  osc.PLL.PLLState = RCC_PLL_ON;
  osc.PLL.PLLSource = RCC_PLLSOURCE_HSI_DIV2;
  osc.PLL.PLLMUL = RCC_PLL_MUL16;  // 64 MHz, as the variant
  if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
    Error_Handler();
  }

  clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
  clk.APB1CLKDivider = RCC_HCLK_DIV2;
  clk.APB2CLKDivider = RCC_HCLK_DIV1;
  if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2) != HAL_OK) {
    Error_Handler();
  }

  // the line the variant does not have
  periph.PeriphClockSelection = RCC_PERIPHCLK_ADC;
  periph.AdcClockSelection = RCC_ADCPCLK2_DIV6;  // 64 / 6 = 10.7 MHz (max 14 MHz)
  if (HAL_RCCEx_PeriphCLKConfig(&periph) != HAL_OK) {
    Error_Handler();
  }
}

#endif
