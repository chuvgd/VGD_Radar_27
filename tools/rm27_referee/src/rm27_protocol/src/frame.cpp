#include "rm27_protocol/frame.hpp"

#include <algorithm>

#include "rm27_protocol/crc.hpp"

namespace rm27 {
namespace {

void SetError(std::string* error, const std::string& message) {
  if (error != nullptr) {
    *error = message;
  }
}

}  // namespace

std::vector<uint8_t> EncodeFrame(
  uint8_t seq, uint16_t cmd_id, const uint8_t* data, size_t data_len,
  std::string* error) {
  if (data_len > kMaxDataLen) {
    SetError(
      error, "data_len " + std::to_string(data_len) + " exceeds limit " +
      std::to_string(kMaxDataLen));
    return {};
  }
  if (data_len > 0 && data == nullptr) {
    SetError(error, "data is null but data_len > 0");
    return {};
  }

  std::vector<uint8_t> out(kFrameOverhead + data_len, 0);
  out[0] = kSof;
  out[1] = static_cast<uint8_t>(data_len & 0xFFU);
  out[2] = static_cast<uint8_t>((data_len >> 8U) & 0xFFU);
  out[3] = seq;
  out[4] = 0;  // CRC8 占位，先清零再计算
  out[5] = static_cast<uint8_t>(cmd_id & 0xFFU);
  out[6] = static_cast<uint8_t>((cmd_id >> 8U) & 0xFFU);
  if (data_len > 0) {
    std::copy(data, data + data_len, out.begin() + kDataOffset);
  }

  out[kCrc8Offset] = Crc8(out.data(), kCrc8Offset);
  const uint16_t crc16 = Crc16(out.data(), kFrameOverhead + data_len - 2);
  out[kFrameOverhead + data_len - 2] = static_cast<uint8_t>(crc16 & 0xFFU);
  out[kFrameOverhead + data_len - 1] = static_cast<uint8_t>((crc16 >> 8U) & 0xFFU);
  return out;
}

std::vector<uint8_t> EncodeFrame(
  uint8_t seq, uint16_t cmd_id, const std::vector<uint8_t>& data,
  std::string* error) {
  return EncodeFrame(seq, cmd_id, data.data(), data.size(), error);
}

void FrameParser::Append(const uint8_t* data, size_t len) {
  if (data == nullptr) {
    return;
  }
  buffer_.insert(buffer_.end(), data, data + len);
}

void FrameParser::Append(const std::vector<uint8_t>& data) {
  buffer_.insert(buffer_.end(), data.begin(), data.end());
}

bool FrameParser::SeekSof() {
  while (!buffer_.empty() && buffer_.front() != kSof) {
    buffer_.pop_front();
  }
  return !buffer_.empty();
}

ParseStatus FrameParser::Next(Frame* frame, std::string* error) {
  if (frame == nullptr) {
    SetError(error, "frame is null");
    return ParseStatus::kNeedMore;
  }
  if (!SeekSof()) {
    return ParseStatus::kNeedMore;
  }
  if (buffer_.size() < kFrameHeaderLen) {
    return ParseStatus::kNeedMore;
  }

  uint8_t header[kFrameHeaderLen];
  std::copy(buffer_.begin(), buffer_.begin() + kFrameHeaderLen, header);
  const size_t data_len =
    static_cast<size_t>(header[1]) | (static_cast<size_t>(header[2]) << 8U);

  if (data_len > kMaxDataLen) {
    SetError(
      error, "frame data_length " + std::to_string(data_len) + " exceeds limit " +
      std::to_string(kMaxDataLen));
    buffer_.pop_front();  // 丢弃当前 SOF，继续向后同步
    return ParseStatus::kLengthError;
  }

  const size_t frame_len = kFrameOverhead + data_len;
  if (buffer_.size() < frame_len) {
    return ParseStatus::kNeedMore;
  }

  std::vector<uint8_t> raw(frame_len);
  std::copy(buffer_.begin(), buffer_.begin() + frame_len, raw.begin());

  const uint8_t expected_crc8 = Crc8(raw.data(), kCrc8Offset);
  const uint16_t expected_crc16 = Crc16(raw.data(), frame_len - 2);
  const uint16_t actual_crc16 = static_cast<uint16_t>(
    static_cast<uint16_t>(raw[frame_len - 2]) |
    (static_cast<uint16_t>(raw[frame_len - 1]) << 8U));

  if (expected_crc8 != raw[kCrc8Offset] || expected_crc16 != actual_crc16) {
    SetError(
      error, "crc mismatch: crc8 expect " + std::to_string(expected_crc8) + " got " +
      std::to_string(raw[kCrc8Offset]) + ", crc16 expect " +
      std::to_string(expected_crc16) + " got " + std::to_string(actual_crc16));
    buffer_.pop_front();  // 丢帧首字节，重新寻找 SOF
    return ParseStatus::kCrcError;
  }

  frame->seq = raw[3];
  frame->cmd_id = static_cast<uint16_t>(
    static_cast<uint16_t>(raw[kCmdIdOffset]) |
    (static_cast<uint16_t>(raw[kCmdIdOffset + 1]) << 8U));
  frame->data.assign(raw.begin() + kDataOffset, raw.end() - 2);

  buffer_.erase(buffer_.begin(), buffer_.begin() + frame_len);
  return ParseStatus::kOk;
}

}  // namespace rm27
