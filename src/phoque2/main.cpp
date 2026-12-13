/**
 * Phoque2 - step 1: magnet / SC60228 check, the motor is NOT driven.
 *
 * The gate driver, the PWM and the current sense are not initialised at all: the PWM pins stay inputs
 * (DRV8323 internal pull-downs, all MOSFETs off) and the brake MOSFET gate is held low. Only the on-board
 * SC60228 magnetic sensor (own SPI3 bus) and the bus voltage are read. Turn the can by hand.
 *
 * Commands (USB CDC serial, any baud rate, end of line LF):
 *   A<hz>   stream the angle (A0 stops, A alone = 20 Hz):
 *           t_ms  angle_deg  raw  turns  vel_rad_s  err df1 df2 parity
 *   N<n>    noise test on n reads (default 2000) with the can still: mean, std, min/max in counts
 *   S       statistics since boot: reads, error flags, parity mismatches
 *   V       bus voltage and raw temperature ADC
 *   Z       resets the statistics
 * The meaning of the df1 / df2 flags (field strength?) must be checked in the SC60228 datasheet.
 */
#include <Arduino.h>
#include <SPI.h>
#include <SimpleFOC.h>
#include <SimpleFOCDrivers.h>
#include "encoders/sc60228/MagneticSensorSC60228.h"

// SC60228 on its own SPI3 bus (MOSI is not connected: PB5_ALT1 is only there because the Arduino SPI class needs one)
static SPIClass spi_mag(PIN_MOSI_MAG_ANGLE, PIN_MISO_MAG_ANGLE, PIN_CLK_MAG_ANGLE);
static MagneticSensorSC60228 sensor(PIN_SS_MAG_ANGLE);
static Commander command(Serial);

static uint32_t stream_period_ms = 0, last_stream_ms = 0, last_led_ms = 0;
static uint32_t n_reads = 0, n_err = 0, n_parity = 0;
static SC60228Angle last_raw;

static bool parityOk(uint16_t reg) {
  // the datasheet gives the parity convention: printed as is, compare with the data
  return (__builtin_popcount(reg) & 1) == 0;
}

static SC60228Angle readFlags() {
  SC60228Angle r = sensor.readRawAngle();
  n_reads++;
  if (r.err) n_err++;
  if (!parityOk(r.reg)) n_parity++;
  last_raw = r;
  return r;
}

static void onStream(char* arg) {
  float hz = (arg && *arg) ? atof(arg) : 20.0f;
  stream_period_ms = hz > 0 ? (uint32_t)(1000.0f / _constrain(hz, 0.1f, 200.0f)) : 0;
  Serial.println(stream_period_ms ? F("# t_ms angle_deg raw turns vel_rad_s err df1 df2 parity_even") : F("# stream off"));
}

static void onNoise(char* arg) {
  int n = (arg && *arg) ? atoi(arg) : 2000;
  n = _constrain(n, 10, 100000);
  int32_t first = -1, sum = 0, mn = 1 << 30, mx = -(1 << 30);
  int64_t sum2 = 0;
  uint32_t err = 0;
  for (int i = 0; i < n; i++) {
    SC60228Angle r = readFlags();
    if (r.err) err++;
    int32_t a = r.angle;
    if (first < 0) first = a;
    int32_t d = a - first;                     // unwrap around the first sample
    if (d > SC60228_CPR / 2) d -= SC60228_CPR;
    if (d < -SC60228_CPR / 2) d += SC60228_CPR;
    sum += d; sum2 += (int64_t)d * d;
    if (d < mn) mn = d;
    if (d > mx) mx = d;
    delayMicroseconds(200);
  }
  float mean = (float)sum / n;
  float var = (float)sum2 / n - mean * mean;
  float std = var > 0 ? sqrtf(var) : 0;
  Serial.print(F("noise n=")); Serial.print(n);
  Serial.print(F(" mean=")); Serial.print(first + mean, 2);
  Serial.print(F(" std=")); Serial.print(std, 2);
  Serial.print(F(" counts (")); Serial.print(std * 360.0f / SC60228_CPR, 3);
  Serial.print(F(" deg) p-p=")); Serial.print(mx - mn);
  Serial.print(F(" err=")); Serial.println(err);
}

static void onStats(char*) {
  Serial.print(F("reads=")); Serial.print(n_reads);
  Serial.print(F(" err=")); Serial.print(n_err);
  Serial.print(F(" parity_mismatch=")); Serial.print(n_parity);
  Serial.print(F(" last_reg=0x")); Serial.println(last_raw.reg, HEX);
}

static void onZero(char*) { n_reads = n_err = n_parity = 0; Serial.println(F("stats reset")); }

static void onVbus(char*) {
  uint32_t v = analogRead(A_VBUS), t = analogRead(A_TEMPERATURE);
  Serial.print(F("vbus=")); Serial.print(v * 3.3f / 4095.0f * VBUS_MUL_FACTOR, 2);
  Serial.print(F(" V  temp_adc=")); Serial.println(t);
}

void setup() {
  // power stage kept off: brake MOSFET gate low, gate driver deselected, PWM pins left as inputs
  pinMode(BRAKE_RESISTOR, OUTPUT);
  digitalWrite(BRAKE_RESISTOR, LOW);
  pinMode(PIN_SS_DRIVER, OUTPUT);
  digitalWrite(PIN_SS_DRIVER, HIGH);
  pinMode(LED_BUILTIN, OUTPUT);
  analogReadResolution(12);

  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) {}   // USB CDC: wait a little for the host

  sensor.init(&spi_mag);
  command.add('A', onStream, "stream angle A<hz>, A0 off");
  command.add('N', onNoise, "noise test N<n reads>");
  command.add('S', onStats, "statistics");
  command.add('V', onVbus, "bus voltage");
  command.add('Z', onZero, "reset statistics");
  Serial.println(F("Phoque2 step 1: SC60228 check, motor NOT driven. Commands: A<hz> N<n> S V Z ?"));
}

void loop() {
  sensor.update();
  uint32_t now = millis();
  if (stream_period_ms && now - last_stream_ms >= stream_period_ms) {
    last_stream_ms = now;
    SC60228Angle r = readFlags();
    Serial.print(now); Serial.print(' ');
    Serial.print(r.angle * 360.0f / SC60228_CPR, 2); Serial.print(' ');
    Serial.print(r.angle); Serial.print(' ');
    Serial.print(sensor.getFullRotations()); Serial.print(' ');
    Serial.print(sensor.getVelocity(), 2); Serial.print(' ');
    Serial.print(r.err); Serial.print(' ');
    Serial.print(r.df1); Serial.print(' ');
    Serial.print(r.df2); Serial.print(' ');
    Serial.println(parityOk(r.reg) ? 1 : 0);
  }
  if (now - last_led_ms >= 500) {             // alive: LED (active low) toggles every 0.5 s
    last_led_ms = now;
    digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
  }
  command.run();
}
