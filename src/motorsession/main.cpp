// The bench session of Candas1/simplefoc-work#139 (session.h, tools/motor_session.py). MOVES THE MOTOR after "GO".
// One board per env: esc1_motorsession, phoque2_motorsession.
#include <Arduino.h>
#include <SimpleFOC.h>
#ifdef BOARD_PHOQUE2
#include "phoque2.h"
#else
#include "esc1.h"
#endif
#include "session.h"

void setup() {
  Serial.begin(115200);
  SimpleFOCDebug::enable(&Serial);
  prepareBoard();
  driver.voltage_power_supply = 12;
  driver.pwm_frequency = 25000;
  driver.dead_zone = .02f;  // 0.8 us, as the bench firmware
  const bool ready = driver.init();
  motor.linkDriver(&driver);
  current_sense.linkDriver(&driver);
  if (!ready || !current_sense.init()) {
    Serial.println("FAILED init");
    while (true) {}
  }
  prepareReadings();
  motor.linkCurrentSense(&current_sense);
  sessionSetup();
}

void loop() { sessionLoop(); }
