#include "rm27_protocol/commands.hpp"

#include <gtest/gtest.h>

#include <vector>

#include "rm27_protocol/command_def.hpp"

// ---------------- 0x0001 ----------------
TEST(CommandsTest, GameStatusRoundTripAndNibbles) {
  rm27::GameStatus status;
  status.game_type = 1;          // 超级对抗赛
  status.game_progress = 4;      // 比赛中
  status.stage_remain_time = 300;
  status.sync_time_stamp = 1700000000ULL;

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackGameStatus(status, &data));
  ASSERT_EQ(data.size(), 11U);
  EXPECT_EQ(data[0], 0x41);  // 低 4 位 game_type，高 4 位 game_progress

  rm27::GameStatus parsed;
  ASSERT_TRUE(rm27::UnpackGameStatus(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.game_type, 1);
  EXPECT_EQ(parsed.game_progress, 4);
  EXPECT_EQ(parsed.stage_remain_time, 300);
  EXPECT_EQ(parsed.sync_time_stamp, 1700000000ULL);
}

TEST(CommandsTest, GameStatusRejectsWrongLength) {
  rm27::GameStatus parsed;
  const std::vector<uint8_t> short_data(10, 0);
  EXPECT_FALSE(rm27::UnpackGameStatus(short_data.data(), short_data.size(), &parsed));
}

// ---------------- 0x0002 ----------------
TEST(CommandsTest, GameResultRoundTrip) {
  rm27::GameResult result;
  result.winner = 2;
  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackGameResult(result, &data));
  ASSERT_EQ(data.size(), 1U);
  rm27::GameResult parsed;
  ASSERT_TRUE(rm27::UnpackGameResult(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.winner, 2);
}

// ---------------- 0x0003 ----------------
TEST(CommandsTest, GameRobotHpOffsets) {
  rm27::GameRobotHp hp;
  hp.ally_heavy_hp = 400;
  hp.ally_infantry3_hp = 200;
  hp.ally_infantry4_hp = 201;
  hp.damage_difference = -123;
  hp.ally_sentry_hp = 150;
  hp.outpost_r_hp = 1500;
  hp.ally_base_hp = 5000;
  hp.outpost_b_hp = 1501;
  hp.enemy_base_hp = 4999;
  hp.ally_control_degree = 30;
  hp.enemy_control_degree = 20;

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackGameRobotHp(hp, &data));
  ASSERT_EQ(data.size(), 24U);
  EXPECT_EQ(data[2], 0);  // 保留位
  EXPECT_EQ(data[3], 0);

  rm27::GameRobotHp parsed;
  ASSERT_TRUE(rm27::UnpackGameRobotHp(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.ally_heavy_hp, 400);
  EXPECT_EQ(parsed.ally_infantry3_hp, 200);
  EXPECT_EQ(parsed.ally_infantry4_hp, 201);
  EXPECT_EQ(parsed.damage_difference, -123);
  EXPECT_EQ(parsed.ally_sentry_hp, 150);
  EXPECT_EQ(parsed.outpost_r_hp, 1500);
  EXPECT_EQ(parsed.ally_base_hp, 5000);
  EXPECT_EQ(parsed.outpost_b_hp, 1501);
  EXPECT_EQ(parsed.enemy_base_hp, 4999);
  EXPECT_EQ(parsed.ally_control_degree, 30);
  EXPECT_EQ(parsed.enemy_control_degree, 20);
}

// ---------------- 0x0201 ----------------
TEST(CommandsTest, RobotStatusRoundTrip) {
  rm27::RobotStatus status;
  status.robot_id = 7;
  status.robot_level = 3;
  status.current_hp = 200;
  status.maximum_hp = 400;
  status.shooter_cooling_value = 40;
  status.heat_limit = 240;
  status.chassis_power_limit = 45;
  status.bullet_speed_limit = 15.5F;
  status.gimbal_output = true;
  status.shooter_output = true;

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackRobotStatus(status, &data));
  ASSERT_EQ(data.size(), 17U);
  EXPECT_EQ(data[16], 0x05);  // gimbal + shooter

  rm27::RobotStatus parsed;
  ASSERT_TRUE(rm27::UnpackRobotStatus(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.robot_id, 7);
  EXPECT_EQ(parsed.maximum_hp, 400);
  EXPECT_FLOAT_EQ(parsed.bullet_speed_limit, 15.5F);
  EXPECT_TRUE(parsed.gimbal_output);
  EXPECT_FALSE(parsed.chassis_output);
  EXPECT_TRUE(parsed.shooter_output);
}

