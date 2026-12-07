#include "rm27_protocol/commands.hpp"

#include <cstring>

namespace rm27 {
namespace {

constexpr size_t kGameStatusLen = 11;
constexpr size_t kGameResultLen = 1;
constexpr size_t kGameRobotHpLen = 24;
constexpr size_t kRobotStatusLen = 17;
constexpr size_t kRadarMarkDataLen = 2;
constexpr size_t kRadarInfoLen = 8;
constexpr size_t kSentryDecisionLen = 4;
constexpr size_t kRadarDecisionLen = 13;
constexpr size_t kMapCommandLen = 12;
constexpr size_t kMapRobotDataLen = 48;
constexpr size_t kCustomInfoLen = 34;
constexpr size_t kOpponentBuffStatusLen = 47;
// 2027 协议 0x0A05：偏移 7~13 为保留位（2026 为工程机器人），各兵种增益块不连续，
// 必须按绝对偏移读写，不能用 slot * 7。
constexpr size_t kOpponentBuffBase[4] = {0, 14, 21, 28};  // 重装 / 3号步兵 / 4号步兵 / 哨兵
constexpr size_t kOpponentPositionLen = 24;
constexpr size_t kOpponentHpLen = 12;
constexpr size_t kOpponentAmmoLen = 10;
constexpr size_t kOpponentMacroStatusLen = 12;
constexpr size_t kOpponentWaveKeyLen = 6;

void SetError(std::string* error, const std::string& message) {
  if (error != nullptr) {
    *error = message;
  }
}

bool CheckLen(
  const char* name, size_t len, size_t expected, std::string* error) {
  if (len != expected) {
    SetError(
      error, std::string(name) + " expects " + std::to_string(expected) +
      " bytes, got " + std::to_string(len));
    return false;
  }
  return true;
}

bool CheckRange(
  const char* name, size_t len, size_t min_len, size_t max_len,
  std::string* error) {
  if (len < min_len || len > max_len) {
    SetError(
      error, std::string(name) + " expects " + std::to_string(min_len) + "~" +
      std::to_string(max_len) + " bytes, got " + std::to_string(len));
    return false;
  }
  return true;
}

void PutU8(std::vector<uint8_t>* out, size_t offset, uint8_t value) {
  (*out)[offset] = value;
}

void PutU16(std::vector<uint8_t>* out, size_t offset, uint16_t value) {
  (*out)[offset] = static_cast<uint8_t>(value & 0xFFU);
  (*out)[offset + 1] = static_cast<uint8_t>((value >> 8U) & 0xFFU);
}

void PutI16(std::vector<uint8_t>* out, size_t offset, int16_t value) {
  PutU16(out, offset, static_cast<uint16_t>(value));
}

void PutU32(std::vector<uint8_t>* out, size_t offset, uint32_t value) {
  for (size_t i = 0; i < 4; ++i) {
    (*out)[offset + i] = static_cast<uint8_t>((value >> (8U * i)) & 0xFFU);
  }
}

void PutU64(std::vector<uint8_t>* out, size_t offset, uint64_t value) {
  for (size_t i = 0; i < 8; ++i) {
    (*out)[offset + i] = static_cast<uint8_t>((value >> (8U * i)) & 0xFFU);
  }
}

void PutF32(std::vector<uint8_t>* out, size_t offset, float value) {
  uint32_t raw = 0;
  static_assert(sizeof(raw) == sizeof(value), "float must be 4 bytes");
  std::memcpy(&raw, &value, sizeof(raw));
  PutU32(out, offset, raw);
}

uint8_t GetU8(const uint8_t* data, size_t offset) { return data[offset]; }

uint16_t GetU16(const uint8_t* data, size_t offset) {
  return static_cast<uint16_t>(
    static_cast<uint16_t>(data[offset]) |
    (static_cast<uint16_t>(data[offset + 1]) << 8U));
}

int16_t GetI16(const uint8_t* data, size_t offset) {
  return static_cast<int16_t>(GetU16(data, offset));
}

uint32_t GetU32(const uint8_t* data, size_t offset) {
  uint32_t value = 0;
  for (size_t i = 0; i < 4; ++i) {
    value |= static_cast<uint32_t>(data[offset + i]) << (8U * i);
  }
  return value;
}

uint64_t GetU64(const uint8_t* data, size_t offset) {
  uint64_t value = 0;
  for (size_t i = 0; i < 8; ++i) {
    value |= static_cast<uint64_t>(data[offset + i]) << (8U * i);
  }
  return value;
}

float GetF32(const uint8_t* data, size_t offset) {
  const uint32_t raw = GetU32(data, offset);
  float value = 0.0F;
  std::memcpy(&value, &raw, sizeof(value));
  return value;
}

}  // namespace

// ---------------- 0x0001 ----------------
bool PackGameStatus(const GameStatus& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  out->assign(kGameStatusLen, 0);
  PutU8(out, 0, static_cast<uint8_t>((value.game_type & 0x0FU) | ((value.game_progress & 0x0FU) << 4U)));
  PutU16(out, 1, value.stage_remain_time);
  PutU64(out, 3, value.sync_time_stamp);
  return true;
}

bool UnpackGameStatus(const uint8_t* data, size_t len, GameStatus* value, std::string* error) {
  if (data == nullptr || value == nullptr) {
    SetError(error, "data or value is null");
    return false;
  }
  if (!CheckLen("0x0001 game_status", len, kGameStatusLen, error)) {
    return false;
  }
  value->game_type = static_cast<uint8_t>(data[0] & 0x0FU);
  value->game_progress = static_cast<uint8_t>((data[0] >> 4U) & 0x0FU);
  value->stage_remain_time = GetU16(data, 1);
  value->sync_time_stamp = GetU64(data, 3);
  return true;
}

// ---------------- 0x0002 ----------------
bool PackGameResult(const GameResult& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  out->assign(kGameResultLen, 0);
  PutU8(out, 0, value.winner);
  return true;
}

bool UnpackGameResult(const uint8_t* data, size_t len, GameResult* value, std::string* error) {
  if (data == nullptr || value == nullptr) {
    SetError(error, "data or value is null");
    return false;
  }
  if (!CheckLen("0x0002 game_result", len, kGameResultLen, error)) {
    return false;
  }
  value->winner = GetU8(data, 0);
  return true;
}

// ---------------- 0x0003 ----------------
bool PackGameRobotHp(const GameRobotHp& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  out->assign(kGameRobotHpLen, 0);
  PutU16(out, 0, value.ally_heavy_hp);
  // 偏移 2 为保留位，保持 0
  PutU16(out, 4, value.ally_infantry3_hp);
  PutU16(out, 6, value.ally_infantry4_hp);
  PutI16(out, 8, value.damage_difference);
  PutU16(out, 10, value.ally_sentry_hp);
  PutU16(out, 12, value.outpost_r_hp);
  PutU16(out, 14, value.ally_base_hp);
  PutU16(out, 16, value.outpost_b_hp);
  PutU16(out, 18, value.enemy_base_hp);
  PutU16(out, 20, value.ally_control_degree);
  PutU16(out, 22, value.enemy_control_degree);
  return true;
}

bool UnpackGameRobotHp(const uint8_t* data, size_t len, GameRobotHp* value, std::string* error) {
  if (data == nullptr || value == nullptr) {
    SetError(error, "data or value is null");
    return false;
  }
  if (!CheckLen("0x0003 game_robot_hp", len, kGameRobotHpLen, error)) {
    return false;
  }
  value->ally_heavy_hp = GetU16(data, 0);
  value->ally_infantry3_hp = GetU16(data, 4);
  value->ally_infantry4_hp = GetU16(data, 6);
  value->damage_difference = GetI16(data, 8);
  value->ally_sentry_hp = GetU16(data, 10);
  value->outpost_r_hp = GetU16(data, 12);
  value->ally_base_hp = GetU16(data, 14);
  value->outpost_b_hp = GetU16(data, 16);
  value->enemy_base_hp = GetU16(data, 18);
  value->ally_control_degree = GetU16(data, 20);
  value->enemy_control_degree = GetU16(data, 22);
  return true;
}

// ---------------- 0x0201 ----------------
bool PackRobotStatus(const RobotStatus& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  out->assign(kRobotStatusLen, 0);
  PutU8(out, 0, value.robot_id);
  PutU8(out, 1, value.robot_level);
  PutU16(out, 2, value.current_hp);
  PutU16(out, 4, value.maximum_hp);
  PutU16(out, 6, value.shooter_cooling_value);
  PutU16(out, 8, value.heat_limit);
  PutU16(out, 10, value.chassis_power_limit);
  PutF32(out, 12, value.bullet_speed_limit);
  uint8_t power_management = 0;
  if (value.gimbal_output) {
    power_management |= 0x01U;
  }
  if (value.chassis_output) {
    power_management |= 0x02U;
  }
  if (value.shooter_output) {
    power_management |= 0x04U;
  }
  PutU8(out, 16, power_management);
  return true;
}

bool UnpackRobotStatus(const uint8_t* data, size_t len, RobotStatus* value, std::string* error) {
  if (data == nullptr || value == nullptr) {
    SetError(error, "data or value is null");
    return false;
  }
  if (!CheckLen("0x0201 robot_status", len, kRobotStatusLen, error)) {
    return false;
  }
  value->robot_id = GetU8(data, 0);
  value->robot_level = GetU8(data, 1);
  value->current_hp = GetU16(data, 2);
  value->maximum_hp = GetU16(data, 4);
  value->shooter_cooling_value = GetU16(data, 6);
  value->heat_limit = GetU16(data, 8);
  value->chassis_power_limit = GetU16(data, 10);
  value->bullet_speed_limit = GetF32(data, 12);
  const uint8_t power_management = GetU8(data, 16);
  value->gimbal_output = (power_management & 0x01U) != 0U;
  value->chassis_output = (power_management & 0x02U) != 0U;
  value->shooter_output = (power_management & 0x04U) != 0U;
  return true;
}

// ---------------- 0x020C ----------------
bool PackRadarMarkData(const RadarMarkData& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  uint16_t raw = 0;
  raw |= value.opponent_heavy ? (1U << 0U) : 0U;
  raw |= value.opponent_infantry3 ? (1U << 2U) : 0U;
  raw |= value.opponent_infantry4 ? (1U << 3U) : 0U;
  raw |= value.opponent_sentry ? (1U << 5U) : 0U;
  raw |= value.ally_heavy ? (1U << 6U) : 0U;
  raw |= value.ally_infantry3 ? (1U << 8U) : 0U;
  raw |= value.ally_infantry4 ? (1U << 9U) : 0U;
  raw |= value.ally_sentry ? (1U << 11U) : 0U;
  out->assign(kRadarMarkDataLen, 0);
  PutU16(out, 0, raw);
  return true;
}

bool UnpackRadarMarkData(const uint8_t* data, size_t len, RadarMarkData* value, std::string* error) {
  if (data == nullptr || value == nullptr) {
    SetError(error, "data or value is null");
    return false;
  }
  if (!CheckLen("0x020C radar_mark_data", len, kRadarMarkDataLen, error)) {
    return false;
  }
  const uint16_t raw = GetU16(data, 0);
  value->opponent_heavy = (raw & (1U << 0U)) != 0U;
  value->opponent_infantry3 = (raw & (1U << 2U)) != 0U;
  value->opponent_infantry4 = (raw & (1U << 3U)) != 0U;
  value->opponent_sentry = (raw & (1U << 5U)) != 0U;
  value->ally_heavy = (raw & (1U << 6U)) != 0U;
  value->ally_infantry3 = (raw & (1U << 8U)) != 0U;
  value->ally_infantry4 = (raw & (1U << 9U)) != 0U;
  value->ally_sentry = (raw & (1U << 11U)) != 0U;
  return true;
}

// ---------------- 0x020E ----------------
bool PackRadarInfo(const RadarInfo& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  out->assign(kRadarInfoLen, 0);
  uint8_t info = 0;
  info |= static_cast<uint8_t>(value.double_vulnerability_chances & 0x03U);
  if (value.opponent_double_vulnerable) {
    info |= 0x04U;
  }
  info |= static_cast<uint8_t>((value.own_encryption_level & 0x03U) << 3U);
  if (value.can_change_password) {
    info |= 0x20U;
  }
  uint8_t info2 = 0;
  if (value.fortify_active) {
    info2 |= 0x01U;
  }
  info2 |= static_cast<uint8_t>((value.fortify_chances & 0x07U) << 1U);
  PutU8(out, 0, info);
  PutU8(out, 1, info2);
  PutU16(out, 2, value.fortify_center_x_mm);
  PutU16(out, 4, value.fortify_center_y_mm);
  PutU16(out, 6, value.fortify_radius_mm);
  return true;
}

bool UnpackRadarInfo(const uint8_t* data, size_t len, RadarInfo* value, std::string* error) {
  if (data == nullptr || value == nullptr) {
    SetError(error, "data or value is null");
    return false;
  }
  if (!CheckLen("0x020E radar_info", len, kRadarInfoLen, error)) {
    return false;
  }
  const uint8_t info = GetU8(data, 0);
  const uint8_t info2 = GetU8(data, 1);
  value->double_vulnerability_chances = static_cast<uint8_t>(info & 0x03U);
  value->opponent_double_vulnerable = (info & 0x04U) != 0U;
  value->own_encryption_level = static_cast<uint8_t>((info >> 3U) & 0x03U);
  value->can_change_password = (info & 0x20U) != 0U;
  value->fortify_active = (info2 & 0x01U) != 0U;
  value->fortify_chances = static_cast<uint8_t>((info2 >> 1U) & 0x07U);
  value->fortify_center_x_mm = GetU16(data, 2);
  value->fortify_center_y_mm = GetU16(data, 4);
  value->fortify_radius_mm = GetU16(data, 6);
  return true;
}

// ---------------- 0x0301 ----------------
bool PackInteraction(
  const InteractionHeader& header, const uint8_t* content, size_t content_len,
  std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  constexpr size_t kMaxContentLen = kInteractionMaxDataLen - kInteractionHeaderLen;  // 112
  if (content_len > kMaxContentLen) {
    SetError(
      error, "0x0301 content_len " + std::to_string(content_len) +
      " exceeds limit " + std::to_string(kMaxContentLen));
    return false;
  }
  if (content_len > 0 && content == nullptr) {
    SetError(error, "content is null but content_len > 0");
    return false;
  }
  out->assign(kInteractionHeaderLen + content_len, 0);
  PutU16(out, 0, header.data_cmd_id);
  PutU16(out, 2, header.sender_id);
  PutU16(out, 4, header.receiver_id);
  if (content_len > 0) {
    std::memcpy(out->data() + kInteractionHeaderLen, content, content_len);
  }
  return true;
}

bool UnpackInteractionHeader(
  const uint8_t* data, size_t len, InteractionHeader* header, std::string* error) {
  if (data == nullptr || header == nullptr) {
    SetError(error, "data or header is null");
    return false;
  }
  if (!CheckRange("0x0301 robot_interaction", len, kInteractionHeaderLen, kInteractionMaxDataLen, error)) {
    return false;
  }
  header->data_cmd_id = GetU16(data, 0);
  header->sender_id = GetU16(data, 2);
  header->receiver_id = GetU16(data, 4);
  return true;
}

namespace {

constexpr uint16_t kInteractionMaxContentLen =
  static_cast<uint16_t>(kInteractionMaxDataLen - kInteractionHeaderLen);  // 112

const SubIdSpec kSubIdSpecs[] = {
  {kSubIdDeleteLayer, "delete_layer", 2, 2},
  {kSubIdDrawOne, "draw_one", 15, 15},
  {kSubIdDrawTwo, "draw_two", 30, 30},
  {kSubIdDrawFive, "draw_five", 75, 75},
  {kSubIdDrawSeven, "draw_seven", 105, 105},
  {kSubIdCharacter, "character", 45, 45},
  {kSubIdSentryDecision, "sentry_decision", 4, 4},
  {kSubIdRadarDecision, "radar_decision", 13, 13},
  {kSubIdEnemyBuffForward, "enemy_buff_forward", 47, 47},
};

}  // namespace

const SubIdSpec* FindSubIdSpec(uint16_t sub_id) {
  for (const auto& spec : kSubIdSpecs) {
    if (spec.sub_id == sub_id) {
      return &spec;
    }
  }
  // 0x0200~0x02FF 为机器人之间通信，长度由调用方约定
  if (sub_id >= kSubIdInterRobotMin && sub_id <= kSubIdInterRobotMax) {
    static const SubIdSpec kInterRobot{
      kSubIdInterRobotMin, "inter_robot", 0, kInteractionMaxContentLen};
    return &kInterRobot;
  }
  return nullptr;
}

bool InteractionContentLen(uint16_t sub_id, size_t* min_len, size_t* max_len) {
  const SubIdSpec* spec = FindSubIdSpec(sub_id);
  if (spec == nullptr) {
    return false;
  }
  if (min_len != nullptr) {
    *min_len = spec->min_content_len;
  }
  if (max_len != nullptr) {
    *max_len = spec->max_content_len;
  }
  return true;
}

bool PackInteractionSubId(
  uint16_t sub_id, const InteractionHeader& header,
  const uint8_t* content, size_t content_len,
  std::vector<uint8_t>* out, std::string* error) {
  const SubIdSpec* spec = FindSubIdSpec(sub_id);
  if (spec == nullptr) {
    SetError(error, "未知子内容 ID 0x" + std::to_string(sub_id));
    return false;
  }
  if (content_len < spec->min_content_len || content_len > spec->max_content_len) {
    SetError(
      error, "子 ID 0x" + std::to_string(sub_id) + " 内容长度 " +
      std::to_string(content_len) + " 不在范围 " +
      std::to_string(spec->min_content_len) + "~" +
      std::to_string(spec->max_content_len) + " 字节内");
    return false;
  }
  return PackInteraction(header, content, content_len, out, error);
}


bool PackSentryDecision(const SentryDecision& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  uint32_t raw = 0;
  raw |= value.confirm_respawn ? (1U << 0U) : 0U;
  raw |= value.confirm_instant_respawn ? (1U << 1U) : 0U;
  raw |= (static_cast<uint32_t>(value.requested_ammo) & 0x7FFU) << 2U;
  raw |= (static_cast<uint32_t>(value.remote_ammo_requests) & 0x0FU) << 13U;
  raw |= (static_cast<uint32_t>(value.remote_hp_requests) & 0x0FU) << 17U;
  raw |= (static_cast<uint32_t>(value.posture) & 0x07U) << 21U;
  raw |= value.activate_energy_rune ? (1U << 24U) : 0U;
  out->assign(kSentryDecisionLen, 0);
  PutU32(out, 0, raw);
  return true;
}

bool UnpackSentryDecision(
  const uint8_t* content, size_t len, SentryDecision* value, std::string* error) {
  if (content == nullptr || value == nullptr) {
    SetError(error, "content or value is null");
    return false;
  }
  if (!CheckLen("0x0120 sentry_decision", len, kSentryDecisionLen, error)) {
    return false;
  }
  const uint32_t raw = GetU32(content, 0);
  value->confirm_respawn = (raw & (1U << 0U)) != 0U;
  value->confirm_instant_respawn = (raw & (1U << 1U)) != 0U;
  value->requested_ammo = static_cast<uint16_t>((raw >> 2U) & 0x7FFU);
  value->remote_ammo_requests = static_cast<uint8_t>((raw >> 13U) & 0x0FU);
  value->remote_hp_requests = static_cast<uint8_t>((raw >> 17U) & 0x0FU);
  value->posture = static_cast<uint8_t>((raw >> 21U) & 0x07U);
  value->activate_energy_rune = (raw & (1U << 24U)) != 0U;
  return true;
}

bool PackRadarDecision(const RadarDecision& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  out->assign(kRadarDecisionLen, 0);
  PutU8(out, 0, value.radar_cmd);
  PutU8(out, 1, value.password_cmd);
  std::memcpy(out->data() + 2, value.password, 6);
  PutU8(out, 8, value.armor_fortify_cmd);
  PutU16(out, 9, value.fortify_center_x_mm);
  PutU16(out, 11, value.fortify_center_y_mm);
  return true;
}

bool UnpackRadarDecision(
  const uint8_t* content, size_t len, RadarDecision* value, std::string* error) {
  if (content == nullptr || value == nullptr) {
    SetError(error, "content or value is null");
    return false;
  }
  if (!CheckLen("0x0121 radar_decision", len, kRadarDecisionLen, error)) {
    return false;
  }
  value->radar_cmd = GetU8(content, 0);
  value->password_cmd = GetU8(content, 1);
  std::memcpy(value->password, content + 2, 6);
  value->armor_fortify_cmd = GetU8(content, 8);
  value->fortify_center_x_mm = GetU16(content, 9);
  value->fortify_center_y_mm = GetU16(content, 11);
  return true;
}

// ---------------- 0x0303 ----------------
bool PackMapCommand(const MapCommand& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  out->assign(kMapCommandLen, 0);
  PutF32(out, 0, value.target_position_x_m);
  PutF32(out, 4, value.target_position_y_m);
  PutU8(out, 8, value.cmd_keyboard);
  PutU8(out, 9, value.target_robot_id);
  PutU16(out, 10, value.cmd_source);
  return true;
}

bool UnpackMapCommand(const uint8_t* data, size_t len, MapCommand* value, std::string* error) {
  if (data == nullptr || value == nullptr) {
    SetError(error, "data or value is null");
    return false;
  }
  if (!CheckLen("0x0303 map_command", len, kMapCommandLen, error)) {
    return false;
  }
  value->target_position_x_m = GetF32(data, 0);
  value->target_position_y_m = GetF32(data, 4);
  value->cmd_keyboard = GetU8(data, 8);
  value->target_robot_id = GetU8(data, 9);
  value->cmd_source = GetU16(data, 10);
  return true;
}

// ---------------- 0x0305 ----------------
bool PackMapRobotData(const MapRobotData& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  // 槽位 -> 偏移：重装 0，3 号 8，4 号 12，哨兵 20；己方整体偏移 +24
  static const size_t kOpponentOffsets[4] = {0, 8, 12, 20};
  static const size_t kAllyOffsets[4] = {24, 32, 36, 44};
  out->assign(kMapRobotDataLen, 0);
  for (int slot = 0; slot < 4; ++slot) {
    PutU16(out, kOpponentOffsets[slot], value.opponent[slot].x_cm);
    PutU16(out, kOpponentOffsets[slot] + 2, value.opponent[slot].y_cm);
    PutU16(out, kAllyOffsets[slot], value.ally[slot].x_cm);
    PutU16(out, kAllyOffsets[slot] + 2, value.ally[slot].y_cm);
  }
  return true;
}

bool UnpackMapRobotData(const uint8_t* data, size_t len, MapRobotData* value, std::string* error) {
  if (data == nullptr || value == nullptr) {
    SetError(error, "data or value is null");
    return false;
  }
  if (!CheckLen("0x0305 map_robot_data", len, kMapRobotDataLen, error)) {
    return false;
  }
  static const size_t kOpponentOffsets[4] = {0, 8, 12, 20};
  static const size_t kAllyOffsets[4] = {24, 32, 36, 44};
  for (int slot = 0; slot < 4; ++slot) {
    value->opponent[slot].x_cm = GetU16(data, kOpponentOffsets[slot]);
    value->opponent[slot].y_cm = GetU16(data, kOpponentOffsets[slot] + 2);
    value->ally[slot].x_cm = GetU16(data, kAllyOffsets[slot]);
    value->ally[slot].y_cm = GetU16(data, kAllyOffsets[slot] + 2);
  }
  return true;
}

// ---------------- 0x0308 ----------------
bool PackCustomInfo(const CustomInfo& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  out->assign(kCustomInfoLen, 0);
  PutU16(out, 0, value.sender_id);
  PutU16(out, 2, value.receiver_id);
  std::memcpy(out->data() + 4, value.user_data, 30);
  return true;
}

bool UnpackCustomInfo(const uint8_t* data, size_t len, CustomInfo* value, std::string* error) {
  if (data == nullptr || value == nullptr) {
    SetError(error, "data or value is null");
    return false;
  }
  if (!CheckLen("0x0308 custom_info", len, kCustomInfoLen, error)) {
    return false;
  }
  value->sender_id = GetU16(data, 0);
  value->receiver_id = GetU16(data, 2);
  std::memcpy(value->user_data, data + 4, 30);
  return true;
}

// ---------------- 0x0A05 ----------------
bool PackOpponentBuffStatus(
  const OpponentBuffStatus& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  out->assign(kOpponentBuffStatusLen, 0);
  // 每台机器人 7 字节：回血(1) + 冷却(2) + 防御(1) + 负防御(1) + 攻击(2)
  for (int slot = 0; slot < 4; ++slot) {
    const size_t base = kOpponentBuffBase[slot];
    PutU8(out, base + 0, value.buff[slot].health_regen_percent);
    PutU16(out, base + 1, value.buff[slot].cooling_boost);
    PutU8(out, base + 3, value.buff[slot].defense_boost_percent);
    PutU8(out, base + 4, value.buff[slot].defense_debuff_percent);
    PutU16(out, base + 5, value.buff[slot].attack_boost_percent);
  }
  PutU8(out, 35, value.sentry_posture);
  PutU8(out, 36, static_cast<uint8_t>(value.main_state[0]));  // 对方重装
  // 偏移 37 为保留位
  PutU8(out, 38, static_cast<uint8_t>(value.main_state[1]));  // 对方 3 号步兵
  PutU8(out, 39, static_cast<uint8_t>(value.main_state[2]));  // 对方 4 号步兵
  PutU8(out, 40, static_cast<uint8_t>(value.main_state[3]));  // 对方哨兵
  PutU16(out, 41, value.fortify_center_x_mm);
  PutU16(out, 43, value.fortify_center_y_mm);
  PutU16(out, 45, value.fortify_radius_mm);
  return true;
}

bool UnpackOpponentBuffStatus(
  const uint8_t* data, size_t len, OpponentBuffStatus* value, std::string* error) {
  if (data == nullptr || value == nullptr) {
    SetError(error, "data or value is null");
    return false;
  }
  if (!CheckLen("0x0A05 opponent_buff", len, kOpponentBuffStatusLen, error)) {
    return false;
  }
  for (int slot = 0; slot < 4; ++slot) {
    const size_t base = kOpponentBuffBase[slot];
    value->buff[slot].health_regen_percent = GetU8(data, base + 0);
    value->buff[slot].cooling_boost = GetU16(data, base + 1);
    value->buff[slot].defense_boost_percent = GetU8(data, base + 3);
    value->buff[slot].defense_debuff_percent = GetU8(data, base + 4);
    value->buff[slot].attack_boost_percent = GetU16(data, base + 5);
  }
  value->sentry_posture = GetU8(data, 35);
  value->main_state[0] = static_cast<MainState>(GetU8(data, 36));
  value->main_state[1] = static_cast<MainState>(GetU8(data, 38));
  value->main_state[2] = static_cast<MainState>(GetU8(data, 39));
  value->main_state[3] = static_cast<MainState>(GetU8(data, 40));
  value->fortify_center_x_mm = GetU16(data, 41);
  value->fortify_center_y_mm = GetU16(data, 43);
  value->fortify_radius_mm = GetU16(data, 45);
  return true;
}

// ---------------- 0x0A01 ----------------
bool PackOpponentPosition(
  const OpponentPosition& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  // 槽位 -> 偏移：重装 0，3 号 8，4 号 12，哨兵 20；偏移 4/6 与 16/18 为保留位
  static const size_t kOffsets[4] = {0, 8, 12, 20};
  out->assign(kOpponentPositionLen, 0);
  for (int slot = 0; slot < 4; ++slot) {
    PutU16(out, kOffsets[slot], value.opponent[slot].x_cm);
    PutU16(out, kOffsets[slot] + 2, value.opponent[slot].y_cm);
  }
  return true;
}

bool UnpackOpponentPosition(
  const uint8_t* data, size_t len, OpponentPosition* value, std::string* error) {
  if (data == nullptr || value == nullptr) {
    SetError(error, "data or value is null");
    return false;
  }
  if (!CheckLen("0x0A01 opponent_position", len, kOpponentPositionLen, error)) {
    return false;
  }
  static const size_t kOffsets[4] = {0, 8, 12, 20};
  for (int slot = 0; slot < 4; ++slot) {
    value->opponent[slot].x_cm = GetU16(data, kOffsets[slot]);
    value->opponent[slot].y_cm = GetU16(data, kOffsets[slot] + 2);
  }
  return true;
}

// ---------------- 0x0A02 ----------------
bool PackOpponentHp(
  const OpponentHp& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  // 槽位 -> 偏移：重装 0，3 号 4，4 号 6，哨兵 10；偏移 2 与 8 为保留位
  static const size_t kOffsets[4] = {0, 4, 6, 10};
  out->assign(kOpponentHpLen, 0);
  for (int slot = 0; slot < 4; ++slot) {
    PutU16(out, kOffsets[slot], value.hp[slot]);
  }
  return true;
}

bool UnpackOpponentHp(
  const uint8_t* data, size_t len, OpponentHp* value, std::string* error) {
  if (data == nullptr || value == nullptr) {
    SetError(error, "data or value is null");
    return false;
  }
  if (!CheckLen("0x0A02 opponent_hp", len, kOpponentHpLen, error)) {
    return false;
  }
  static const size_t kOffsets[4] = {0, 4, 6, 10};
  for (int slot = 0; slot < 4; ++slot) {
    value->hp[slot] = GetU16(data, kOffsets[slot]);
  }
  return true;
}

// ---------------- 0x0A03 ----------------
bool PackOpponentAmmo(
  const OpponentAmmo& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  // 槽位 -> 偏移：重装 0，3 号 2，4 号 4，哨兵 8；偏移 6 为保留位
  static const size_t kOffsets[4] = {0, 2, 4, 8};
  out->assign(kOpponentAmmoLen, 0);
  for (int slot = 0; slot < 4; ++slot) {
    PutU16(out, kOffsets[slot], value.allowed_ammo[slot]);
  }
  return true;
}

bool UnpackOpponentAmmo(
  const uint8_t* data, size_t len, OpponentAmmo* value, std::string* error) {
  if (data == nullptr || value == nullptr) {
    SetError(error, "data or value is null");
    return false;
  }
  if (!CheckLen("0x0A03 opponent_ammo", len, kOpponentAmmoLen, error)) {
    return false;
  }
  static const size_t kOffsets[4] = {0, 2, 4, 8};
  for (int slot = 0; slot < 4; ++slot) {
    value->allowed_ammo[slot] = GetU16(data, kOffsets[slot]);
  }
  return true;
}

// ---------------- 0x0A04 ----------------
bool PackOpponentMacroStatus(
  const OpponentMacroStatus& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  // 两个位域按协议原样保存，不拆位
  out->assign(kOpponentMacroStatusLen, 0);
  PutU16(out, 0, value.remaining_coin);
  PutU16(out, 2, value.total_coin);
  PutU32(out, 4, value.buff_status);
  PutU32(out, 8, value.crossing_status);
  return true;
}

bool UnpackOpponentMacroStatus(
  const uint8_t* data, size_t len, OpponentMacroStatus* value, std::string* error) {
  if (data == nullptr || value == nullptr) {
    SetError(error, "data or value is null");
    return false;
  }
  if (!CheckLen("0x0A04 opponent_macro_status", len, kOpponentMacroStatusLen, error)) {
    return false;
  }
  value->remaining_coin = GetU16(data, 0);
  value->total_coin = GetU16(data, 2);
  value->buff_status = GetU32(data, 4);
  value->crossing_status = GetU32(data, 8);
  return true;
}

// ---------------- 0x0A06 ----------------
namespace {

// 手写 ASCII 字母或数字判断，避免 isalnum 受 locale 和符号扩展影响
bool IsAsciiAlnum(uint8_t ch) {
  return (ch >= static_cast<uint8_t>('0') && ch <= static_cast<uint8_t>('9')) ||
         (ch >= static_cast<uint8_t>('A') && ch <= static_cast<uint8_t>('Z')) ||
         (ch >= static_cast<uint8_t>('a') && ch <= static_cast<uint8_t>('z'));
}

}  // namespace

bool PackOpponentWaveKey(
  const OpponentWaveKey& value, std::vector<uint8_t>* out, std::string* error) {
  if (out == nullptr) {
    SetError(error, "out is null");
    return false;
  }
  for (size_t i = 0; i < kOpponentWaveKeyLen; ++i) {
    if (!IsAsciiAlnum(value.key[i])) {
      SetError(
        error, "0x0A06 opponent_wave_key byte " + std::to_string(i) +
        " is not ASCII alnum");
      return false;
    }
  }
  out->assign(kOpponentWaveKeyLen, 0);
  std::memcpy(out->data(), value.key, kOpponentWaveKeyLen);
  return true;
}

bool UnpackOpponentWaveKey(
  const uint8_t* data, size_t len, OpponentWaveKey* value, std::string* error) {
  if (data == nullptr || value == nullptr) {
    SetError(error, "data or value is null");
    return false;
  }
  if (!CheckLen("0x0A06 opponent_wave_key", len, kOpponentWaveKeyLen, error)) {
    return false;
  }
  for (size_t i = 0; i < kOpponentWaveKeyLen; ++i) {
    if (!IsAsciiAlnum(data[i])) {
      SetError(
        error, "0x0A06 opponent_wave_key byte " + std::to_string(i) +
        " is not ASCII alnum");
      return false;
    }
  }
  std::memcpy(value->key, data, kOpponentWaveKeyLen);
  return true;
}

}  // namespace rm27
