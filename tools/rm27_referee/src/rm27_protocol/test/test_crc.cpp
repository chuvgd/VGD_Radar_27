#include "rm27_protocol/crc.hpp"

#include <gtest/gtest.h>

namespace {

constexpr uint8_t kCheck[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};

}  // namespace

// 空输入的 CRC 应等于初值
TEST(CrcTest, EmptyInputReturnsInitValue) {
  EXPECT_EQ(rm27::Crc8(nullptr, 0), 0xFF);
  EXPECT_EQ(rm27::Crc16(nullptr, 0), 0xFFFF);
}

// CRC-16/CCITT-FALSE 标准校验值：多项式 0x1021，初值 0xFFFF，"123456789" => 0x29B1
TEST(CrcTest, Crc16StandardCheckValue) {
  EXPECT_EQ(rm27::Crc16(kCheck, sizeof(kCheck)), 0x29B1);
}

// CRC8：多项式 0x31，初值 0xFF，"123456789" => 0xF7
TEST(CrcTest, Crc8CheckValue) {
  EXPECT_EQ(rm27::Crc8(kCheck, sizeof(kCheck)), 0xF7);
}

// 修改任意字节必须改变 CRC 结果
TEST(CrcTest, SensitiveToSingleBitChange) {
  uint8_t data[] = {'1', '2', '3'};
  const uint8_t crc8 = rm27::Crc8(data, sizeof(data));
  const uint16_t crc16 = rm27::Crc16(data, sizeof(data));
  data[1] ^= 0x01;
  EXPECT_NE(rm27::Crc8(data, sizeof(data)), crc8);
  EXPECT_NE(rm27::Crc16(data, sizeof(data)), crc16);
}
