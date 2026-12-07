#include "rm27_protocol/command_def.hpp"

#include <cstring>
#include <string>

namespace rm27 {

const char* LinkName(Link link) {
  switch (link) {
    case Link::kRefereeSerial:
      return "referee_serial";
    case Link::kRadarWireless:
      return "radar_wireless";
    case Link::kVideo:
      return "video";
  }
  return "unknown";
}

bool LinkFromName(const char* name, Link* link) {
  if (name == nullptr || link == nullptr) {
    return false;
  }
  if (std::strcmp(name, "referee_serial") == 0) {
    *link = Link::kRefereeSerial;
    return true;
  }
  if (std::strcmp(name, "radar_wireless") == 0) {
    *link = Link::kRadarWireless;
    return true;
  }
  if (std::strcmp(name, "video") == 0) {
    *link = Link::kVideo;
    return true;
  }
  return false;
}

const std::vector<CommandDef>& AllCommands() {
  // 数据来源：2027 通信协议表 1-5（命令码 ID 一览）
  // 字段顺序：cmd_id, name, description, min_data_len, max_data_len, link, max_rate_hz, direction
  static const std::vector<CommandDef> kCommands = {
    {0x0001, "game_status", "比赛状态数据", 11, 11, Link::kRefereeSerial, 1.0F, "server->all"},
    {0x0002, "game_result", "比赛结果数据", 1, 1, Link::kRefereeSerial, 0.0F, "server->all"},
    {0x0003, "game_robot_hp", "机器人血量数据", 24, 24, Link::kRefereeSerial, 3.0F, "server->all"},
    {0x0101, "event_data", "场地事件数据", 8, 8, Link::kRefereeSerial, 1.0F, "server->ally_all"},
    {0x0104, "referee_warning", "裁判警告数据", 3, 3, Link::kRefereeSerial, 1.0F, "server->penalized"},
    {0x0105, "dart_info", "飞镖发射相关数据", 3, 3, Link::kRefereeSerial, 1.0F, "server->ally_all"},
    {0x0201, "robot_status", "机器人性能体系数据", 17, 17, Link::kRefereeSerial, 10.0F, "main_controller->robot"},
    {0x0202, "power_heat_data", "实时底盘缓冲能量和射击热量数据", 14, 14, Link::kRefereeSerial, 10.0F, "main_controller->robot"},
    {0x0203, "robot_position", "机器人位置数据", 12, 12, Link::kRefereeSerial, 1.0F, "main_controller->robot"},
    {0x0204, "robot_buff", "机器人增益数据", 7, 7, Link::kRefereeSerial, 3.0F, "server->robot"},
    {0x0206, "hurt_data", "伤害状态数据", 7, 7, Link::kRefereeSerial, 0.0F, "main_controller->robot"},
    {0x0207, "shoot_data", "实时射击数据", 7, 7, Link::kRefereeSerial, 0.0F, "main_controller->robot"},
    {0x0208, "projectile_allowance", "允许发弹量与剩余金币数", 8, 8, Link::kRefereeSerial, 10.0F, "server->ally_ground"},
    {0x0209, "rfid_status", "机器人 RFID 模块状态", 6, 6, Link::kRefereeSerial, 3.0F, "server->rfid_robot"},
    {0x020A, "dart_client_cmd", "飞镖选手端指令数据", 6, 6, Link::kRefereeSerial, 3.0F, "server->dart_robot"},
    {0x020B, "ground_robot_position", "地面机器人位置数据", 40, 40, Link::kRefereeSerial, 1.0F, "server->ally_sentry"},
    {0x020C, "radar_mark_data", "雷达标记进度数据", 2, 2, Link::kRefereeSerial, 1.0F, "server->ally_radar"},
    {0x020D, "sentry_info", "哨兵自主决策信息同步", 14, 14, Link::kRefereeSerial, 1.0F, "server->ally_sentry"},
    {0x020E, "radar_info", "雷达自主决策信息同步", 8, 8, Link::kRefereeSerial, 1.0F, "server->ally_radar"},
    {0x0301, "robot_interaction", "机器人交互数据（绘图/字符/自主决策/机间通信）", 6, 118, Link::kRefereeSerial, 30.0F, "ally->ally"},
    {0x0303, "map_command", "选手端小地图交互数据", 12, 12, Link::kRefereeSerial, 2.0F, "client->robot"},
    {0x0305, "map_robot_data", "选手端小地图接收雷达数据", 48, 48, Link::kRefereeSerial, 5.0F, "radar->server->ally_clients"},
    {0x0307, "map_path_data", "选手端小地图接收路径数据", 105, 105, Link::kRefereeSerial, 1.0F, "sentry->client"},
    {0x0308, "custom_info", "选手端小地图接收机器人数据", 34, 34, Link::kRefereeSerial, 3.0F, "ally_robot->ally_client"},
    {0x0310, "custom_terminal_rx", "机器人发送给自定义终端的数据", 300, 300, Link::kVideo, 50.0F, "robot->custom_terminal"},
    {0x0311, "custom_terminal_tx", "自定义终端发送给机器人的自定义指令", 60, 60, Link::kVideo, 75.0F, "custom_terminal->robot"},
    {0x0A01, "opponent_position", "对方机器人位置坐标", 24, 24, Link::kRadarWireless, 10.0F, "signal_source->radar"},
    {0x0A02, "opponent_hp", "对方机器人血量信息", 12, 12, Link::kRadarWireless, 10.0F, "signal_source->radar"},
    {0x0A03, "opponent_ammo", "对方机器人剩余发弹量信息", 10, 10, Link::kRadarWireless, 10.0F, "signal_source->radar"},
    {0x0A04, "opponent_macro_status", "对方队伍宏观状态信息", 12, 12, Link::kRadarWireless, 10.0F, "signal_source->radar"},
    {0x0A05, "opponent_buff", "对方各机器人当前增益效果", 47, 47, Link::kRadarWireless, 10.0F, "signal_source->radar"},
    {0x0A06, "opponent_wave_key", "对方干扰波密钥", 6, 6, Link::kRadarWireless, 10.0F, "signal_source->radar"},
  };
  return kCommands;
}

const CommandDef* FindCommand(uint16_t cmd_id) {
  for (const auto& def : AllCommands()) {
    if (def.cmd_id == cmd_id) {
      return &def;
    }
  }
  return nullptr;
}

uint16_t MaxDataLen(uint16_t cmd_id) {
  const CommandDef* def = FindCommand(cmd_id);
  if (def == nullptr) {
    return static_cast<uint16_t>(118);
  }
  return def->max_data_len;
}

}  // namespace rm27
