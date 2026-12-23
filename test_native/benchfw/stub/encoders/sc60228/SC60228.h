// SC60228 stub for the native firmware build (Phoque2): the angle comes from the motor model (simfw.cpp
// sim_sc60228_raw: 12 bit, mounted as on the bench so that the stored zero 3.7368 CCW of board_phoque2.h is right).
#pragma once
#include "SPI.h"
#define SC60228_CPR 4096
static SPISettings SC60228SPISettings(8000000, MSBFIRST, SPI_MODE1);
struct SC60228Angle { uint16_t angle; bool err; };
int sim_sc60228_raw();
class SC60228 {
 public:
  SC60228(SPISettings = SC60228SPISettings, int = -1) {}
  void init(SPIClass* = nullptr) {}
  SC60228Angle readRawAngle() { SC60228Angle a; a.angle = (uint16_t)sim_sc60228_raw(); a.err = false; return a; }
};
