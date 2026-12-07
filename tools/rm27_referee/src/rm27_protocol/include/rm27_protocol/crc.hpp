#ifndef RM27_PROTOCOL__CRC_HPP_
#define RM27_PROTOCOL__CRC_HPP_

#include <cstddef>
#include <cstdint>

namespace rm27 {

// 2027 裁判系统 CRC 参数
//   CRC8 ：多项式 0x31，初值 0xFF，不反射，不异或输出，校验 frame_header 的前 4 字节
//   CRC16：多项式 0x1021，初值 0xFFFF，不反射，不异或输出（CRC-16/CCITT-FALSE），整包校验
constexpr uint8_t kCrc8Init = 0xFF;
constexpr uint16_t kCrc16Init = 0xFFFF;

// CRC8：用于帧头校验，传入长度为 4（SOF + data_length 两字节 + seq）
uint8_t Crc8(const uint8_t* data, size_t len);

// CRC16：用于整包校验，传入长度为 帧头(5) + cmd_id(2) + data(n)
uint16_t Crc16(const uint8_t* data, size_t len);

}  // namespace rm27

#endif  // RM27_PROTOCOL__CRC_HPP_