// ---------------- 0x020C ----------------
TEST(CommandsTest, RadarMarkDataBitPositions) {
  rm27::RadarMarkData mark;
  mark.opponent_sentry = true;  // bit5
  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackRadarMarkData(mark, &data));
  ASSERT_EQ(data.size(), 2U);
  EXPECT_EQ(data[0], 0x20);

  mark = rm27::RadarMarkData{};
  mark.ally_sentry = true;  // bit11
  ASSERT_TRUE(rm27::PackRadarMarkData(mark, &data));
  EXPECT_EQ(data[0], 0x00);
  EXPECT_EQ(data[1], 0x08);

  rm27::RadarMarkData parsed;
  mark = rm27::RadarMarkData{};
  mark.opponent_heavy = true;
  mark.opponent_infantry3 = true;
  mark.opponent_infantry4 = true;
  mark.opponent_sentry = true;
  mark.ally_heavy = true;
  mark.ally_infantry3 = true;
  mark.ally_infantry4 = true;
  mark.ally_sentry = true;
  ASSERT_TRUE(rm27::PackRadarMarkData(mark, &data));
  ASSERT_TRUE(rm27::UnpackRadarMarkData(data.data(), data.size(), &parsed));
  EXPECT_TRUE(parsed.opponent_heavy);
  EXPECT_TRUE(parsed.opponent_infantry3);
  EXPECT_TRUE(parsed.opponent_infantry4);
  EXPECT_TRUE(parsed.opponent_sentry);
  EXPECT_TRUE(parsed.ally_heavy);
  EXPECT_TRUE(parsed.ally_infantry3);
  EXPECT_TRUE(parsed.ally_infantry4);
  EXPECT_TRUE(parsed.ally_sentry);
}

// ---------------- 0x020E ----------------
TEST(CommandsTest, RadarInfoRoundTrip) {
  rm27::RadarInfo info;
  info.double_vulnerability_chances = 2;
  info.opponent_double_vulnerable = true;
  info.own_encryption_level = 3;
  info.can_change_password = true;
  info.fortify_active = true;
  info.fortify_chances = 2;
  info.fortify_center_x_mm = 1000;
  info.fortify_center_y_mm = 2000;
  info.fortify_radius_mm = 500;

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackRadarInfo(info, &data));
  ASSERT_EQ(data.size(), 8U);
  EXPECT_EQ(data[0], 0x3E);  // 0b0011_1110
  EXPECT_EQ(data[1], 0x05);  // 0b0000_0101

  rm27::RadarInfo parsed;
  ASSERT_TRUE(rm27::UnpackRadarInfo(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.double_vulnerability_chances, 2);
  EXPECT_TRUE(parsed.opponent_double_vulnerable);
  EXPECT_EQ(parsed.own_encryption_level, 3);
  EXPECT_TRUE(parsed.can_change_password);
  EXPECT_TRUE(parsed.fortify_active);
  EXPECT_EQ(parsed.fortify_chances, 2);
  EXPECT_EQ(parsed.fortify_center_x_mm, 1000);
  EXPECT_EQ(parsed.fortify_center_y_mm, 2000);
  EXPECT_EQ(parsed.fortify_radius_mm, 500);
}

// ---------------- 0x0301 ----------------
TEST(CommandsTest, InteractionPacketLayout) {
  rm27::InteractionHeader header;
  header.data_cmd_id = rm27::kSubIdInterRobotMin;
  header.sender_id = 9;      // 红方雷达
  header.receiver_id = 7;    // 红方哨兵

  const std::vector<uint8_t> content = {0xDE, 0xAD, 0xBE, 0xEF};
  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackInteraction(header, content.data(), content.size(), &data));
  ASSERT_EQ(data.size(), 10U);
  EXPECT_EQ(data[0], 0x00);
  EXPECT_EQ(data[1], 0x02);
  EXPECT_EQ(data[2], 0x09);
  EXPECT_EQ(data[4], 0x07);
  EXPECT_EQ(data[6], 0xDE);

  rm27::InteractionHeader parsed;
  ASSERT_TRUE(rm27::UnpackInteractionHeader(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.data_cmd_id, rm27::kSubIdInterRobotMin);
  EXPECT_EQ(parsed.sender_id, 9);
  EXPECT_EQ(parsed.receiver_id, 7);
}

TEST(CommandsTest, InteractionRejectsOversizedContent) {
  rm27::InteractionHeader header;
  const std::vector<uint8_t> content(113, 0);  // 上限 112
  std::vector<uint8_t> data;
  EXPECT_FALSE(rm27::PackInteraction(header, content.data(), content.size(), &data));
}

TEST(CommandsTest, SentryDecisionBits) {
  rm27::SentryDecision cmd;
  cmd.confirm_respawn = true;
  cmd.requested_ammo = 100;
  cmd.posture = 6;
  cmd.activate_energy_rune = true;

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackSentryDecision(cmd, &data));
  ASSERT_EQ(data.size(), 4U);

  rm27::SentryDecision parsed;
  ASSERT_TRUE(rm27::UnpackSentryDecision(data.data(), data.size(), &parsed));
  EXPECT_TRUE(parsed.confirm_respawn);
  EXPECT_FALSE(parsed.confirm_instant_respawn);
  EXPECT_EQ(parsed.requested_ammo, 100);
  EXPECT_EQ(parsed.posture, 6);
  EXPECT_TRUE(parsed.activate_energy_rune);
}

