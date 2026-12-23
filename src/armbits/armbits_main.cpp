// armbits.h on a board: the CRCs are printed on Serial every 2 s and kept in armbits_result (read by SWD when there is no
// serial port). No driver, no pin, no timer: the motor cannot move. Envs armbits_*.
#include <Arduino.h>
#include "armbits.h"

struct Line { char name[20]; uint32_t crc, n; };
struct { uint32_t magic, count; Line line[24]; } volatile armbits_result;  // magic is written last

void setup() {
  Serial.begin(115200);
  uint32_t i = 0;
  armbits([&](const char* name, const Crc& c) {
    if (i >= 24) return;
    volatile Line& l = armbits_result.line[i++];
    for (int k = 0; k < 19 && name[k]; k++) l.name[k] = name[k];
    l.crc = c.c;
    l.n = c.n;
  });
  armbits_result.count = i;
  armbits_result.magic = 0xB175u;
}

void loop() {
  Serial.println("--- armbits " ARMBITS_ENV);
  for (uint32_t i = 0; i < armbits_result.count; i++) {
    volatile Line& l = armbits_result.line[i];
    char text[64];
    snprintf(text, sizeof text, "ARMBITS %s %08lx %lu", (const char*)l.name, (unsigned long)l.crc, (unsigned long)l.n);
    Serial.println(text);
  }
  delay(2000);
}
