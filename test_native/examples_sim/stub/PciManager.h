// PciManager (software pin-change interrupts of the Arduino Uno): listeners become plain pin interrupts here
#pragma once
#include <Arduino.h>
class PciListener {
 public:
  virtual ~PciListener() {}
  int pciPin = -1;
  virtual void pciHandleChange(byte) = 0;
};
class PciManagerClass {
 public:
  void registerListener(PciListener* l);
};
extern PciManagerClass PciManager;
