#ifndef RM27_PROTOCOL__FRAME_HPP_
#define RM27_PROTOCOL__FRAME_HPP_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace rm27 {

// 帧结构（2027）：
//   SOF(0xA5) | data_length(2, LE) | seq(1) | CRC8(1) | cmd_id(2, LE) | data(n) | CRC16(2, LE)
//   data_length 只统计 data 段长度，不含 cmd_id
//   整帧长度 = 9 + data_length，串口单帧上限 127 字节 => data 段上限 118 字节
constexpr uint8_t kSof = 0xA5;
constexpr size_t kFrameHeaderLen = 5;                              // SOF + 长度 + seq + CRC8
constexpr size_t kFrameOverhead = 9;                               // 帧头 + cmd_id + CRC16
constexpr size_t kMaxFrameLen = 127;                               // 串口单帧上限
constexpr size_t kMaxDataLen = kMaxFrameLen - kFrameOverhead;      // 118
constexpr size_t kCrc8Offset = 4;                                  // CRC8 在帧头中的偏移
constexpr size_t kCmdIdOffset = 5;
constexpr size_t kDataOffset = 7;

struct Frame {
  uint8_t seq{0};                 // 包序号
  uint16_t cmd_id{0};             // 命令码
  std::vector<uint8_t> data;      // data 段原始字节
};

enum class ParseStatus {
  kOk = 0,        // 成功解析出一帧
  kNeedMore,      // 数据不足，等待后续字节
  kCrcError,      // 校验失败，已丢弃当前 SOF 继续同步
  kLengthError,   // 长度非法（超过 118），已丢弃当前 SOF 继续同步
};

// 组帧：data_len 超过 kMaxDataLen 时返回空 vector 并写入 error
std::vector<uint8_t> EncodeFrame(
  uint8_t seq, uint16_t cmd_id, const uint8_t* data, size_t data_len,
  std::string* error = nullptr);

std::vector<uint8_t> EncodeFrame(
  uint8_t seq, uint16_t cmd_id, const std::vector<uint8_t>& data,
  std::string* error = nullptr);

// 流式解帧：支持分片到达、垃圾字节重同步、CRC 校验
class FrameParser {
 public:
  void Append(const uint8_t* data, size_t len);
  void Append(const std::vector<uint8_t>& data);

  // 取出一帧；返回 kNeedMore 表示需要继续 Append
  ParseStatus Next(Frame* frame, std::string* error = nullptr);

  size_t buffered() const { return buffer_.size(); }
  void Reset() { buffer_.clear(); }

 private:
  // 丢弃队首非 SOF 字节；返回 false 表示缓冲为空
  bool SeekSof();

  std::deque<uint8_t> buffer_;
};

}  // namespace rm27

#endif  // RM27_PROTOCOL__FRAME_HPP_
