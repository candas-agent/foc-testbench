#!/bin/bash
# ./build.sh <Arduino-FOC checkout, dev> <Arduino-FOC-drivers checkout> [Arduino-FOC-sim checkout]  ->  ./predictive
set -e
S=$(cd "${1:?}" && pwd)/src; D=$(cd "${2:?}" && pwd)/src
cd "$(dirname "$0")"
M=${3:-../../ext/arduino-foc-sim}/sim/model
g++ -O2 -std=c++17 -ffp-contract=off -Wno-unused-result -I ../benchsim/stub -I "$M" -I "$S" -I "$D" -o predictive predictive.cpp "$M/plant.cpp" \
  "$S/BLDCMotor.cpp" "$S"/common/base_classes/{FOCMotor,CurrentSense,Sensor}.cpp "$S"/common/{foc_utils,lowpass_filter,pid,time_utils}.cpp \
  "$S/communication/SimpleFOCDebug.cpp" "$S/sensors/HallSensor.cpp" "$D/encoders/smoothing/SmoothingSensor.cpp"
