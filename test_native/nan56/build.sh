#!/bin/sh
# simplefoc-work #56 host test. ./build.sh <Arduino-FOC checkout> <Arduino-FOC-drivers checkout> [out name]
set -e
S=${1:?Arduino-FOC checkout}/src
D=${2:?Arduino-FOC-drivers checkout}/src
OUT=${3:-nan_test}
EXTRA=${4:-}  # atan2_fix.cpp: build with the proposed _atan2
cd "$(dirname "$0")"
g++ -O2 -std=c++17 -ffp-contract=off -Wno-unused-result -DPI=3.1415926535897932384626433832795 -I ../benchsim/stub -I ../benchfw/stub -I $S -I $D -o $OUT nan_test.cpp $EXTRA \
  $S/BLDCMotor.cpp $S/common/base_classes/FOCMotor.cpp $S/common/base_classes/CurrentSense.cpp $S/common/base_classes/Sensor.cpp \
  $S/common/foc_utils.cpp $S/common/lowpass_filter.cpp $S/common/pid.cpp $S/common/time_utils.cpp \
  $S/communication/SimpleFOCDebug.cpp \
  $D/encoders/linearhall/LinearHall.cpp $D/encoders/MXLEMMING_observer/MXLEMMINGObserverSensor.cpp
echo "built $(pwd)/$OUT"
