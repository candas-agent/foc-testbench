#pragma once
#include <stdio.h>
#include <stddef.h>
#include <alloca.h>
#define _STM32_DEF_ 1
#define STM32F1xx_HAL_TIM_H 1
typedef int PinName;
#define NC (-1)
#define ALTX_MASK 0x700
#define ALT1 0x100
#define ALT2 0x200
#define ALT3 0x300
typedef struct { PinName pin; void* peripheral; int function; } PinMap;
#define STM_PIN_CHANNEL(X) (((X) >> 15) & 0x1F)
#define STM_PIN_INVERTED(X) (((X) >> 20) & 0x01)
#define F(ch,inv) (((ch)<<15)|((inv)<<20))
extern const PinMap* PinMap_TIM_ptr;
#define PinMap_TIM PinMap_TIM_ptr
static inline PinName digitalPinToPinName(int p){return p;}
static inline bool stm32_isChannelUsed(PinMap*){return false;}
#define SIMPLEFOC_DEBUG(...) 
int stm32_findBestTimerCombination(int numPins, int pins[], PinMap* pinTimers[]);
