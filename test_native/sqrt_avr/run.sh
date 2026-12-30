#!/bin/bash
# Cycles of _sqrtApprox / _invSqrtApprox of a SimpleFOC copy on an ATmega328P (Arduino Uno), simulated by simavr (cycle accurate).
#   apt install gcc-avr avr-libc simavr ; bash test_native/sqrt_avr/run.sh ../Arduino-FOC
set -e
lib=$(realpath "$1"); cd "$(dirname "$0")"; out=$(mktemp -d)
{ printf '#include <stdint.h>\n#include <math.h>\nfloat _invSqrtApprox(float);\nfloat _sqrtApprox(float);\n'
  sed -n '\#^// Square root: instruction#,$p' "$lib/src/common/foc_utils.cpp"; } > "$out/lib.cpp"
avr-g++ -mmcu=atmega328p -DF_CPU=16000000UL -Os -Wall "$out/lib.cpp" main.cpp variants.cpp -o "$out/a.elf" -lm
timeout 60 simavr -m atmega328p -f 16000000 "$out/a.elf" 2>&1 | grep -E 'mean|err|special'
