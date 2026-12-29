// The other way, for a function of one float: try the 4 billion values (25 s on 4 cores). Also gives the real error.
//   python3 extract.py <lib> /tmp/x && g++ -O2 -pthread -I shim_native -I /tmp/x -I <lib>/src/common all_floats.cpp -o /tmp/all_floats
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>
#include "utils.cpp"

struct Count { long s6 = 0, s12 = 0, sine = 0; float example = 0; double error = 0; };

static void part(uint64_t from, uint64_t to, Count* c) {
  for (uint64_t i = from; i < to; i++) {
    const uint32_t bits = (uint32_t)i;
    float x;
    memcpy(&x, &bits, 4);
    if (!std::isfinite(x)) continue;
    const float turn = _normalizeAngle(x + _PI_6) / _2PI;   // as in setPhaseVoltage()
    const int s6 = 6 * turn, s12 = 12 * turn;
    if (s6 < 0 || s6 > 5) { c->s6++; c->example = x; }
    if (s12 < 0 || s12 > 11) c->s12++;
    if (x >= 0 && x <= _2PI) {
      const float r = _sin(x);
      if (!(r >= -1 && r <= 1)) c->sine++;
      c->error = std::fmax(c->error, std::fabs(r - std::sin((double)x)));
    }
  }
}

int main() {
  Count c[4], t;
  std::vector<std::thread> threads;
  for (uint64_t k = 0; k < 4; k++) threads.emplace_back(part, k << 30, (k + 1) << 30, &c[k]);
  for (auto& th : threads) th.join();
  for (auto& p : c) { t.s6 += p.s6; t.s12 += p.s12; t.sine += p.sine; t.error = std::fmax(t.error, p.error); if (p.s6) t.example = p.example; }
  printf("angles outside the table: %ld (6 sectors), %ld (12 sectors), such as %.9g rad\n", t.s6, t.s12, t.example);
  printf("sine over one turn: %ld outside -1..1, largest error %.2e\n", t.sine, t.error);
}
