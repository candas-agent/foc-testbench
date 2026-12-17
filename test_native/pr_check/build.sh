#!/bin/sh
# ./build.sh <Arduino-FOC checkout> <tag>: builds out/<tag>_x86, out/<tag>_armhf (FPU), out/<tag>_armsf (soft float).
# ARM builds need g++-arm-linux-gnueabihf, g++-arm-linux-gnueabi and qemu-user (run with run.sh).
set -e
S=${1:?Arduino-FOC checkout}/src
TAG=${2:?tag}
cd "$(dirname "$0")"; mkdir -p out
SRC="sincos_openloop.cpp $S/BLDCMotor.cpp $S/common/base_classes/FOCMotor.cpp $S/common/base_classes/Sensor.cpp \
  $S/common/base_classes/CurrentSense.cpp $S/common/foc_utils.cpp $S/common/lowpass_filter.cpp $S/common/pid.cpp \
  $S/common/time_utils.cpp $S/communication/SimpleFOCDebug.cpp"
FL="-O2 -std=c++17 -ffp-contract=off -Wno-unused-result -DPI=3.1415926535897932384626433832795 -I ../benchsim/stub -I ../benchfw/stub -I $S"
g++ $FL -o out/${TAG}_x86 $SRC
arm-linux-gnueabihf-g++ $FL -static -mcpu=cortex-a7 -mfpu=vfpv4 -mfloat-abi=hard -o out/${TAG}_armhf $SRC
arm-linux-gnueabi-g++ $FL -static -mfloat-abi=soft -o out/${TAG}_armsf $SRC
echo "built out/${TAG}_{x86,armhf,armsf}"
