// Electrical angle and speed from three hall sensors, in integers. Called once per control period (fixed rate): time is
// counted in periods, there is no clock. Between two edges the angle goes on at the speed of the last sector.
#pragma once
#include "fixed.h"

namespace ifoc {

const int32_t HALL_UNUSED = -1;

class HallAngle {
 public:
  // lower[code]: electrical angle (angle_t units) where the hall code (3 bits) starts when turning forward, or
  // HALL_UNUSED for the two codes the sensors never give. The six sectors need not be 60 degrees wide (measured table).
  // false: not exactly six used codes.
  bool configure(const int32_t lower[8]);
  void reset(int code);

  // One control period. Returns the electrical angle now.
  inline angle_t step(int code);

  // Signed electrical speed measured on the last sector, 0 while the direction is not known (start, reversal).
  speed_t speedOfLastSector() const { return dir_ * speed_; }
  // Same, but falling when the next edge is late (slow loop: one division).
  speed_t speedNow() const;
  bool turning() const { return dir_ != 0; }

  uint32_t bad_codes = 0;      // periods with a code the sensors cannot give (wire off, noise)
  uint32_t skipped_edges = 0;  // edges that jumped over a sector

  static const int32_t STOPPED = 2000;  // [periods] without an edge: stopped (125 ms at 16 kHz)

 private:
  int8_t sector_of_code_[8];
  angle_t lower_[6];           // start of each sector
  int32_t width_[6];           // [angle units]
  int32_t sector_ = 0;
  int32_t count_ = 0;          // [periods] since the last edge
  int32_t dir_ = 0;            // +1 forward, -1 backward, 0 not known
  int32_t interval_ = 1;       // [periods] the last sector took
  speed_t speed_ = 0;          // >= 0, width of the last sector / interval_
};

inline angle_t HallAngle::step(int code) {
  int32_t s = sector_of_code_[code & 7];
  if (s < 0) { bad_codes++; s = sector_; }
  if (s != sector_) {
    int32_t d = s - sector_;
    if (d > 3) d -= 6; else if (d < -2) d += 6;          // shortest way round: -2..3
    const int32_t new_dir = d > 0 && d < 3 ? 1 : -1;
    if (d != 1 && d != -1) skipped_edges++;
    // the sector just left gives a speed only if it was crossed from one end to the other, in the same direction
    const bool crossed = new_dir == dir_ && (d == 1 || d == -1);
    interval_ = count_ + 1;                              // the period of the edge counts too
    speed_ = crossed ? (width_[sector_] * SPEED_ONE) / interval_ : 0;
    dir_ = new_dir;
    sector_ = s;
    count_ = 0;
  } else if (count_ < STOPPED) {
    count_++;
  } else {
    dir_ = 0;
    speed_ = 0;
  }
  const int32_t width = width_[sector_];
  if (dir_ == 0) return (angle_t)(lower_[sector_] + width / 2);  // somewhere in the sector: its middle
  // travelled since the edge; never past the end of the sector (reached after one more interval_)
  const int32_t done = count_ < interval_ ? (count_ * speed_) >> 8 : width;
  return (angle_t)(lower_[sector_] + (dir_ > 0 ? done : width - done));
}

}  // namespace ifoc
