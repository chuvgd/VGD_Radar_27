#include <gtest/gtest.h>

#include <QString>
#include <vector>

#include "frame_decode.hpp"
#include "rm27_protocol/commands.hpp"

namespace {

FrameView MakeFrame(uint16_t cmd_id, const std::vector<uint8_t>& data) {
  FrameView frame;
  frame.cmd_id = cmd_id;
  frame.data_len = static_cast<uint8_t>(data.size());
  frame.data = QByteArray(reinterpret_cast<const char*>(data.data()), static_cast<int>(data.size()));
  frame.crc_ok = true;
  return frame;
}

}  // namespace

TEST(FrameDecodeTest, GameStatusText) {
  rm27::GameStatus status;
  status.game_type = 1;
  status.game_progress = 4;
  status.stage_remain_time = 300;

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackGameStatus(status, &data));

  const QString text = ui::DescribeFrame(MakeFrame(0x0001, data));
  EXPECT_TRUE(text.contains("0x0001 game_status"));
  EXPECT_TRUE(text.contains("超级对抗赛"));
  EXPECT_TRUE(text.contains("比赛中"));
  EXPECT_TRUE(text.contains("300"));
}

TEST(FrameDecodeTest, OpponentBuffText) {
  rm27::OpponentBuffStatus buff;
  buff.main_state[1] = rm27::MainState::kInvincible;
  buff.sentry_posture = 4;

  std::vector<uint8_t> data;
  ASSERT_TRUE(rm27::PackOpponentBuffStatus(buff, &data));

  const QString text = ui::DescribeFrame(MakeFrame(0x0A05, data));
  EXPECT_TRUE(text.contains("无敌但不虚弱"));
  EXPECT_TRUE(text.contains("强化进攻"));
}

TEST(FrameDecodeTest, UnknownCommandFallsBackToHex) {
  const std::vector<uint8_t> data = {0x01, 0x02, 0x03};
  const QString text = ui::DescribeFrame(MakeFrame(0x1234, data));
  EXPECT_TRUE(text.contains("未知命令"));
  EXPECT_TRUE(text.contains("未实现结构化解析"));
  EXPECT_TRUE(text.contains("01 02 03"));
}

TEST(FrameDecodeTest, HexDumpLayout) {
  const QByteArray data = QByteArray::fromHex("010203");
  const QString text = ui::HexDump(data);
  EXPECT_TRUE(text.startsWith("0000  "));
  EXPECT_TRUE(text.contains("01 02 03"));
}
