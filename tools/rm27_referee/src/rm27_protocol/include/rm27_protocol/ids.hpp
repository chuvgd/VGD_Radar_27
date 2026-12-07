#ifndef RM27_PROTOCOL__IDS_HPP_
#define RM27_PROTOCOL__IDS_HPP_

#include <cstdint>

namespace rm27 {

// 附录二：机器人 ID 编号（2027）
constexpr uint16_t kIdRedHeavy = 1;          // 红方重装（1 号）
constexpr uint16_t kIdRedInfantry3 = 3;
constexpr uint16_t kIdRedInfantry4 = 4;
constexpr uint16_t kIdRedInfantry5 = 5;
constexpr uint16_t kIdRedAerial = 6;         // 红方空中系统
constexpr uint16_t kIdRedSentry = 7;
constexpr uint16_t kIdRedDart = 8;
constexpr uint16_t kIdRedRadar = 9;
constexpr uint16_t kIdRedBase = 10;
constexpr uint16_t kIdRedOutpostR = 11;

constexpr uint16_t kIdBlueHeavy = 101;
constexpr uint16_t kIdBlueInfantry3 = 103;
constexpr uint16_t kIdBlueInfantry4 = 104;
constexpr uint16_t kIdBlueInfantry5 = 105;
constexpr uint16_t kIdBlueAerial = 106;
constexpr uint16_t kIdBlueSentry = 107;
constexpr uint16_t kIdBlueDart = 108;
constexpr uint16_t kIdBlueRadar = 109;
constexpr uint16_t kIdBlueBase = 110;
constexpr uint16_t kIdBlueOutpostB = 111;

// 特殊 ID
constexpr uint16_t kIdServer = 0x8080;       // 裁判系统服务器（哨兵/雷达自主决策指令的接收者）

// 选手端 ID = 0x0100 + 机器人 ID
//   红方：0x0101 重装、0x0103/0x0104 步兵、0x0107 哨兵
//   蓝方：0x0165 重装、0x0167/0x0168 步兵、0x016B 哨兵
constexpr uint16_t kClientIdBase = 0x0100;

constexpr uint16_t ToClientId(uint16_t robot_id) { return static_cast<uint16_t>(kClientIdBase + robot_id); }

// 场上四台地面机器人的槽位顺序：0 重装(1号)、1 3号步兵、2 4号步兵、3 哨兵(7号)
constexpr int kSlotHeavy = 0;
constexpr int kSlotInfantry3 = 1;
constexpr int kSlotInfantry4 = 2;
constexpr int kSlotSentry = 3;
constexpr int kSlotCount = 4;

// 旧版 radio_interface 消息沿用 2026 赛季的固定数组布局，2027 赛季的工程/空中槽位
// 改为保留位。模拟器与通信节点必须共用同一张映射表，避免紧凑 4 槽和旧布局混用。
//   6 槽消息：0 重装、1 保留、2 3号步兵、3 4号步兵、4 保留、5 哨兵
//   5 槽消息：0 重装、1 保留、2 3号步兵、3 4号步兵、4 哨兵
constexpr int kLegacySlotIndex6[kSlotCount] = {0, 2, 3, 5};
constexpr int kLegacySlotIndex5[kSlotCount] = {0, 2, 3, 4};

}  // namespace rm27

#endif  // RM27_PROTOCOL__IDS_HPP_
