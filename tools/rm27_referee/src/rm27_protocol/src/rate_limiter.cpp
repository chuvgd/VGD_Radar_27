#include "rm27_protocol/rate_limiter.hpp"

#include <algorithm>

namespace rm27 {

RateLimiter::RateLimiter(double max_hz) { SetMaxHz(max_hz); }

void RateLimiter::SetMaxHz(double max_hz) {
  max_hz_ = max_hz;
}

bool RateLimiter::Allow(Clock::time_point now) {
  if (max_hz_ <= 0.0) {
    return true;
  }
  if (!has_last_) {
    has_last_ = true;
    last_ = now;
    return true;
  }
  const auto interval = std::chrono::duration_cast<Clock::duration>(
    std::chrono::duration<double>(1.0 / max_hz_));
  if (now - last_ < interval) {
    return false;
  }
  last_ = now;
  return true;
}

std::chrono::microseconds RateLimiter::Remaining(Clock::time_point now) const {
  if (max_hz_ <= 0.0 || !has_last_) {
    return std::chrono::microseconds(0);
  }
  const auto interval = std::chrono::duration_cast<Clock::duration>(
    std::chrono::duration<double>(1.0 / max_hz_));
  const auto elapsed = now - last_;
  if (elapsed >= interval) {
    return std::chrono::microseconds(0);
  }
  return std::chrono::duration_cast<std::chrono::microseconds>(interval - elapsed);
}

}  // namespace rm27
