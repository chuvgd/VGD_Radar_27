#ifndef RM27_REFEREE_UI__FRAME_DECODE_HPP_
#define RM27_REFEREE_UI__FRAME_DECODE_HPP_

#include <QString>

#include "frame_view.hpp"

namespace ui {

// 链路编号转中文
QString LinkText(uint8_t link);

// 命令码 + 英文短名，如 "0x0305 map_robot_data"
QString CommandText(uint16_t cmd_id);

// 将一帧解码成多行中文文本；未实现结构化解析的命令只输出十六进制
QString DescribeFrame(const FrameView& frame);

// 十六进制格式化：每行 16 字节，带偏移
QString HexDump(const QByteArray& data);

}  // namespace ui

#endif  // RM27_REFEREE_UI__FRAME_DECODE_HPP_
