// SPI.h for the native firmware build (Phoque2 board code, board_phoque2.cpp): the SPI devices of the board
// (DRV8323RS, SC60228) are replaced by stubs (drivers/drv832x, encoders/sc60228 in this folder), nothing is sent.
#pragma once
#include <stdint.h>
#define MSBFIRST 1
#define SPI_MODE1 1
struct SPISettings { SPISettings(uint32_t = 0, int = 0, int = 0) {} };
class SPIClass { public: SPIClass(int = 0, int = 0, int = 0) {} void begin() {} };
// STM32 core pin helpers used to give PB5 back to SPI1 (no effect here)
#define PB5_ALT1 (PB5 | 0x100)
#define PinMap_SPI_MOSI nullptr
inline int digitalPinToPinName(int p) { return p; }
inline void pinmap_pinout(int, const void*) {}
void analogReadResolution(int bits);  // simfw.cpp: resolution of the next analogRead calls