TEST(CommandsTest, RadarDecisionRoundTrip) {
  rm27::RadarDecision cmd;
  cmd.radar_cmd = 1;
  cmd.password_cmd = 2;
  const uint8_t password[6] = {'A', 'B', 'C', '1', '2', '3'};
  for (int i = 0; i < 6; ++i) {
    cmd.password[i] = password[i];
  }
  cmd.armor_fortify_cmd = 1;
  cmd.fortify_center_x_mm = 1200;
  cmd.fortify_center_y_mm = 3400;

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackRadarDecision(cmd, &data));
  ASSERT_EQ(data.size(), 13U);
  EXPECT_EQ(data[2], 'A');

  rm27::RadarDecision parsed;
  ASSERT_TRUE(rm27::UnpackRadarDecision(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.radar_cmd, 1);
  EXPECT_EQ(parsed.password_cmd, 2);
  for (int i = 0; i < 6; ++i) {
    EXPECT_EQ(parsed.password[i], password[i]);
  }
  EXPECT_EQ(parsed.fortify_center_x_mm, 1200);
  EXPECT_EQ(parsed.fortify_center_y_mm, 3400);
}

// ---------------- 0x0303 ----------------
TEST(CommandsTest, MapCommandRoundTrip) {
  rm27::MapCommand cmd;
  cmd.target_position_x_m = 12.5F;
  cmd.target_position_y_m = -3.25F;
  cmd.cmd_keyboard = 0x21;
  cmd.target_robot_id = 104;
  cmd.cmd_source = 9;

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackMapCommand(cmd, &data));
  ASSERT_EQ(data.size(), 12U);

  rm27::MapCommand parsed;
  ASSERT_TRUE(rm27::UnpackMapCommand(data.data(), data.size(), &parsed));
  EXPECT_FLOAT_EQ(parsed.target_position_x_m, 12.5F);
  EXPECT_FLOAT_EQ(parsed.target_position_y_m, -3.25F);
  EXPECT_EQ(parsed.cmd_keyboard, 0x21);
  EXPECT_EQ(parsed.target_robot_id, 104);
  EXPECT_EQ(parsed.cmd_source, 9);
}

// ---------------- 0x0305 ----------------
TEST(CommandsTest, MapRobotDataSlotOffsets) {
  rm27::MapRobotData map;
  map.opponent[1].x_cm = 111;  // 对方 3 号
  map.opponent[1].y_cm = 222;
  map.ally[3].x_cm = 333;      // 己方哨兵
  map.ally[3].y_cm = 444;

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackMapRobotData(map, &data));
  ASSERT_EQ(data.size(), 48U);
  EXPECT_EQ(data[8], 111);              // 对方 3 号 x 偏移 8，低字节
  EXPECT_EQ(data[10], 222);             // 对方 3 号 y 偏移 10，低字节
  EXPECT_EQ(data[44], 333 & 0xFF);      // 己方哨兵 x 偏移 44
  EXPECT_EQ(data[45], (333 >> 8) & 0xFF);
  EXPECT_EQ(data[46], 444 & 0xFF);      // 己方哨兵 y 偏移 46
  EXPECT_EQ(data[47], (444 >> 8) & 0xFF);

  rm27::MapRobotData parsed;
  ASSERT_TRUE(rm27::UnpackMapRobotData(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.opponent[1].x_cm, 111);
  EXPECT_EQ(parsed.opponent[1].y_cm, 222);
  EXPECT_EQ(parsed.ally[3].x_cm, 333);
  EXPECT_EQ(parsed.ally[3].y_cm, 444);
  EXPECT_EQ(parsed.opponent[0].x_cm, 0);
}

// ---------------- 0x0308 ----------------
TEST(CommandsTest, CustomInfoRoundTrip) {
  rm27::CustomInfo info;
  info.sender_id = 9;
  info.receiver_id = 0x0103;
  for (int i = 0; i < 30; ++i) {
    info.user_data[i] = static_cast<uint8_t>(i);
  }

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackCustomInfo(info, &data));
  ASSERT_EQ(data.size(), 34U);

  rm27::CustomInfo parsed;
  ASSERT_TRUE(rm27::UnpackCustomInfo(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.sender_id, 9);
  EXPECT_EQ(parsed.receiver_id, 0x0103);
  for (int i = 0; i < 30; ++i) {
    EXPECT_EQ(parsed.user_data[i], static_cast<uint8_t>(i));
  }
}

