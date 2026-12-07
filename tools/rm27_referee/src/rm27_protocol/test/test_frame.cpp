#include "rm27_protocol/frame.hpp"

#include <gtest/gtest.h>

#include <vector>

#include "rm27_protocol/crc.hpp"

namespace {

std::vector<uint8_t> MakePayload(size_t len, uint8_t seed = 0) {
  std::vector<uint8_t> data(len);
  for (size_t i = 0; i < len; ++i) {
    data[i] = static_cast<uint8_t>(seed + i);
  }
  return data;
}

}  // namespace

// 组帧字段与长度
TEST(FrameTest, EncodeLayout) {
  const std::vector<uint8_t> payload = MakePayload(5, 0x10);
  const std::vector<uint8_t> raw = rm27::EncodeFrame(7, 0x0305, payload);
  ASSERT_EQ(raw.size(), 9U + payload.size());
  EXPECT_EQ(raw[0], rm27::kSof);
  EXPECT_EQ(raw[1], 5);
  EXPECT_EQ(raw[2], 0);
  EXPECT_EQ(raw[3], 7);
  EXPECT_EQ(raw[5], 0x05);
  EXPECT_EQ(raw[6], 0x03);
  EXPECT_EQ(rm27::Crc8(raw.data(), 4), raw[4]);
  EXPECT_EQ(raw[7], payload[0]);
  const uint16_t crc = static_cast<uint16_t>(raw[raw.size() - 2] | (raw[raw.size() - 1] << 8));
  EXPECT_EQ(rm27::Crc16(raw.data(), raw.size() - 2), crc);
}

// 编解码往返
TEST(FrameTest, EncodeDecodeRoundTrip) {
  const std::vector<uint8_t> payload = MakePayload(118, 0x01);  // 最大 data 段
  const std::vector<uint8_t> raw = rm27::EncodeFrame(200, 0x0A05, payload);
  ASSERT_EQ(raw.size(), 127U);

  rm27::FrameParser parser;
  parser.Append(raw);
  rm27::Frame frame;
  ASSERT_EQ(parser.Next(&frame), rm27::ParseStatus::kOk);
  EXPECT_EQ(frame.seq, 200);
  EXPECT_EQ(frame.cmd_id, 0x0A05);
  EXPECT_EQ(frame.data, payload);
  EXPECT_EQ(parser.buffered(), 0U);
}

// 超过 118 字节必须拒绝
TEST(FrameTest, RejectOversizedPayload) {
  const std::vector<uint8_t> payload = MakePayload(119);
  std::string error;
  const std::vector<uint8_t> raw = rm27::EncodeFrame(0, 0x0301, payload, &error);
  EXPECT_TRUE(raw.empty());
  EXPECT_FALSE(error.empty());
}

// 分片到达：逐字节投喂
TEST(FrameTest, FragmentedInput) {
  const std::vector<uint8_t> payload = MakePayload(17, 0x33);
  const std::vector<uint8_t> raw = rm27::EncodeFrame(3, 0x0201, payload);

  rm27::FrameParser parser;
  for (size_t i = 0; i + 1 < raw.size(); ++i) {
    parser.Append(&raw[i], 1);
    rm27::Frame frame;
    EXPECT_EQ(parser.Next(&frame), rm27::ParseStatus::kNeedMore);
  }
  parser.Append(&raw.back(), 1);
  rm27::Frame frame;
  ASSERT_EQ(parser.Next(&frame), rm27::ParseStatus::kOk);
  EXPECT_EQ(frame.cmd_id, 0x0201);
  EXPECT_EQ(frame.data, payload);
}

// 垃圾字节 + 帧：应自动重同步
TEST(FrameTest, ResyncAfterGarbage) {
  const std::vector<uint8_t> payload = MakePayload(2, 0xAA);
  std::vector<uint8_t> stream = {0x00, 0xA5, 0x11, 0xFF, 0x42};
  const std::vector<uint8_t> raw = rm27::EncodeFrame(0, 0x0003, payload);
  stream.insert(stream.end(), raw.begin(), raw.end());

  rm27::FrameParser parser;
  parser.Append(stream);
  rm27::Frame frame;
  // 假 SOF（数据长度非法的 0xA5）会先被丢弃，随后同步到真正的帧
  rm27::ParseStatus status = rm27::ParseStatus::kNeedMore;
  for (int i = 0; i < 8 && status != rm27::ParseStatus::kOk; ++i) {
    status = parser.Next(&frame);
  }
  ASSERT_EQ(status, rm27::ParseStatus::kOk);
  EXPECT_EQ(frame.cmd_id, 0x0003);
  EXPECT_EQ(frame.data, payload);
}

// CRC 损坏：应返回 kCrcError，且不产出错误数据
TEST(FrameTest, RejectCorruptedFrame) {
  const std::vector<uint8_t> payload = MakePayload(8, 0x20);
  std::vector<uint8_t> raw = rm27::EncodeFrame(1, 0x0003, payload);
  raw[9] ^= 0x5A;  // 破坏 data 段

  rm27::FrameParser parser;
  parser.Append(raw);
  rm27::Frame frame;
  EXPECT_EQ(parser.Next(&frame), rm27::ParseStatus::kCrcError);
}

// data_length 超过 118：应返回 kLengthError 并继续同步
TEST(FrameTest, RejectInvalidLength) {
  std::vector<uint8_t> raw(7 + 119 + 2, 0);
  raw[0] = rm27::kSof;
  raw[1] = 119;
  raw[2] = 0;
  raw[5] = 0x01;
  raw[6] = 0x03;

  rm27::FrameParser parser;
  parser.Append(raw);
  rm27::Frame frame;
  EXPECT_EQ(parser.Next(&frame), rm27::ParseStatus::kLengthError);

  // 后续合法帧仍可解析
  const std::vector<uint8_t> payload = MakePayload(3, 0x77);
  parser.Append(rm27::EncodeFrame(2, 0x0001, payload));
  ASSERT_EQ(parser.Next(&frame), rm27::ParseStatus::kOk);
  EXPECT_EQ(frame.cmd_id, 0x0001);
}

// 一次投喂多帧
TEST(FrameTest, MultipleFramesInOneBuffer) {
  rm27::FrameParser parser;
  parser.Append(rm27::EncodeFrame(1, 0x0001, MakePayload(11, 1)));
  parser.Append(rm27::EncodeFrame(2, 0x0003, MakePayload(24, 2)));
  parser.Append(rm27::EncodeFrame(3, 0x0305, MakePayload(48, 3)));

  const uint16_t expected[3] = {0x0001, 0x0003, 0x0305};
  for (uint16_t cmd : expected) {
    rm27::Frame frame;
    ASSERT_EQ(parser.Next(&frame), rm27::ParseStatus::kOk);
    EXPECT_EQ(frame.cmd_id, cmd);
  }
  rm27::Frame frame;
  EXPECT_EQ(parser.Next(&frame), rm27::ParseStatus::kNeedMore);
}
