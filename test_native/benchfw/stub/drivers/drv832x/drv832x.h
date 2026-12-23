// DRV8323RS stub for the native firmware build (Phoque2): the SPI settings are accepted, no fault ever (nFAULT high,
// simfw.cpp), CSA gain 40 as configured. The gate drive itself is the power stage model (plant).
#pragma once
#include "SPI.h"
enum DRV832x_CSAGain { CSAGain_5 = 0, CSAGain_10 = 1, CSAGain_20 = 2, CSAGain_40 = 3 };
enum DRV832x_IDRIVEP { IDRIVEP_1000mA = 0 };
enum DRV832x_IDRIVEN { IDRIVEN_2000mA = 0 };
enum DRV832x_TDRIVE { TDRIVE_4000ns = 0 };
struct DRV832xStatus {
  bool isFault() const { return false; } bool isOverCurrent() const { return false; } bool isGateDriveFault() const { return false; }
  bool isUndervoltageLockout() const { return false; } bool isOverTemperature() const { return false; }
  bool isChargePumpUndervoltage() const { return false; }
};
class DRV832xDriver {
 public:
  DRV832xDriver(int, int, long = 0) {}
  void init(SPIClass*) {}
  void clearFault() {}
  void setCurrentSenseGain(DRV832x_CSAGain g) { gain = g; }
  DRV832x_CSAGain getCurrentSenseGain() { return gain; }
  void setHighSideChargeCurrent(DRV832x_IDRIVEP) {} void setHighSideDischargeCurrent(DRV832x_IDRIVEN) {}
  void setLowSideChargeCurrent(DRV832x_IDRIVEP) {} void setLowSideDischargeCurrent(DRV832x_IDRIVEN) {}
  void setDriveTime(DRV832x_TDRIVE) {}
  void calibrate_current_sense() {}
  DRV832xStatus getStatus() { return DRV832xStatus(); }
 private:
  DRV832x_CSAGain gain = CSAGain_40;
};