// ---------------- 0x0A05 ----------------
TEST(CommandsTest, OpponentBuffStatusOffsets) {
  rm27::OpponentBuffStatus status;
  status.buff[0].health_regen_percent = 10;
  status.buff[0].cooling_boost = 20;
  status.buff[0].defense_boost_percent = 30;
  status.buff[0].defense_debuff_percent = 5;
  status.buff[0].attack_boost_percent = 50;
  status.buff[1].health_regen_percent = 11;
  status.buff[3].attack_boost_percent = 66;
  status.sentry_posture = 4;
  status.main_state[0] = rm27::MainState::kAlive;
  status.main_state[1] = rm27::MainState::kInvincible;
  status.main_state[2] = rm27::MainState::kInvincibleWeakened;
  status.main_state[3] = rm27::MainState::kDead;
  status.fortify_center_x_mm = 700;
  status.fortify_center_y_mm = 800;
  status.fortify_radius_mm = 300;

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackOpponentBuffStatus(status, &data));
  ASSERT_EQ(data.size(), 47U);
  EXPECT_EQ(data[0], 10);
  EXPECT_EQ(data[3], 30);
  EXPECT_EQ(data[14], 11);  // 3 号机器人 7 字节块起点（2027：7~13 为保留位）
  EXPECT_EQ(data[33], 66);  // 哨兵机器人攻击增益（28 + 5）
  for (size_t i = 7; i <= 13; ++i) {
    EXPECT_EQ(data[i], 0U) << "偏移 " << i << " 应为保留位";
  }
  EXPECT_EQ(data[35], 4);   // 哨兵姿态
  EXPECT_EQ(data[36], 0);   // 重装状态
  EXPECT_EQ(data[37], 0);   // 保留位
  EXPECT_EQ(data[38], 2);   // 3 号状态：无敌但不虚弱
  EXPECT_EQ(data[39], 3);   // 4 号状态：无敌且虚弱
  EXPECT_EQ(data[40], 1);   // 哨兵状态：战亡
  EXPECT_EQ(data[41], 700 & 0xFF);

  rm27::OpponentBuffStatus parsed;
  ASSERT_TRUE(rm27::UnpackOpponentBuffStatus(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.buff[0].health_regen_percent, 10);
  EXPECT_EQ(parsed.buff[0].cooling_boost, 20);
  EXPECT_EQ(parsed.buff[0].defense_boost_percent, 30);
  EXPECT_EQ(parsed.buff[0].defense_debuff_percent, 5);
  EXPECT_EQ(parsed.buff[0].attack_boost_percent, 50);
  EXPECT_EQ(parsed.buff[3].attack_boost_percent, 66);
  EXPECT_EQ(parsed.sentry_posture, 4);
  EXPECT_EQ(parsed.main_state[1], rm27::MainState::kInvincible);
  EXPECT_EQ(parsed.main_state[2], rm27::MainState::kInvincibleWeakened);
  EXPECT_EQ(parsed.main_state[3], rm27::MainState::kDead);
  EXPECT_EQ(parsed.fortify_center_x_mm, 700);
  EXPECT_EQ(parsed.fortify_center_y_mm, 800);
  EXPECT_EQ(parsed.fortify_radius_mm, 300);
}

// ---------------- 保留位回归 ----------------
TEST(CommandsTest, ReservedSlotsAreZero) {
  // 0x0A01：重装 0，保留 4~7，3 号 8，4 号 12，保留 16~19，哨兵 20
  {
    rm27::OpponentPosition value;
    for (auto& slot : value.opponent) {
      slot.x_cm = 0xAAAA;
      slot.y_cm = 0xBBBB;
    }
    std::vector<uint8_t> data;
    ASSERT_TRUE(rm27::PackOpponentPosition(value, &data));
    ASSERT_EQ(data.size(), 24U);
    for (size_t i = 4; i <= 7; ++i) EXPECT_EQ(data[i], 0U) << "0x0A01 偏移 " << i;
    for (size_t i = 16; i <= 19; ++i) EXPECT_EQ(data[i], 0U) << "0x0A01 偏移 " << i;
  }

  // 0x0A02：重装 0，保留 2~3，3 号 4，4 号 6，保留 8~9，哨兵 10
  {
    rm27::OpponentHp value;
    for (auto& hp : value.hp) hp = 0xAAAA;
    std::vector<uint8_t> data;
    ASSERT_TRUE(rm27::PackOpponentHp(value, &data));
    ASSERT_EQ(data.size(), 12U);
    for (size_t i = 2; i <= 3; ++i) EXPECT_EQ(data[i], 0U) << "0x0A02 偏移 " << i;
    for (size_t i = 8; i <= 9; ++i) EXPECT_EQ(data[i], 0U) << "0x0A02 偏移 " << i;
  }

  // 0x0A03：重装 0，3 号 2，4 号 4，保留 6~7，哨兵 8
  {
    rm27::OpponentAmmo value;
    for (auto& ammo : value.allowed_ammo) ammo = 0xAAAA;
    std::vector<uint8_t> data;
    ASSERT_TRUE(rm27::PackOpponentAmmo(value, &data));
    ASSERT_EQ(data.size(), 10U);
    for (size_t i = 6; i <= 7; ++i) EXPECT_EQ(data[i], 0U) << "0x0A03 偏移 " << i;
  }

  // 0x0305：双方各保留 4~7、16~19、28~31、40~43
  {
    rm27::MapRobotData value;
    for (auto& slot : value.opponent) {
      slot.x_cm = 0xAAAA;
      slot.y_cm = 0xBBBB;
    }
    for (auto& slot : value.ally) {
      slot.x_cm = 0xCCCC;
      slot.y_cm = 0xDDDD;
    }
    std::vector<uint8_t> data;
    ASSERT_TRUE(rm27::PackMapRobotData(value, &data));
    ASSERT_EQ(data.size(), 48U);
    for (size_t base : {4U, 16U, 28U, 40U}) {
      for (size_t i = base; i < base + 4; ++i) {
        EXPECT_EQ(data[i], 0U) << "0x0305 偏移 " << i;
      }
    }
  }

  // 0x0A05：保留位 7~13、37
  {
    rm27::OpponentBuffStatus value;
    for (auto& buff : value.buff) {
      buff.health_regen_percent = 10;
      buff.cooling_boost = 20;
      buff.defense_boost_percent = 30;
      buff.defense_debuff_percent = 40;
      buff.attack_boost_percent = 50;
    }
    std::vector<uint8_t> data;
    ASSERT_TRUE(rm27::PackOpponentBuffStatus(value, &data));
    ASSERT_EQ(data.size(), 47U);
    for (size_t i = 7; i <= 13; ++i) EXPECT_EQ(data[i], 0U) << "0x0A05 偏移 " << i;
    EXPECT_EQ(data[37], 0U) << "0x0A05 偏移 37";
  }
}

