#!/bin/sh
# Build the virtual bench against a SimpleFOC source tree (the library fork measured on the bench).
#   ./build.sh <path to Arduino-FOC checkout>   ->  ./benchsim
set -e
LIB=${1:?path to the Arduino-FOC checkout}
cd "$(dirname "$0")"
S=$LIB/src
g++ -O2 -std=c++17 -ffp-contract=off -Wno-unused-result -I stub -I "$S" -o benchsim \
  benchsim.cpp plant.cpp \
  "$S/BLDCMotor.cpp" "$S/common/base_classes/FOCMotor.cpp" "$S/common/base_classes/CurrentSense.cpp" \
  "$S/common/base_classes/Sensor.cpp" "$S/common/foc_utils.cpp" "$S/common/lowpass_filter.cpp" \
  "$S/common/pid.cpp" "$S/common/time_utils.cpp" "$S/communication/SimpleFOCDebug.cpp"
echo "built $(pwd)/benchsim"
