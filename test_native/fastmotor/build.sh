#!/bin/sh
# PC tests of FastBLDCMotor (lib/testbench/src/fast_motor.h) against the library's BLDCMotor, on the simulated F103 board and hub
# motor (submodule ext/arduino-foc-sim). Usage: build.sh <Arduino-FOC with SIMPLEFOC_FOC_INTERRUPT> <Arduino-FOC-drivers>; ./fastmotor
set -e
cd "$(dirname "$0")"
L=$1/src; D=$2/src; M=../../ext/arduino-foc-sim/sim/model
g++ -O2 -std=c++17 -ffp-contract=off -w -fsanitize=undefined -fno-sanitize-recover=undefined -DFAST_CHECK -DSIMPLEFOC_FOC_INTERRUPT \
  -I . -I ../benchsim/stub -I $M -I "$L" -I "$D" -I ../../lib/testbench/src -o fastmotor fastmotor.cpp $M/plant.cpp \
  "$L"/BLDCMotor.cpp "$L"/common/*.cpp "$L"/common/base_classes/FOCMotor.cpp "$L"/common/base_classes/CurrentSense.cpp \
  "$L"/common/base_classes/Sensor.cpp "$L"/communication/*.cpp "$L"/sensors/HallSensor.cpp "$D"/encoders/smoothing/SmoothingSensor.cpp