// ---------------- 命令元数据 ----------------
TEST(CommandDefTest, RegistryLookup) {
  const rm27::CommandDef* def = rm27::FindCommand(0x0305);
  ASSERT_NE(def, nullptr);
  EXPECT_EQ(def->max_data_len, 48);
  EXPECT_EQ(def->link, rm27::Link::kRefereeSerial);

  def = rm27::FindCommand(0x0A05);
  ASSERT_NE(def, nullptr);
  EXPECT_EQ(def->max_data_len, 47);
  EXPECT_EQ(def->link, rm27::Link::kRadarWireless);

  def = rm27::FindCommand(0x0301);
  ASSERT_NE(def, nullptr);
  EXPECT_EQ(def->min_data_len, 6);
  EXPECT_EQ(def->max_data_len, 118);

  EXPECT_EQ(rm27::FindCommand(0x1234), nullptr);
  EXPECT_EQ(rm27::MaxDataLen(0x1234), 118);
}

// ---------------- 0x0301 子 ID ----------------
TEST(InteractionSubIdTest, ContentLengths) {
  size_t min_len = 0;
  size_t max_len = 0;

  ASSERT_TRUE(rm27::InteractionContentLen(rm27::kSubIdDrawOne, &min_len, &max_len));
  EXPECT_EQ(min_len, 15U);
  EXPECT_EQ(max_len, 15U);

  ASSERT_TRUE(rm27::InteractionContentLen(rm27::kSubIdDrawSeven, &min_len, &max_len));
  EXPECT_EQ(min_len, 105U);

  ASSERT_TRUE(rm27::InteractionContentLen(rm27::kSubIdCharacter, &min_len, &max_len));
  EXPECT_EQ(min_len, 45U);

  ASSERT_TRUE(rm27::InteractionContentLen(rm27::kSubIdRadarDecision, &min_len, &max_len));
  EXPECT_EQ(min_len, 13U);

  ASSERT_TRUE(rm27::InteractionContentLen(rm27::kSubIdEnemyBuffForward, &min_len, &max_len));
  EXPECT_EQ(min_len, 47U);
  EXPECT_EQ(max_len, 47U);

  ASSERT_TRUE(rm27::InteractionContentLen(0x0255, &min_len, &max_len));
  EXPECT_EQ(min_len, 0U);
  EXPECT_EQ(max_len, 112U);

  EXPECT_FALSE(rm27::InteractionContentLen(0x0199, &min_len, &max_len));
  EXPECT_EQ(rm27::FindSubIdSpec(0x0199), nullptr);

  const rm27::SubIdSpec* spec = rm27::FindSubIdSpec(rm27::kSubIdDrawTwo);
  ASSERT_NE(spec, nullptr);
  EXPECT_STREQ(spec->name, "draw_two");
}

TEST(InteractionSubIdTest, PackEnemyBuffForward) {
  std::vector<uint8_t> content(47, 0);
  content[36] = 2;  // 哨兵 main_state = 无敌不虚弱
  rm27::InteractionHeader header;
  header.data_cmd_id = rm27::kSubIdEnemyBuffForward;
  header.sender_id = 9;
  header.receiver_id = 7;

  std::vector<uint8_t> out;
  ASSERT_TRUE(rm27::PackInteractionSubId(
    rm27::kSubIdEnemyBuffForward, header, content.data(), content.size(), &out));
  ASSERT_EQ(out.size(), 6U + 47U);
  EXPECT_EQ(out[0] | (out[1] << 8), 0x02A0);
  EXPECT_EQ(out[2] | (out[3] << 8), 9);
  EXPECT_EQ(out[4] | (out[5] << 8), 7);
  EXPECT_EQ(out[6 + 36], 2);

  // 固定长度子 ID 的长度不符应被拒绝
  EXPECT_FALSE(rm27::PackInteractionSubId(
    rm27::kSubIdDrawOne, header, content.data(), 10, &out));

  rm27::InteractionHeader unknown;
  unknown.data_cmd_id = 0x0199;
  EXPECT_FALSE(rm27::PackInteractionSubId(0x0199, unknown, nullptr, 0, &out));
}

