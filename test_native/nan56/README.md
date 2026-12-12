# #56: `_atan2(0, 0)` returns NaN (host reproduction)

Real SimpleFOC sources (BLDCMotor loop, Sensor, filters, PID) with the drivers' LinearHall and
MXLEMMINGObserverSensor, a dummy driver and current sense, 1 kHz loop, time stepped by the test.

    ./build.sh <Arduino-FOC> <Arduino-FOC-drivers>                            # -> nan_test (library as is)
    ./build.sh <Arduino-FOC> <Arduino-FOC-drivers> nan_test_fix atan2_fix.cpp # proposed _atan2 (strong definition)

- `atan2_fix.cpp`: `_atan2` returns 0 for (0, 0), otherwise the library code.
- `linearhall_init_guard.patch` (Arduino-FOC-drivers): `LinearHall::init(motor)` gives up when a signal did not
  change (else amplitude_ratio = 0/0 = NaN). Apply it to a copy of the drivers, build with that copy.
Results: docs/test-log.md (2026-12-12).
