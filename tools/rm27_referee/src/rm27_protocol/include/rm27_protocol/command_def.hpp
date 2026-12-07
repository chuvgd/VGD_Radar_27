#ifndef RM27_PROTOCOL__COMMAND_DEF_HPP_
#define RM27_PROTOCOL__COMMAND_DEF_HPP_

#include <cstdint>
#include <vector>

namespace rm27 {

enum class Link : uint8_t {
  kRefereeSerial = 0,    // 常规链路（电源管理模块 User 串口）
  kRadarWireless = 1,    // 雷达无线链路（非串口）
  kVideo = 2,            // 图传链路（本期不实现收发）
};

const char* LinkName(Link link);
bool LinkFromName(const char* name, Link* link);

// 单条命令的静态元数据（来自 2027 通信协议表 1-5）
struct CommandDef {
  uint16_t cmd_id;
  const char* name;          // 英文短名，用于话题/日志
  const char* description;   // 中文说明
  uint16_t min_data_len;     // data 段最小长度（0 表示变长命令）
  uint16_t max_data_len;     // data 段最大长度
  Link link;                 // 所属链路
  float max_rate_hz;         // 协议规定的发送频率上限，0 表示事件触发/无固定频率
  const char* direction;     // 发送方 -> 接收方
};

const std::vector<CommandDef>& AllCommands();

// 未注册的命令码返回 nullptr
const CommandDef* FindCommand(uint16_t cmd_id);

// 协议允许的最大 data 段长度；未知命令按串口单帧上限 118 处理
uint16_t MaxDataLen(uint16_t cmd_id);

}  // namespace rm27

#endif  // RM27_PROTOCOL__COMMAND_DEF_HPP_