// ---------------- 0x0A01 ----------------
TEST(CommandsTest, OpponentPositionOffsetsAndRoundTrip) {
  rm27::OpponentPosition pos;
  pos.opponent[0] = {100, 200};   // 重装
  pos.opponent[1] = {300, 400};   // 3 号步兵
  pos.opponent[2] = {500, 600};   // 4 号步兵
  pos.opponent[3] = {700, 800};   // 哨兵

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackOpponentPosition(pos, &data));
  ASSERT_EQ(data.size(), 24U);

  // 槽位偏移：0/2、8/10、12/14、20/22
  EXPECT_EQ(data[0], 100 & 0xFF);
  EXPECT_EQ(data[1], (100 >> 8) & 0xFF);
  EXPECT_EQ(data[2], 200 & 0xFF);
  EXPECT_EQ(data[3], (200 >> 8) & 0xFF);
  EXPECT_EQ(data[8], 300 & 0xFF);
  EXPECT_EQ(data[10], 400 & 0xFF);
  EXPECT_EQ(data[12], 500 & 0xFF);
  EXPECT_EQ(data[14], 600 & 0xFF);
  EXPECT_EQ(data[20], 700 & 0xFF);
  EXPECT_EQ(data[22], 800 & 0xFF);
  // 保留位 @4/@6 与 @16/@18 必须为 0
  EXPECT_EQ(data[4], 0);
  EXPECT_EQ(data[5], 0);
  EXPECT_EQ(data[6], 0);
  EXPECT_EQ(data[7], 0);
  EXPECT_EQ(data[16], 0);
  EXPECT_EQ(data[17], 0);
  EXPECT_EQ(data[18], 0);
  EXPECT_EQ(data[19], 0);

  rm27::OpponentPosition parsed;
  ASSERT_TRUE(rm27::UnpackOpponentPosition(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.opponent[0].x_cm, 100);
  EXPECT_EQ(parsed.opponent[0].y_cm, 200);
  EXPECT_EQ(parsed.opponent[1].x_cm, 300);
  EXPECT_EQ(parsed.opponent[1].y_cm, 400);
  EXPECT_EQ(parsed.opponent[2].x_cm, 500);
  EXPECT_EQ(parsed.opponent[2].y_cm, 600);
  EXPECT_EQ(parsed.opponent[3].x_cm, 700);
  EXPECT_EQ(parsed.opponent[3].y_cm, 800);
}

