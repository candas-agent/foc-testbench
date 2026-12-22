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
 *   H<0|1>  hall edge log (Candas1/simplefoc-work#124): one line per hall state change,
 *           `E t_us from to raw pos` (raw = SC60228 counts 0..4095, pos = unwrapped counts since boot,
 *           4096 per mechanical turn). Read by tools/phoque_hall_map.py (pole pairs, hall/encoder offset,
 *           error of each hall edge against the 60 deg grid). H alone prints the current hall state.
 *   L       lost edges (ring buffer overflow) and edges seen since boot
 * Halls on J5 (docs/phoque2.md): A PA6, B PA4, C on Z PB3, internal pull-ups (board pull-ups not known yet). J5 pin 1
 * gives 3.3 V or 5 V (jumper): use the hall sensor's supply range.
 * The encoder and the halls are polled in loop() (no interrupt): an edge gets the angle read in the same pass,
 * fine by hand and at low speed (pass time ~ one SPI read).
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

// halls on J5, polled (see header)
static const uint32_t HALL_PINS[3] = {PA6, PA4, PB3};
struct HallEdgeRec {
  uint32_t t_us;
  uint8_t from, to;
  uint16_t raw;
  int32_t pos;
};
#define HALL_LOG_N 256
static HallEdgeRec hall_log[HALL_LOG_N];
static volatile uint32_t hall_head = 0, hall_tail = 0, hall_lost = 0, hall_edges = 0;
static uint8_t hall_state = 0;
static int hall_log_on = 0;
static int32_t enc_pos = 0;       // unwrapped encoder counts since boot
static int32_t enc_last = -1;

static uint8_t readHalls() {
  return (digitalRead(HALL_PINS[0]) ? 1 : 0) | (digitalRead(HALL_PINS[1]) ? 2 : 0) | (digitalRead(HALL_PINS[2]) ? 4 : 0);
}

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

static void onHall(char* arg) {
  if (arg && *arg) {
    hall_log_on = atoi(arg) ? 1 : 0;
    hall_tail = hall_head;                      // drop the edges seen before
    Serial.println(hall_log_on ? F("# t_us from to raw pos") : F("# hall log off"));
    return;
  }
  Serial.print(F("hall=")); Serial.print(readHalls());
  Serial.print(F(" raw=")); Serial.print(enc_last);
  Serial.print(F(" pos=")); Serial.println(enc_pos);
}

static void onLost(char*) {
  Serial.print(F("edges=")); Serial.print(hall_edges);
  Serial.print(F(" lost=")); Serial.println(hall_lost);
}

// one pass: hall pins, encoder, hall pins again; an edge seen in this pass gets this pass's encoder angle
static void pollHallEncoder() {
  uint8_t h0 = readHalls();
  SC60228Angle r = readFlags();
  uint8_t h1 = readHalls();
  if (!r.err) {
    int32_t a = r.angle;
    if (enc_last >= 0) {
      int32_t d = a - enc_last;
      if (d > SC60228_CPR / 2) d -= SC60228_CPR;
      if (d < -SC60228_CPR / 2) d += SC60228_CPR;
      enc_pos += d;
    }
    enc_last = a;
  }
  uint8_t h = (h1 == h0) ? h1 : h0;             // pins changed during the read: keep the first, next pass logs h1
  if (h != hall_state) {
    hall_edges++;
    uint32_t next = (hall_head + 1) % HALL_LOG_N;
    if (next == hall_tail) {
      hall_lost++;
    } else {
      hall_log[hall_head] = {micros(), hall_state, h, (uint16_t)(enc_last < 0 ? 0 : enc_last), enc_pos};
      hall_head = next;
    }
    hall_state = h;
  }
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
  for (uint32_t p : HALL_PINS) pinMode(p, INPUT_PULLUP);
  hall_state = readHalls();
  command.add('A', onStream, "stream angle A<hz>, A0 off");
  command.add('N', onNoise, "noise test N<n reads>");
  command.add('S', onStats, "statistics");
  command.add('V', onVbus, "bus voltage");
  command.add('Z', onZero, "reset statistics");
  command.add('H', onHall, "hall edge log H<0|1>, H = state");
  command.add('L', onLost, "hall edges seen / lost");
  Serial.println(F("Phoque2 step 1: SC60228 + halls, motor NOT driven. Commands: A<hz> N<n> S V Z H<0|1> L ?"));
}

void loop() {
  sensor.update();
  pollHallEncoder();
  while (hall_log_on && hall_tail != hall_head) {
    const HallEdgeRec& e = hall_log[hall_tail];
    Serial.print(F("E ")); Serial.print(e.t_us); Serial.print(' ');
    Serial.print(e.from); Serial.print(' '); Serial.print(e.to); Serial.print(' ');
    Serial.print(e.raw); Serial.print(' '); Serial.println(e.pos);
    hall_tail = (hall_tail + 1) % HALL_LOG_N;
  }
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
