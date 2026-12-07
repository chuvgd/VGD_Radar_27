#ifndef RM27_PROTOCOL__RATE_LIMITER_HPP_
#define RM27_PROTOCOL__RATE_LIMITER_HPP_

#include <chrono>

namespace rm27 {

// 固定频率限流器：max_hz <= 0 表示不限频
class RateLimiter {
 public:
  using Clock = std::chrono::steady_clock;

  explicit RateLimiter(double max_hz = 0.0);

  // 判断当前时刻是否允许发送；允许时内部记录本次发送时间
  bool Allow(Clock::time_point now = Clock::now());

  void SetMaxHz(double max_hz);
  double max_hz() const { return max_hz_; }

  // 距下一次允许发送还需等待的时长；0 表示当前即可发送
  std::chrono::microseconds Remaining(Clock::time_point now = Clock::now()) const;

 private:
  double max_hz_{0.0};
  Clock::time_point last_{};
  bool has_last_{false};
};

}  // namespace rm27

#endif  // RM27_PROTOCOL__RATE_LIMITER_HPP_