TEST(CommandsTest, OpponentPositionUnpackManualBytes) {
  // 手工构造一段字节，保留位填 0xFF，解包时应被忽略
  std::vector<uint8_t> data(24, 0xFF);
  data[0] = 0x34; data[1] = 0x12;  // 槽 0 x = 0x1234
  data[2] = 0x78; data[3] = 0x56;  // 槽 0 y = 0x5678
  data[8] = 11;   data[9] = 0;     // 槽 1 x = 11
  data[10] = 22;  data[11] = 0;    // 槽 1 y = 22
  data[12] = 33;  data[13] = 0;    // 槽 2 x = 33
  data[14] = 44;  data[15] = 0;    // 槽 2 y = 44
  data[20] = 55;  data[21] = 0;    // 槽 3 x = 55
  data[22] = 66;  data[23] = 0;    // 槽 3 y = 66

  rm27::OpponentPosition parsed;
  ASSERT_TRUE(rm27::UnpackOpponentPosition(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.opponent[0].x_cm, 0x1234);
  EXPECT_EQ(parsed.opponent[0].y_cm, 0x5678);
  EXPECT_EQ(parsed.opponent[1].x_cm, 11);
  EXPECT_EQ(parsed.opponent[1].y_cm, 22);
  EXPECT_EQ(parsed.opponent[2].x_cm, 33);
  EXPECT_EQ(parsed.opponent[2].y_cm, 44);
  EXPECT_EQ(parsed.opponent[3].x_cm, 55);
  EXPECT_EQ(parsed.opponent[3].y_cm, 66);
}

TEST(CommandsTest, OpponentPositionRejectsWrongLength) {
  rm27::OpponentPosition parsed;
  const std::vector<uint8_t> short_data(23, 0);
  EXPECT_FALSE(rm27::UnpackOpponentPosition(short_data.data(), short_data.size(), &parsed));
  const std::vector<uint8_t> long_data(25, 0);
  EXPECT_FALSE(rm27::UnpackOpponentPosition(long_data.data(), long_data.size(), &parsed));
}

// ---------------- 0x0A02 ----------------
TEST(CommandsTest, OpponentHpOffsetsAndRoundTrip) {
  rm27::OpponentHp hp;
  hp.hp[0] = 400;  // 重装
  hp.hp[1] = 200;  // 3 号步兵
  hp.hp[2] = 201;  // 4 号步兵
  hp.hp[3] = 150;  // 哨兵

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackOpponentHp(hp, &data));
  ASSERT_EQ(data.size(), 12U);
  // 槽位偏移：0、4、6、10；保留位 @2 与 @8
  EXPECT_EQ(data[0], 400 & 0xFF);
  EXPECT_EQ(data[1], (400 >> 8) & 0xFF);
  EXPECT_EQ(data[2], 0);
  EXPECT_EQ(data[3], 0);
  EXPECT_EQ(data[4], 200 & 0xFF);
  EXPECT_EQ(data[6], 201 & 0xFF);
  EXPECT_EQ(data[8], 0);
  EXPECT_EQ(data[9], 0);
  EXPECT_EQ(data[10], 150 & 0xFF);

  rm27::OpponentHp parsed;
  ASSERT_TRUE(rm27::UnpackOpponentHp(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.hp[0], 400);
  EXPECT_EQ(parsed.hp[1], 200);
  EXPECT_EQ(parsed.hp[2], 201);
  EXPECT_EQ(parsed.hp[3], 150);
}

TEST(CommandsTest, OpponentHpUnpackManualBytes) {
  std::vector<uint8_t> data(12, 0xFF);
  data[0] = 1;  data[1] = 0;   // 槽 0
  data[4] = 2;  data[5] = 0;   // 槽 1
  data[6] = 3;  data[7] = 0;   // 槽 2
  data[10] = 4; data[11] = 0;  // 槽 3

  rm27::OpponentHp parsed;
  ASSERT_TRUE(rm27::UnpackOpponentHp(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.hp[0], 1);
  EXPECT_EQ(parsed.hp[1], 2);
  EXPECT_EQ(parsed.hp[2], 3);
  EXPECT_EQ(parsed.hp[3], 4);
}

TEST(CommandsTest, OpponentHpRejectsWrongLength) {
  rm27::OpponentHp parsed;
  const std::vector<uint8_t> short_data(11, 0);
  EXPECT_FALSE(rm27::UnpackOpponentHp(short_data.data(), short_data.size(), &parsed));
  const std::vector<uint8_t> long_data(13, 0);
  EXPECT_FALSE(rm27::UnpackOpponentHp(long_data.data(), long_data.size(), &parsed));
}

// ---------------- 0x0A03 ----------------
TEST(CommandsTest, OpponentAmmoOffsetsAndRoundTrip) {
  rm27::OpponentAmmo ammo;
  ammo.allowed_ammo[0] = 100;
  ammo.allowed_ammo[1] = 200;
  ammo.allowed_ammo[2] = 300;
  ammo.allowed_ammo[3] = 400;

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackOpponentAmmo(ammo, &data));
  ASSERT_EQ(data.size(), 10U);
  // 槽位偏移：0、2、4、8；保留位 @6
  EXPECT_EQ(data[0], 100 & 0xFF);
  EXPECT_EQ(data[2], 200 & 0xFF);
  EXPECT_EQ(data[4], 300 & 0xFF);
  EXPECT_EQ(data[6], 0);
  EXPECT_EQ(data[7], 0);
  EXPECT_EQ(data[8], 400 & 0xFF);
  EXPECT_EQ(data[9], (400 >> 8) & 0xFF);

  rm27::OpponentAmmo parsed;
  ASSERT_TRUE(rm27::UnpackOpponentAmmo(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.allowed_ammo[0], 100);
  EXPECT_EQ(parsed.allowed_ammo[1], 200);
  EXPECT_EQ(parsed.allowed_ammo[2], 300);
  EXPECT_EQ(parsed.allowed_ammo[3], 400);
}

TEST(CommandsTest, OpponentAmmoUnpackManualBytes) {
  std::vector<uint8_t> data(10, 0xFF);
  data[0] = 1; data[1] = 0;
  data[2] = 2; data[3] = 0;
  data[4] = 3; data[5] = 0;
  data[8] = 4; data[9] = 0;

  rm27::OpponentAmmo parsed;
  ASSERT_TRUE(rm27::UnpackOpponentAmmo(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.allowed_ammo[0], 1);
  EXPECT_EQ(parsed.allowed_ammo[1], 2);
  EXPECT_EQ(parsed.allowed_ammo[2], 3);
  EXPECT_EQ(parsed.allowed_ammo[3], 4);
}

TEST(CommandsTest, OpponentAmmoRejectsWrongLength) {
  rm27::OpponentAmmo parsed;
  const std::vector<uint8_t> short_data(9, 0);
  EXPECT_FALSE(rm27::UnpackOpponentAmmo(short_data.data(), short_data.size(), &parsed));
  const std::vector<uint8_t> long_data(11, 0);
  EXPECT_FALSE(rm27::UnpackOpponentAmmo(long_data.data(), long_data.size(), &parsed));
}

// ---------------- 0x0A04 ----------------
TEST(CommandsTest, OpponentMacroStatusOffsetsAndRoundTrip) {
  rm27::OpponentMacroStatus status;
  status.remaining_coin = 0x1234;
  status.total_coin = 0x5678;
  status.buff_status = 0x0ABCDEF1U;
  status.crossing_status = 0x13579BDFU;

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackOpponentMacroStatus(status, &data));
  ASSERT_EQ(data.size(), 12U);
  // remaining_coin @0，total_coin @2，buff_status @4，crossing_status @8，均小端
  EXPECT_EQ(data[0], 0x34);
  EXPECT_EQ(data[1], 0x12);
  EXPECT_EQ(data[2], 0x78);
  EXPECT_EQ(data[3], 0x56);
  EXPECT_EQ(data[4], 0xF1);
  EXPECT_EQ(data[5], 0xDE);
  EXPECT_EQ(data[6], 0xBC);
  EXPECT_EQ(data[7], 0x0A);
  EXPECT_EQ(data[8], 0xDF);
  EXPECT_EQ(data[9], 0x9B);
  EXPECT_EQ(data[10], 0x57);
  EXPECT_EQ(data[11], 0x13);

  rm27::OpponentMacroStatus parsed;
  ASSERT_TRUE(rm27::UnpackOpponentMacroStatus(data.data(), data.size(), &parsed));
  EXPECT_EQ(parsed.remaining_coin, 0x1234);
  EXPECT_EQ(parsed.total_coin, 0x5678);
  EXPECT_EQ(parsed.buff_status, 0x0ABCDEF1U);
  EXPECT_EQ(parsed.crossing_status, 0x13579BDFU);
}

TEST(CommandsTest, OpponentMacroStatusRejectsWrongLength) {
  rm27::OpponentMacroStatus parsed;
  const std::vector<uint8_t> short_data(11, 0);
  EXPECT_FALSE(rm27::UnpackOpponentMacroStatus(short_data.data(), short_data.size(), &parsed));
  const std::vector<uint8_t> long_data(13, 0);
  EXPECT_FALSE(rm27::UnpackOpponentMacroStatus(long_data.data(), long_data.size(), &parsed));
}

// ---------------- 0x0A06 ----------------
TEST(CommandsTest, OpponentWaveKeyRoundTrip) {
  rm27::OpponentWaveKey key;
  const uint8_t raw[6] = {'A', 'b', '3', '9', 'Z', 'q'};
  for (int i = 0; i < 6; ++i) {
    key.key[i] = raw[i];
  }

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackOpponentWaveKey(key, &data));
  ASSERT_EQ(data.size(), 6U);
  for (int i = 0; i < 6; ++i) {
    EXPECT_EQ(data[i], raw[i]);
  }

  rm27::OpponentWaveKey parsed;
  ASSERT_TRUE(rm27::UnpackOpponentWaveKey(data.data(), data.size(), &parsed));
  for (int i = 0; i < 6; ++i) {
    EXPECT_EQ(parsed.key[i], raw[i]);
  }
}

TEST(CommandsTest, OpponentWaveKeyRejectsIllegalCharacters) {
  const uint8_t illegal_chars[3] = {'-', ' ', 0x00};
  for (int case_idx = 0; case_idx < 3; ++case_idx) {
    rm27::OpponentWaveKey key;
    const uint8_t raw[6] = {'A', 'b', '3', illegal_chars[case_idx], 'Z', 'q'};
    for (int i = 0; i < 6; ++i) {
      key.key[i] = raw[i];
    }
    std::string error;
    std::vector<uint8_t> data;
    EXPECT_FALSE(rm27::PackOpponentWaveKey(key, &data, &error));
    EXPECT_FALSE(error.empty());

    // 解包同样拒绝非法字节
    std::vector<uint8_t> bytes(raw, raw + 6);
    rm27::OpponentWaveKey parsed;
    std::string unpack_error;
    EXPECT_FALSE(rm27::UnpackOpponentWaveKey(bytes.data(), bytes.size(), &parsed, &unpack_error));
    EXPECT_FALSE(unpack_error.empty());
  }
}

TEST(CommandsTest, OpponentWaveKeyRejectsWrongLength) {
  rm27::OpponentWaveKey parsed;
  const std::vector<uint8_t> short_data(5, 'A');
  EXPECT_FALSE(rm27::UnpackOpponentWaveKey(short_data.data(), short_data.size(), &parsed));
  const std::vector<uint8_t> long_data(7, 'A');
  EXPECT_FALSE(rm27::UnpackOpponentWaveKey(long_data.data(), long_data.size(), &parsed));
}

