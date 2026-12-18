// I2C for the magnetic sensors (not modelled yet: reads return 0)
#pragma once
#include <Arduino.h>
class TwoWire : public Stream {
 public:
  void begin() {}
  void setClock(uint32_t) {}
  void beginTransmission(uint8_t) {}
  uint8_t endTransmission(bool = true) { return 0; }
  uint8_t requestFrom(uint8_t, uint8_t, bool = true) { return 0; }
  int available() override { return 0; }
  int read() override { return 0; }
};
extern TwoWire Wire;
