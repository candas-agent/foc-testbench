#!/bin/sh
# simplefoc/Arduino-FOC#602 (stm32 findtimer) host check of the 6PWM timer search.
# ./run.sh <Arduino-FOC checkout> <ref> [<ref> ...]   e.g. ./run.sh ~/Arduino-FOC ae7b3ad pr602 fix602
# Each ref's stm32_searchtimers.cpp is built against stub.h (PinMap subsets of STM32 core 2.7.1 for F103RC and
# B-G431B-ESC1) and main.cpp prints, per pin set, the score and what _configure6PWM would do with it.
set -e
SRC=${1:?Arduino-FOC checkout}; shift
H=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d)
for r in "$@"; do
  mkdir -p "$W/$r"
  git -C "$SRC" show "$r:src/drivers/hardware_specific/stm32/stm32_searchtimers.cpp" > "$W/$r/stm32_searchtimers.cpp"
  echo "#include \"$H/stub.h\"" > "$W/$r/stm32_searchtimers.h"; : > "$W/$r/stm32_timerutils.h"
  g++ -std=c++17 -w -I"$H" -o "$W/t_$r" "$H/main.cpp" "$W/$r/stm32_searchtimers.cpp"
  echo "=== $r"; "$W/t_$r"
done
rm -rf "$W"
