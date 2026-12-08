// Arduino.h for the virtual bench (host build of the SimpleFOC sources): time comes from the plant model,
// delay() advances the plant (blocking library code such as calibrateDeadtimeCompensation runs as on the MCU).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <string>

class __FlashStringHelper;
#define F(s) (reinterpret_cast<const __FlashStringHelper*>(s))
#define PROGMEM

struct String {
  std::string s;
  String(const char* c = "") : s(c) {}
  String(const std::string& x) : s(x) {}
  const char* c_str() const { return s.c_str(); }
};
struct StringSumHelper : String { using String::String; };

class Print {
 public:
  bool quiet = true;  // library debug output off unless asked
  std::string log;    // everything printed (the virtual bench parses the library debug lines)
  size_t print(const char* x) { log += x; if (!quiet) fputs(x, stdout); return 0; }
  size_t print(const __FlashStringHelper* x) { return print(reinterpret_cast<const char*>(x)); }
  size_t print(const String& x) { return print(x.c_str()); }
  size_t print(char x) { char b[2] = {x, 0}; return print(b); }
  size_t print(int x) { char b[32]; snprintf(b, 32, "%d", x); return print(b); }
  size_t print(unsigned x) { char b[32]; snprintf(b, 32, "%u", x); return print(b); }
  size_t print(long x) { char b[32]; snprintf(b, 32, "%ld", x); return print(b); }
  size_t print(unsigned long x) { char b[32]; snprintf(b, 32, "%lu", x); return print(b); }
  size_t print(double x, int d = 2) { char b[64]; snprintf(b, 64, "%.*f", d, x); return print(b); }
  size_t println() { return print("\n"); }
  template <class T> size_t println(T x) { print(x); return println(); }
  size_t println(double x, int d) { print(x, d); return println(); }
};
extern Print Serial;
typedef Print Stream;

unsigned long micros();
unsigned long millis();
void delay(unsigned long ms);
void delayMicroseconds(unsigned int us);
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
int digitalRead(int pin);  // hall pins read the plant (benchsim.cpp)
inline int digitalPinToInterrupt(int p) { return p; }
void attachInterrupt(int irq, void (*isr)(), int mode);  // the plant calls the handler on each hall edge
inline void noInterrupts() {}
inline void interrupts() {}
#define CHANGE 3
#define RISING 4
#define FALLING 2
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define HIGH 1
#define LOW 0

#include <algorithm>
#ifndef min
#define min(a,b) ((a)<(b)?(a):(b))
#endif
#ifndef max
#define max(a,b) ((a)>(b)?(a):(b))
#endif
