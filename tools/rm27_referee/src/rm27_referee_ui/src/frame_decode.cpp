#include "frame_decode.hpp"

#include <QChar>
#include <QStringList>

#include <cstdint>

#include "rm27_protocol/command_def.hpp"
#include "rm27_protocol/commands.hpp"
#include "rm27_protocol/ids.hpp"

namespace ui {
namespace {

QString Hex(uint32_t value, int width) {
  return QString("0x%1").arg(value, width, 16, QChar('0'));
}

QString IdText(uint16_t id) {
  return QString("%1 (%2)").arg(id).arg(Hex(id, 4));
}

const char* GameTypeName(uint8_t type) {
  switch (type) {
    case 1: return "超级对抗赛";
    case 2: return "高校单项赛";
    case 3: return "ICRA 高校人工智能挑战赛";
    case 4: return "联盟赛 3V3";
    case 5: return "联盟赛步兵对抗";
    default: return "未知";
  }
}

const char* GameProgressName(uint8_t progress) {
  switch (progress) {
    case 0: return "未开始比赛";
    case 1: return "准备阶段";
    case 2: return "十五秒自检阶段";
    case 3: return "五秒倒计时";
    case 4: return "比赛中";
    case 5: return "比赛结算中";
    default: return "未知";
  }
}

const char* MainStateName(uint8_t state) {
  switch (state) {
    case 0: return "存活";
    case 1: return "战亡";
    case 2: return "无敌但不虚弱";
    case 3: return "无敌且虚弱";
    default: return "未知";
  }
}

const char* PostureName(uint8_t posture) {
  switch (posture) {
    case 1: return "进攻";
    case 2: return "防御";
    case 3: return "移动";
    case 4: return "强化进攻";
    case 5: return "强化防御";
    case 6: return "强化移动";
    default: return "未知";
  }
}

const char* SlotName(int slot) {
  switch (slot) {
    case 0: return "重装";
    case 1: return "3号步兵";
    case 2: return "4号步兵";
    case 3: return "哨兵";
    default: return "未知";
  }
}

QString SubIdName(uint16_t sub_id) {
  switch (sub_id) {
    case rm27::kSubIdDeleteLayer: return "选手端删除图层";
    case rm27::kSubIdDrawOne: return "选手端绘制一个图形";
    case rm27::kSubIdDrawTwo: return "选手端绘制两个图形";
    case rm27::kSubIdDrawFive: return "选手端绘制五个图形";
    case rm27::kSubIdDrawSeven: return "选手端绘制七个图形";
    case rm27::kSubIdCharacter: return "选手端显示字符";
    case rm27::kSubIdSentryDecision: return "哨兵自主决策指令";
    case rm27::kSubIdRadarDecision: return "雷达自主决策指令";
    case rm27::kSubIdEnemyBuffForward: return "无敌/增益状态转发";
    default:
      if (sub_id >= rm27::kSubIdInterRobotMin && sub_id <= rm27::kSubIdInterRobotMax) {
        return "机器人之间通信";
      }
      return "未知子内容 ID";
  }
}

void AppendOpponentBuffFields(QStringList* lines, const rm27::OpponentBuffStatus& value);

void AppendInteraction(QStringList* lines, const uint8_t* data, size_t len) {
  rm27::InteractionHeader header;
  if (!rm27::UnpackInteractionHeader(data, len, &header)) {
    lines->append("0x0301 长度不足 6 字节，无法解析子头");
    return;
  }
  lines->append(
    QString("子内容: %1 (%2)   发送者: %3   接收者: %4")
      .arg(SubIdName(header.data_cmd_id))
      .arg(Hex(header.data_cmd_id, 4))
      .arg(IdText(header.sender_id))
      .arg(IdText(header.receiver_id)));

  const uint8_t* content = data + rm27::kInteractionHeaderLen;
  const size_t content_len = len - rm27::kInteractionHeaderLen;

  if (header.data_cmd_id == rm27::kSubIdSentryDecision) {
    rm27::SentryDecision cmd;
    if (!rm27::UnpackSentryDecision(content, content_len, &cmd)) {
      lines->append("0x0120 内容长度应为 4 字节");
      return;
    }
    lines->append(QString("确认复活: %1   确认兑换立即复活: %2")
      .arg(cmd.confirm_respawn ? "是" : "否").arg(cmd.confirm_instant_respawn ? "是" : "否"));
    lines->append(QString("请求兑换发弹量: %1   远程兑换发弹请求: %2   远程兑换血量请求: %3")
      .arg(cmd.requested_ammo).arg(cmd.remote_ammo_requests).arg(cmd.remote_hp_requests));
    lines->append(QString("姿态: %1 (%2)   确认激活能量机关: %3")
      .arg(cmd.posture).arg(PostureName(cmd.posture)).arg(cmd.activate_energy_rune ? "是" : "否"));
  } else if (header.data_cmd_id == rm27::kSubIdRadarDecision) {
    rm27::RadarDecision cmd;
    if (!rm27::UnpackRadarDecision(content, content_len, &cmd)) {
      lines->append("0x0121 内容长度应为 13 字节");
      return;
    }
    lines->append(QString("双倍易伤请求计数: %1   装甲加固请求计数: %2")
      .arg(cmd.radar_cmd).arg(cmd.armor_fortify_cmd));
    lines->append(QString("密钥指令: %1   密钥: %2")
      .arg(cmd.password_cmd)
      .arg(QString::fromLatin1(
        reinterpret_cast<const char*>(cmd.password), 6).trimmed()));
    lines->append(QString("加固圆心: (%1, %2) mm")
      .arg(cmd.fortify_center_x_mm).arg(cmd.fortify_center_y_mm));
  } else if (header.data_cmd_id == rm27::kSubIdEnemyBuffForward) {
    rm27::OpponentBuffStatus buff;
    if (!rm27::UnpackOpponentBuffStatus(content, content_len, &buff)) {
      lines->append("0x02A0 内容应为 47 字节的 0x0A05 原始数据");
      return;
    }
    lines->append("转发内容为 0x0A05 原始数据：");
    AppendOpponentBuffFields(lines, buff);
  } else {
    lines->append(QString("内容长度: %1 字节").arg(content_len));
  }
}

void AppendGameStatus(QStringList* lines, const uint8_t* data, size_t len) {
  rm27::GameStatus value;
  if (!rm27::UnpackGameStatus(data, len, &value)) {
    lines->append("0x0001 长度应为 11 字节");
    return;
  }
  lines->append(QString("比赛类型: %1 (%2)").arg(value.game_type).arg(GameTypeName(value.game_type)));
  lines->append(
    QString("比赛阶段: %1 (%2)").arg(value.game_progress).arg(GameProgressName(value.game_progress)));
  lines->append(QString("阶段剩余时间: %1 s").arg(value.stage_remain_time));
  lines->append(QString("NTP 时间戳: %1").arg(static_cast<qulonglong>(value.sync_time_stamp)));
}

void AppendGameRobotHp(QStringList* lines, const uint8_t* data, size_t len) {
  rm27::GameRobotHp value;
  if (!rm27::UnpackGameRobotHp(data, len, &value)) {
    lines->append("0x0003 长度应为 24 字节");
    return;
  }
  lines->append(QString("己方重装: %1   己方3号: %2   己方4号: %3   己方哨兵: %4")
    .arg(value.ally_heavy_hp).arg(value.ally_infantry3_hp)
    .arg(value.ally_infantry4_hp).arg(value.ally_sentry_hp));
  lines->append(QString("R前哨: %1   己方基地: %2   B前哨: %3   对方基地: %4")
    .arg(value.outpost_r_hp).arg(value.ally_base_hp)
    .arg(value.outpost_b_hp).arg(value.enemy_base_hp));
  lines->append(QString("伤害差: %1   己方控制度: %2   对方控制度: %3")
    .arg(value.damage_difference).arg(value.ally_control_degree).arg(value.enemy_control_degree));
}

void AppendRobotStatus(QStringList* lines, const uint8_t* data, size_t len) {
  rm27::RobotStatus value;
  if (!rm27::UnpackRobotStatus(data, len, &value)) {
    lines->append("0x0201 长度应为 17 字节");
    return;
  }
  lines->append(QString("机器人 ID: %1   等级: %2").arg(value.robot_id).arg(value.robot_level));
  lines->append(QString("血量: %1 / %2").arg(value.current_hp).arg(value.maximum_hp));
  lines->append(QString("冷却值: %1/s   热量上限: %2   底盘功率上限: %3")
    .arg(value.shooter_cooling_value).arg(value.heat_limit).arg(value.chassis_power_limit));
  lines->append(QString("弹速上限: %1 m/s").arg(value.bullet_speed_limit));
  lines->append(QString("电源输出 gimbal/chassis/shooter: %1/%2/%3")
    .arg(value.gimbal_output ? "24V" : "无")
    .arg(value.chassis_output ? "24V" : "无")
    .arg(value.shooter_output ? "24V" : "无"));
}

void AppendRadarMark(QStringList* lines, const uint8_t* data, size_t len) {
  rm27::RadarMarkData value;
  if (!rm27::UnpackRadarMarkData(data, len, &value)) {
    lines->append("0x020C 长度应为 2 字节");
    return;
  }
  lines->append(QString("对方易伤: 重装 %1  3号 %2  4号 %3  哨兵 %4")
    .arg(value.opponent_heavy ? "是" : "否")
    .arg(value.opponent_infantry3 ? "是" : "否")
    .arg(value.opponent_infantry4 ? "是" : "否")
    .arg(value.opponent_sentry ? "是" : "否"));
  lines->append(QString("己方特殊标识: 重装 %1  3号 %2  4号 %3  哨兵 %4")
    .arg(value.ally_heavy ? "是" : "否")
    .arg(value.ally_infantry3 ? "是" : "否")
    .arg(value.ally_infantry4 ? "是" : "否")
    .arg(value.ally_sentry ? "是" : "否"));
}

void AppendRadarInfo(QStringList* lines, const uint8_t* data, size_t len) {
  rm27::RadarInfo value;
  if (!rm27::UnpackRadarInfo(data, len, &value)) {
    lines->append("0x020E 长度应为 8 字节");
    return;
  }
  lines->append(QString("双倍易伤机会: %1   对方双倍易伤中: %2   己方加密等级: %3   可改密钥: %4")
    .arg(value.double_vulnerability_chances)
    .arg(value.opponent_double_vulnerable ? "是" : "否")
    .arg(value.own_encryption_level)
    .arg(value.can_change_password ? "是" : "否"));
  lines->append(QString("加固区域生效: %1   剩余加固机会: %2   圆心 (%3, %4) mm   半径 %5 mm")
    .arg(value.fortify_active ? "是" : "否")
    .arg(value.fortify_chances)
    .arg(value.fortify_center_x_mm).arg(value.fortify_center_y_mm)
    .arg(value.fortify_radius_mm));
}

void AppendMapCommand(QStringList* lines, const uint8_t* data, size_t len) {
  rm27::MapCommand value;
  if (!rm27::UnpackMapCommand(data, len, &value)) {
    lines->append("0x0303 长度应为 12 字节");
    return;
  }
  lines->append(QString("目标坐标: (%1, %2) m").arg(value.target_position_x_m).arg(value.target_position_y_m));
  lines->append(QString("键盘键值: %1   对方机器人 ID: %2   信息来源: %3")
    .arg(Hex(value.cmd_keyboard, 2))
    .arg(value.target_robot_id)
    .arg(IdText(value.cmd_source)));
}

void AppendMapRobotData(QStringList* lines, const uint8_t* data, size_t len) {
  rm27::MapRobotData value;
  if (!rm27::UnpackMapRobotData(data, len, &value)) {
    lines->append("0x0305 长度应为 48 字节");
    return;
  }
  for (int slot = 0; slot < rm27::kSlotCount; ++slot) {
    const auto& opp = value.opponent[slot];
    const auto& ally = value.ally[slot];
    lines->append(QString("%1  对方: (%2, %3) cm   己方: (%4, %5) cm")
      .arg(SlotName(slot))
      .arg(opp.x_cm).arg(opp.y_cm)
      .arg(ally.x_cm).arg(ally.y_cm));
  }
  lines->append("提示: (0,0) 表示该机器人坐标未发送");
}

void AppendCustomInfo(QStringList* lines, const uint8_t* data, size_t len) {
  rm27::CustomInfo value;
  if (!rm27::UnpackCustomInfo(data, len, &value)) {
    lines->append("0x0308 长度应为 34 字节");
    return;
  }
  lines->append(QString("发送者: %1   接收者: %2")
    .arg(IdText(value.sender_id)).arg(IdText(value.receiver_id)));
  lines->append("字符数据: 30 字节，utf-16 编码");
}

void AppendOpponentBuff(QStringList* lines, const uint8_t* data, size_t len) {
  rm27::OpponentBuffStatus value;
  if (!rm27::UnpackOpponentBuffStatus(data, len, &value)) {
    lines->append("0x0A05 长度应为 47 字节");
    return;
  }
  AppendOpponentBuffFields(lines, value);
}

void AppendOpponentBuffFields(QStringList* lines, const rm27::OpponentBuffStatus& value) {
  for (int slot = 0; slot < rm27::kSlotCount; ++slot) {
    const auto& b = value.buff[slot];
    lines->append(
      QString("%1  状态: %2   回血 %3%%   冷却 +%4/s   防御 %5%%   负防御 %6%%   攻击 %7%%")
        .arg(SlotName(slot))
        .arg(MainStateName(static_cast<uint8_t>(value.main_state[slot])))
        .arg(b.health_regen_percent).arg(b.cooling_boost)
        .arg(b.defense_boost_percent).arg(b.defense_debuff_percent)
        .arg(b.attack_boost_percent));
  }
  lines->append(QString("对方哨兵姿态: %1 (%2)")
    .arg(value.sentry_posture).arg(PostureName(value.sentry_posture)));
  lines->append(QString("对方加固区域: 圆心 (%1, %2) mm   半径 %3 mm")
    .arg(value.fortify_center_x_mm).arg(value.fortify_center_y_mm).arg(value.fortify_radius_mm));
}

}  // namespace

QString LinkText(uint8_t link) {
  switch (link) {
    case 0: return "常规串口";
    case 1: return "雷达无线";
    case 2: return "图传";
    default: return "未知链路";
  }
}

QString CommandText(uint16_t cmd_id) {
  const rm27::CommandDef* def = rm27::FindCommand(cmd_id);
  if (def == nullptr) {
    return Hex(cmd_id, 4) + " 未知命令";
  }
  return Hex(cmd_id, 4) + " " + QString::fromLatin1(def->name);
}

QString DescribeFrame(const FrameView& frame) {
  const auto* data = reinterpret_cast<const uint8_t*>(frame.data.constData());
  const size_t len = static_cast<size_t>(frame.data.size());
  const rm27::CommandDef* def = rm27::FindCommand(frame.cmd_id);

  QStringList lines;
  lines << QString("命令: %1  %2")
             .arg(CommandText(frame.cmd_id))
             .arg(def != nullptr ? QString::fromUtf8(def->description) : QString("未注册"));
  lines << QString("方向: %1   链路: %2   seq: %3   data_len: %4 / %5   CRC: %6")
             .arg(frame.direction == 0 ? "RX" : "TX")
             .arg(LinkText(frame.link))
             .arg(frame.seq)
             .arg(frame.data_len)
             .arg(118)
             .arg(frame.crc_ok ? "OK" : "FAIL");
  if (frame.sender_id != 0 || frame.receiver_id != 0) {
    lines << QString("发送者: %1   接收者: %2")
               .arg(IdText(frame.sender_id)).arg(IdText(frame.receiver_id));
  }
  if (def != nullptr && def->max_data_len != 0) {
    lines << QString("协议规定 data 长度: %1%2 字节")
               .arg(def->min_data_len == def->max_data_len ? "" : "≥")
               .arg(def->max_data_len);
  }
  lines << "";

  if (len == 0) {
    lines << "（空数据段）";
  } else {
    switch (frame.cmd_id) {
      case 0x0001: AppendGameStatus(&lines, data, len); break;
      case 0x0003: AppendGameRobotHp(&lines, data, len); break;
      case 0x0201: AppendRobotStatus(&lines, data, len); break;
      case 0x020C: AppendRadarMark(&lines, data, len); break;
      case 0x020E: AppendRadarInfo(&lines, data, len); break;
      case 0x0301: AppendInteraction(&lines, data, len); break;
      case 0x0303: AppendMapCommand(&lines, data, len); break;
      case 0x0305: AppendMapRobotData(&lines, data, len); break;
      case 0x0308: AppendCustomInfo(&lines, data, len); break;
      case 0x0A05: AppendOpponentBuff(&lines, data, len); break;
      default:
        lines << "该命令暂未实现结构化解析，见下方原始字节";
        break;
    }
  }

  lines << "" << "原始字节:" << HexDump(frame.data);
  return lines.join('\n');
}

QString HexDump(const QByteArray& data) {
  QString out;
  for (int i = 0; i < data.size(); i += 16) {
    out += QString("%1  ").arg(i, 4, 16, QChar('0'));
    for (int j = 0; j < 16; ++j) {
      if (i + j < data.size()) {
        out += QString("%1 ").arg(static_cast<uint>(static_cast<uint8_t>(data.at(i + j))), 2, 16, QChar('0'));
      } else {
        out += "   ";
      }
    }
    out += " ";
    for (int j = 0; j < 16 && i + j < data.size(); ++j) {
      const char c = data.at(i + j);
      out += (c >= 32 && c < 127) ? QChar(c) : QChar('.');
    }
    out += '\n';
  }
  return out;
}

}  // namespace ui
