#ifndef RM27_REFEREE_UI__FRAME_VIEW_HPP_
#define RM27_REFEREE_UI__FRAME_VIEW_HPP_

#include <QByteArray>
#include <QMetaType>

#include <cstdint>

// 从 ROS 消息转换出的纯 Qt 结构，UI 与 ROS 解耦
struct FrameView {
  double stamp{0.0};        // 本地时间戳（秒）
  uint8_t direction{0};     // 0 = RX，1 = TX
  uint8_t link{0};          // 0 = 常规串口，1 = 雷达无线，2 = 图传
  uint16_t cmd_id{0};       // 命令码
  uint16_t sender_id{0};    // 数据段内自带的发送者 ID
  uint16_t receiver_id{0};  // 数据段内自带的接收者 ID
  uint8_t seq{0};           // 包序号
  uint8_t data_len{0};      // data 段长度
  QByteArray data;          // data 段原始字节
  bool crc_ok{false};       // 校验结果
};

Q_DECLARE_METATYPE(FrameView)

#endif  // RM27_REFEREE_UI__FRAME_VIEW_HPP_
