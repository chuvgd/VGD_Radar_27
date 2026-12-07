#ifndef RM27_PROTOCOL__COMMANDS_HPP_
#define RM27_PROTOCOL__COMMANDS_HPP_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace rm27 {

// 本文件只覆盖 P0 需要的关键命令；其余命令可由调用方直接使用原始 data 字节。
// 所有多字节字段均为小端；pack 生成的 vector 长度等于协议规定长度。

// ---------------- 0x0001 比赛状态数据（11 B, 1 Hz, 服务器 -> 全体机器人） ----------------
struct GameStatus {
  uint8_t game_type{1};            // 比赛类型：1 超级对抗赛，2 高校单项赛，3 ICRA，4 联盟赛 3V3，5 联盟赛步兵对抗
  uint8_t game_progress{0};        // 比赛阶段：0 未开始，1 准备，2 十五秒自检，3 五秒倒计时，4 比赛中，5 结算中
  uint16_t stage_remain_time{0};   // 当前阶段剩余时间，单位 s
  uint64_t sync_time_stamp{0};     // UNIX 时间戳，NTP 同步后有效
};
bool PackGameStatus(const GameStatus& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackGameStatus(const uint8_t* data, size_t len, GameStatus* value, std::string* error = nullptr);

// ---------------- 0x0002 比赛结果数据（1 B, 事件, 服务器 -> 全体机器人） ----------------
struct GameResult {
  uint8_t winner{0};               // 0 平局，1 红方胜利，2 蓝方胜利
};
bool PackGameResult(const GameResult& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackGameResult(const uint8_t* data, size_t len, GameResult* value, std::string* error = nullptr);

// ---------------- 0x0003 机器人血量数据（24 B, 3 Hz, 服务器 -> 全体机器人） ----------------
struct GameRobotHp {
  uint16_t ally_heavy_hp{0};       // 己方 1 号重装血量，未上场/罚下为 0
  uint16_t ally_infantry3_hp{0};   // 己方 3 号步兵血量
  uint16_t ally_infantry4_hp{0};   // 己方 4 号步兵血量
  int16_t damage_difference{0};    // 己方全队总伤害与对方全队总伤害之差
  uint16_t ally_sentry_hp{0};      // 己方 7 号哨兵血量
  uint16_t outpost_r_hp{0};        // R 前哨血量
  uint16_t ally_base_hp{0};        // 己方基地血量
  uint16_t outpost_b_hp{0};        // B 前哨血量
  uint16_t enemy_base_hp{0};       // 对方基地血量
  uint16_t ally_control_degree{0}; // 己方累计控制度
  uint16_t enemy_control_degree{0};// 对方累计控制度
};
bool PackGameRobotHp(const GameRobotHp& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackGameRobotHp(const uint8_t* data, size_t len, GameRobotHp* value, std::string* error = nullptr);

// ---------------- 0x0201 机器人性能体系数据（17 B, 10 Hz, 主控 -> 对应机器人） ----------------
struct RobotStatus {
  uint8_t robot_id{0};             // 本机器人 ID
  uint8_t robot_level{0};          // 机器人等级
  uint16_t current_hp{0};          // 当前血量
  uint16_t maximum_hp{0};          // 血量上限
  uint16_t shooter_cooling_value{0}; // 射击热量每秒冷却值
  uint16_t heat_limit{0};          // 射击热量上限
  uint16_t chassis_power_limit{0}; // 底盘功率上限
  float bullet_speed_limit{0.0f};  // 射击初速度上限
  bool gimbal_output{false};       // 电源管理 gimbal 口是否 24V 输出
  bool chassis_output{false};      // 电源管理 chassis 口是否 24V 输出
  bool shooter_output{false};      // 电源管理 shooter 口是否 24V 输出
};
bool PackRobotStatus(const RobotStatus& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackRobotStatus(const uint8_t* data, size_t len, RobotStatus* value, std::string* error = nullptr);

// ---------------- 0x020C 雷达标记进度数据（2 B, 1 Hz, 服务器 -> 己方雷达） ----------------
// 对方机器人：标记进度 >= 100 置 1；己方机器人：标记进度 >= 50 置 1
struct RadarMarkData {
  bool opponent_heavy{false};      // bit0  对方 1 号重装易伤
  bool opponent_infantry3{false};  // bit2  对方 3 号步兵易伤
  bool opponent_infantry4{false};  // bit3  对方 4 号步兵易伤
  bool opponent_sentry{false};     // bit5  对方哨兵易伤
  bool ally_heavy{false};          // bit6  己方 1 号重装特殊标识
  bool ally_infantry3{false};      // bit8  己方 3 号步兵特殊标识
  bool ally_infantry4{false};      // bit9  己方 4 号步兵特殊标识
  bool ally_sentry{false};         // bit11 己方哨兵特殊标识
};
bool PackRadarMarkData(const RadarMarkData& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackRadarMarkData(const uint8_t* data, size_t len, RadarMarkData* value, std::string* error = nullptr);

// ---------------- 0x020E 雷达自主决策信息同步（8 B, 1 Hz, 服务器 -> 己方雷达） ----------------
struct RadarInfo {
  uint8_t double_vulnerability_chances{0}; // bit0-1 雷达拥有触发双倍易伤的机会（0~2）
  bool opponent_double_vulnerable{false};  // bit2   对方是否正在被触发双倍易伤
  uint8_t own_encryption_level{1};         // bit3-4 己方加密等级（1~3）
  bool can_change_password{false};         // bit5   当前是否可以修改密钥
  bool fortify_active{false};              // byte1 bit0 是否存在生效中的装甲加固区域
  uint8_t fortify_chances{0};              // byte1 bit1-3 雷达剩余装甲加固机会数
  uint16_t fortify_center_x_mm{0};         // 生效中的圆形加固区域圆心 x，单位 mm
  uint16_t fortify_center_y_mm{0};         // 生效中的圆形加固区域圆心 y，单位 mm
  uint16_t fortify_radius_mm{0};           // 生效中的圆形加固区域半径，单位 mm
};
bool PackRadarInfo(const RadarInfo& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackRadarInfo(const uint8_t* data, size_t len, RadarInfo* value, std::string* error = nullptr);

// ---------------- 0x0301 机器人交互数据（6 B 子头 + 内容，<=30 Hz） ----------------
constexpr size_t kInteractionHeaderLen = 6;
constexpr size_t kInteractionMaxDataLen = 118;   // 整帧 127 - 9

// 子内容 ID
constexpr uint16_t kSubIdDeleteLayer = 0x0100;      // 选手端删除图层（2 B）
constexpr uint16_t kSubIdDrawOne = 0x0101;          // 绘制一个图形（15 B）
constexpr uint16_t kSubIdDrawTwo = 0x0102;          // 绘制两个图形（30 B）
constexpr uint16_t kSubIdDrawFive = 0x0103;         // 绘制五个图形（75 B）
constexpr uint16_t kSubIdDrawSeven = 0x0104;        // 绘制七个图形（105 B）
constexpr uint16_t kSubIdCharacter = 0x0110;        // 字符（45 B）
constexpr uint16_t kSubIdSentryDecision = 0x0120;   // 哨兵自主决策指令（4 B）
constexpr uint16_t kSubIdRadarDecision = 0x0121;    // 雷达自主决策指令（13 B）
constexpr uint16_t kSubIdInterRobotMin = 0x0200;    // 机器人之间通信（<=112 B）
constexpr uint16_t kSubIdInterRobotMax = 0x02FF;
// 队伍自定义：无敌/增益状态转发，内容为 0x0A05 的 47 字节原始数据
constexpr uint16_t kSubIdEnemyBuffForward = 0x02A0;

struct InteractionHeader;  // 定义见下

// 子内容 ID 元数据（内容长度不含 6 字节子头）
struct SubIdSpec {
  uint16_t sub_id;
  const char* name;
  uint16_t min_content_len;
  uint16_t max_content_len;
};

const SubIdSpec* FindSubIdSpec(uint16_t sub_id);
// 查询子 ID 的内容长度要求；未知子 ID 返回 false
bool InteractionContentLen(uint16_t sub_id, size_t* min_len, size_t* max_len);
// 按子 ID 校验内容长度后组包：out = 6 B 子头 + content
bool PackInteractionSubId(
  uint16_t sub_id, const InteractionHeader& header,
  const uint8_t* content, size_t content_len,
  std::vector<uint8_t>* out, std::string* error = nullptr);


struct InteractionHeader {
  uint16_t data_cmd_id{0};         // 子内容 ID
  uint16_t sender_id{0};           // 发送者 ID，需与自身 ID 匹配
  uint16_t receiver_id{0};         // 接收者 ID，仅限己方；发给选手端时需为对应选手端 ID
};

// 组包：out = 子头(6 B) + content
bool PackInteraction(
  const InteractionHeader& header, const uint8_t* content, size_t content_len,
  std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackInteractionHeader(
  const uint8_t* data, size_t len, InteractionHeader* header, std::string* error = nullptr);

// 0x0120 哨兵自主决策指令（4 B）
struct SentryDecision {
  bool confirm_respawn{false};           // bit0     是否确认复活
  bool confirm_instant_respawn{false};   // bit1     是否确认兑换立即复活
  uint16_t requested_ammo{0};            // bit2-12  将要兑换的允许发弹量（单调递增）
  uint8_t remote_ammo_requests{0};       // bit13-16 远程兑换发弹量请求次数（单调递增，每次 +1）
  uint8_t remote_hp_requests{0};         // bit17-20 远程兑换血量请求次数（单调递增，每次 +1）
  uint8_t posture{3};                    // bit21-23 姿态：1 进攻，2 防御，3 移动，4 强化进攻，5 强化防御，6 强化移动
  bool activate_energy_rune{false};      // bit24   是否确认使能量机关进入正在激活状态
};
bool PackSentryDecision(const SentryDecision& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackSentryDecision(const uint8_t* content, size_t len, SentryDecision* value, std::string* error = nullptr);

// 0x0121 雷达自主决策指令（13 B）
struct RadarDecision {
  uint8_t radar_cmd{0};            // 是否确认触发双倍易伤（单调递增，每次 +1）
  uint8_t password_cmd{0};         // 密钥指令类型：0 无，1 更新己方密钥，2 验证对方密钥
  uint8_t password[6]{0, 0, 0, 0, 0, 0}; // ASCII 字母或数字
  uint8_t armor_fortify_cmd{0};    // 是否确认使用装甲加固（单调递增，每次 +1）
  uint16_t fortify_center_x_mm{0}; // 圆形加固区域圆心 x，单位 mm
  uint16_t fortify_center_y_mm{0}; // 圆形加固区域圆心 y，单位 mm
};
bool PackRadarDecision(const RadarDecision& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackRadarDecision(const uint8_t* content, size_t len, RadarDecision* value, std::string* error = nullptr);

// ---------------- 0x0303 选手端小地图交互数据（12 B, 触发, 间隔 >=0.5 s） ----------------
struct MapCommand {
  float target_position_x_m{0.0f}; // 目标位置 x，单位 m；发送目标机器人 ID 时为 0
  float target_position_y_m{0.0f}; // 目标位置 y，单位 m；发送目标机器人 ID 时为 0
  uint8_t cmd_keyboard{0};         // 云台手按下的键盘通用键值，无按键为 0
  uint8_t target_robot_id{0};      // 对方机器人 ID；发送坐标数据时为 0
  uint16_t cmd_source{0};          // 信息来源 ID
};
bool PackMapCommand(const MapCommand& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackMapCommand(const uint8_t* data, size_t len, MapCommand* value, std::string* error = nullptr);

// ---------------- 0x0305 选手端小地图接收雷达数据（48 B, <=5 Hz） ----------------
struct SlotPosition {
  uint16_t x_cm{0};
  uint16_t y_cm{0};
};
struct MapRobotData {
  // 下标与槽位一致：0 重装(1号)、1 3号步兵、2 4号步兵、3 哨兵(7号)
  SlotPosition opponent[4];
  SlotPosition ally[4];
};
// (0,0) 视为未发送该机器人坐标
bool PackMapRobotData(const MapRobotData& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackMapRobotData(const uint8_t* data, size_t len, MapRobotData* value, std::string* error = nullptr);

// ---------------- 0x0308 选手端小地图接收机器人数据（34 B, <=3 Hz） ----------------
struct CustomInfo {
  uint16_t sender_id{0};           // 发送者 ID
  uint16_t receiver_id{0};         // 接收者 ID，仅支持己方选手端
  uint8_t user_data[30]{0};        // utf-16 编码字符
};
bool PackCustomInfo(const CustomInfo& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackCustomInfo(const uint8_t* data, size_t len, CustomInfo* value, std::string* error = nullptr);

// ---------------- 0x0A01 对方机器人位置坐标（24 B, 10 Hz, 雷达无线链路） ----------------
// 槽位顺序：0 重装(1号)、1 3号步兵、2 4号步兵、3 哨兵(7号)
struct OpponentPosition {
  SlotPosition opponent[4];
};
bool PackOpponentPosition(const OpponentPosition& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackOpponentPosition(const uint8_t* data, size_t len, OpponentPosition* value, std::string* error = nullptr);

// ---------------- 0x0A02 对方机器人血量信息（12 B, 10 Hz, 雷达无线链路） ----------------
struct OpponentHp {
  uint16_t hp[4];
};
bool PackOpponentHp(const OpponentHp& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackOpponentHp(const uint8_t* data, size_t len, OpponentHp* value, std::string* error = nullptr);

// ---------------- 0x0A03 对方机器人剩余发弹量信息（10 B, 10 Hz, 雷达无线链路） ----------------
struct OpponentAmmo {
  uint16_t allowed_ammo[4];
};
bool PackOpponentAmmo(const OpponentAmmo& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackOpponentAmmo(const uint8_t* data, size_t len, OpponentAmmo* value, std::string* error = nullptr);

// ---------------- 0x0A04 对方队伍宏观状态信息（12 B, 10 Hz, 雷达无线链路） ----------------
// 两个位域按协议原样保存，不在这里拆位：
//   buff_status 偏移 4：bit0 补给区；bit1-3 R 堡垒；bit4-6 B 堡垒；bit7-9 R 基地；
//     bit10-12 B 基地；bit13 制高点；bit14-15 R 中央高地；bit16-17 B 中央高地；
//     bit18-20 R 前哨；bit21-23 B 前哨
//   crossing_status 偏移 8：bit0-21 地形跨越检测；bit22-23 R 前哨阵地；
//     bit24-25 B 前哨阵地；bit26-27 R 基地阵地；bit28-29 B 基地阵地
struct OpponentMacroStatus {
  uint16_t remaining_coin{0};
  uint16_t total_coin{0};
  uint32_t buff_status{0};
  uint32_t crossing_status{0};
};
bool PackOpponentMacroStatus(const OpponentMacroStatus& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackOpponentMacroStatus(const uint8_t* data, size_t len, OpponentMacroStatus* value, std::string* error = nullptr);

// ---------------- 0x0A06 对方干扰波密钥（6 B, 10 Hz, 雷达无线链路） ----------------
struct OpponentWaveKey {
  uint8_t key[6]{0, 0, 0, 0, 0, 0};  // 每个字节为 ASCII 字母或数字
};
bool PackOpponentWaveKey(const OpponentWaveKey& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackOpponentWaveKey(const uint8_t* data, size_t len, OpponentWaveKey* value, std::string* error = nullptr);

// ---------------- 0x0A05 对方各机器人当前增益效果（47 B, 10 Hz, 雷达无线链路） ----------------
enum class MainState : uint8_t {
  kAlive = 0,               // 存活
  kDead = 1,                // 战亡
  kInvincible = 2,          // 无敌但不虚弱
  kInvincibleWeakened = 3,  // 无敌且虚弱
};

struct RobotBuff {
  uint8_t health_regen_percent{0};   // 回血增益，百分比
  uint16_t cooling_boost{0};         // 射击热量冷却增益，直接值（热量/s）
  uint8_t defense_boost_percent{0};  // 防御增益，百分比
  uint8_t defense_debuff_percent{0}; // 负防御增益，百分比
  uint16_t attack_boost_percent{0};  // 攻击增益，百分比
};

struct OpponentBuffStatus {
  // 下标与槽位一致：0 重装(1号)、1 3号步兵、2 4号步兵、3 哨兵(7号)
  RobotBuff buff[4];
  uint8_t sentry_posture{0};         // 对方哨兵姿态：1~6，含义同 0x0120 的 posture
  MainState main_state[4];           // 0 存活，1 战亡，2 无敌但不虚弱，3 无敌且虚弱
  uint16_t fortify_center_x_mm{0};   // 对方自定义装甲模块加固圆心 x，单位 mm
  uint16_t fortify_center_y_mm{0};   // 对方自定义装甲模块加固圆心 y，单位 mm
  uint16_t fortify_radius_mm{0};     // 加固半径，单位 mm，0 表示暂无情报
};
bool PackOpponentBuffStatus(const OpponentBuffStatus& value, std::vector<uint8_t>* out, std::string* error = nullptr);
bool UnpackOpponentBuffStatus(const uint8_t* data, size_t len, OpponentBuffStatus* value, std::string* error = nullptr);

}  // namespace rm27

#endif  // RM27_PROTOCOL__COMMANDS_HPP_
