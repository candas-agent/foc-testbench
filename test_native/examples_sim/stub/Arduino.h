// Arduino API for running unmodified SimpleFOC example sketches on the PC against the board and motor model
// (../benchsim/plant.cpp). Time comes from the model: delay() advances it. Pins are numbers; which pin is which
// signal (PWM phase, enable, hall, encoder) comes from the test's wiring file (hal.cpp).
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <stddef.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <string>
#include <deque>

typedef uint8_t byte;
typedef uint16_t word;
typedef bool boolean;
class __FlashStringHelper;
#define F(s) (reinterpret_cast<const __FlashStringHelper*>(s))
#define PROGMEM
#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define INPUT_PULLDOWN 3
#define CHANGE 3
#define RISING 4
#define FALLING 5
#define DEC 10
#define HEX 16
#define BIN 2
#define MSBFIRST 1
#define LSBFIRST 0
#ifndef PI
#define PI 3.1415926535897932384626433832795
#endif
#define A0 14
#define A1 15
#define A2 16
#define A3 17
#define A4 18
#define A5 19

struct String {
  std::string s;
  String(const char* c = "") : s(c) {}
  String(const std::string& x) : s(x) {}
  String(int v) : s(std::to_string(v)) {}
  String(long v) : s(std::to_string(v)) {}
  String(unsigned long v) : s(std::to_string(v)) {}
  String(float v, int d = 2) { char b[64]; snprintf(b, 64, "%.*f", d, v); s = b; }
  String(double v, int d = 2) { char b[64]; snprintf(b, 64, "%.*f", d, v); s = b; }
  const char* c_str() const { return s.c_str(); }
  unsigned length() const { return (unsigned)s.size(); }
  String& operator+=(const String& o) { s += o.s; return *this; }
  friend String operator+(const String& a, const String& b) { return String(a.s + b.s); }
};
struct StringSumHelper : String { using String::String; };

void sim_out(const char* x);  // hal.cpp: serial output (stdout and the test's log)

class Print {
 public:
  virtual ~Print() {}
  virtual size_t write(uint8_t c) { char b[2] = {(char)c, 0}; sim_out(b); return 1; }
  size_t write(const char* x) { return print(x); }
  size_t print(const char* x) { sim_out(x); return strlen(x); }
  size_t print(const __FlashStringHelper* x) { return print(reinterpret_cast<const char*>(x)); }
  size_t print(const String& x) { return print(x.c_str()); }
  size_t print(char x) { char b[2] = {x, 0}; return print(b); }
  size_t print(int x, int base = DEC) { return printNum((long)x, base); }
  size_t print(unsigned x, int base = DEC) { return printNum((long)x, base); }
  size_t print(long x, int base = DEC) { return printNum(x, base); }
  size_t print(unsigned long x, int base = DEC) { return printNum((long)x, base); }
  size_t print(double x, int d = 2) { char b[64]; snprintf(b, 64, "%.*f", d, x); return print(b); }
  size_t println() { return print("\n"); }
  template <class T> size_t println(T x) { size_t n = print(x); return n + println(); }
  template <class T> size_t println(T x, int d) { size_t n = print(x, d); return n + println(); }
 private:
  size_t printNum(long x, int base) {
    char b[70];
    if (base == HEX) snprintf(b, 70, "%lX", x);
    else if (base == BIN) { int n = 0; char t[65]; unsigned long u = (unsigned long)x; do { t[n++] = '0' + (u & 1); u >>= 1; } while (u); for (int i = 0; i < n; i++) b[i] = t[n - 1 - i]; b[n] = 0; }
    else snprintf(b, 70, "%ld", x);
    return print(b);
  }
};
class Stream : public Print {
 public:
  std::deque<char> in;  // filled by the test scenario (hal.cpp)
  virtual int available() { return (int)in.size(); }
  virtual int read() { if (in.empty()) return -1; int c = (unsigned char)in.front(); in.pop_front(); return c; }
  virtual int peek() { return in.empty() ? -1 : (unsigned char)in.front(); }
  void begin(unsigned long, int = 0) {}
  void end() {}
  void flush() {}
  void setTimeout(unsigned long) {}
  explicit operator bool() const { return true; }
};
class HardwareSerial : public Stream {};
extern HardwareSerial Serial;

inline bool isDigit(int c) { return isdigit(c) != 0; }
inline bool isSpace(int c) { return isspace(c) != 0; }
inline bool isAlpha(int c) { return isalpha(c) != 0; }
inline bool isPunct(int c) { return ispunct(c) != 0; }
inline bool isWhitespace(int c) { return c == ' ' || c == '\t'; }

unsigned long micros();
unsigned long millis();
void delay(unsigned long ms);
void delayMicroseconds(unsigned int us);
void yield();
void pinMode(int pin, int mode);
void digitalWrite(int pin, int v);
int digitalRead(int pin);
int analogRead(int pin);
void analogWrite(int pin, int v);
void analogReadResolution(int bits);
void analogWriteResolution(int bits);
inline int digitalPinToInterrupt(int p) { return p; }
void attachInterrupt(int irq, void (*isr)(), int mode);
void detachInterrupt(int irq);
inline void noInterrupts() {}
inline void interrupts() {}
unsigned long pulseIn(int pin, int state, unsigned long timeout = 1000000);
long random(long a, long b = 0);
void randomSeed(unsigned long);
template <class T, class L, class H> inline T constrain(T x, L lo, H hi) { return x < lo ? lo : x > hi ? hi : x; }
inline long map(long x, long a, long b, long c, long d) { return (x - a) * (d - c) / (b - a) + c; }
#define sq(x) ((x) * (x))
// min / max as functions (the Arduino macros would break the C++ standard headers)
template <class A, class B> inline auto min(A a, B b) -> decltype(a < b ? a : b) { return a < b ? a : b; }
template <class A, class B> inline auto max(A a, B b) -> decltype(a > b ? a : b) { return a > b ? a : b; }
