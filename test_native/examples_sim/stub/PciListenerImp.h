#pragma once
#include "PciManager.h"
class PciListenerImp : public PciListener {
 public:
  PciListenerImp(byte pin, void (*cb)(), bool = false) : cb0(cb) { pciPin = pin; }
  PciListenerImp(byte pin, void (*cb)(byte), bool = false) : cb1(cb) { pciPin = pin; }
  void pciHandleChange(byte k) override { if (cb0) cb0(); else if (cb1) cb1(k); }
  void (*cb0)() = nullptr;
  void (*cb1)(byte) = nullptr;
};
