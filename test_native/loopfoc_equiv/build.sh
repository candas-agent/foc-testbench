#!/bin/sh
# ./build.sh <Arduino-FOC checkout> <tag>: out/<tag>_x86 and out/<tag>_armsf (soft float as on a Cortex-M3, run with qemu-arm).
# Needs g++-arm-linux-gnueabi and qemu-user.
set -e
S=${1:?Arduino-FOC checkout}/src
TAG=${2:?tag}
cd "$(dirname "$0")"; mkdir -p out
SRC="loopfoc_equiv.cpp $S/BLDCMotor.cpp $S/StepperMotor.cpp $S/HybridStepperMotor.cpp $S/common/base_classes/FOCMotor.cpp \
  $S/common/base_classes/Sensor.cpp $S/common/base_classes/CurrentSense.cpp $S/common/foc_utils.cpp \
  $S/common/lowpass_filter.cpp $S/common/pid.cpp $S/common/time_utils.cpp $S/communication/SimpleFOCDebug.cpp"
FL="-O2 -std=c++17 -ffp-contract=off -DPI=3.1415926535897932384626433832795 -I ../benchsim/stub -I ../benchfw/stub -I $S"
g++ $FL -o out/${TAG}_x86 $SRC &
arm-linux-gnueabi-g++ $FL -static -mfloat-abi=soft -o out/${TAG}_armsf $SRC
wait
