#!/bin/sh
# Build the virtual bench against the SimpleFOC sources measured on the bench.
#   ./build.sh <Arduino-FOC checkout> <Arduino-FOC-drivers checkout>  ->  ./benchsim
# (GD32 env: candas-agent/Arduino-FOC test/gd32-deadtime, candas-agent/Arduino-FOC-drivers fix/mxlemming-checks)
set -e
LIB=${1:?path to the Arduino-FOC checkout}
DRV=${2:?path to the Arduino-FOC-drivers checkout (SmoothingSensor)}
cd "$(dirname "$0")"
S=$LIB/src
D=$DRV/src
M=../../ext/arduino-foc-sim/sim/model  # motor and power stage model: Arduino-FOC-sim submodule (git submodule update --init)
g++ -O2 -std=c++17 -ffp-contract=off -Wno-unused-result -I stub -I $M -I "$S" -I "$D" -o benchsim \
  benchsim.cpp $M/plant.cpp \
  "$S/BLDCMotor.cpp" "$S/common/base_classes/FOCMotor.cpp" "$S/common/base_classes/CurrentSense.cpp" \
  "$S/common/base_classes/Sensor.cpp" "$S/common/foc_utils.cpp" "$S/common/lowpass_filter.cpp" \
  "$S/common/pid.cpp" "$S/common/time_utils.cpp" "$S/communication/SimpleFOCDebug.cpp" \
  "$S/sensors/HallSensor.cpp" "$D/encoders/smoothing/SmoothingSensor.cpp"
echo "built $(pwd)/benchsim"
