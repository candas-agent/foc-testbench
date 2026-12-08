// RTTStream for the native firmware build: output to the console (sim time prefix), input from the script.
#pragma once
#include <Arduino.h>
#include <deque>
#include <string>

class RTTStream : public Stream {
 public:
  static inline std::deque<char> in;   // commands typed / read from the script
  static inline std::string out_log;   // everything the firmware printed
  static inline bool show = true, stamp = true, line_start = true;
  static double (*now)();
  void out(const char* x) override {
    out_log += x;
    if (!show) return;
    for (const char* c = x; *c; c++) {
      if (line_start && stamp) printf("[%9.4f] ", now ? now() : 0.0);
      putchar(*c);
      line_start = *c == '\n';
    }
    fflush(stdout);
  }
  int available() override { return (int)in.size(); }
  int read() override { if (in.empty()) return -1; char c = in.front(); in.pop_front(); return (unsigned char)c; }
  int peek() override { return in.empty() ? -1 : (unsigned char)in.front(); }
};
