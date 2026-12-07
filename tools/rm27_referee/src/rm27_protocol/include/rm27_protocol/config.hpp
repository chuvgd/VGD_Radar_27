#ifndef RM27_PROTOCOL__CONFIG_HPP_
#define RM27_PROTOCOL__CONFIG_HPP_

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace rm27 {

// 单条链路的物理配置
struct LinkConfig {
  std::string name;            // 链路名，如 radar_serial
  std::string type;            // serial / wireless / video
  std::string device;          // 串口设备，如 /dev/ttyUSB0；无线链路为空
  int baud_rate{115200};       // 波特率，无线链路为 0
  size_t max_frame_bytes{127}; // 单帧上限
  std::string description;     // 中文说明
};

// 己方身份与 ID 映射（本期先手动指定红/蓝，后续可改为订阅主代码红蓝判断结果）
struct RolesConfig {
  std::string team_color{"red"};         // red / blue
  std::string team_color_source{"manual"}; // manual / topic
  uint16_t radar_id{9};                  // 己方雷达 ID：红 9，蓝 109
  uint16_t sentry_id{7};                 // 己方哨兵 ID：红 7，蓝 107
  uint16_t server_id{0x8080};            // 裁判系统服务器 ID
  // 下标与槽位一致：0 重装(1号)、1 3号步兵、2 4号步兵、3 哨兵(7号)
  uint16_t robot_ids[4]{1, 3, 4, 7};
  uint16_t client_ids[4]{0x0101, 0x0103, 0x0104, 0x0107};

  // 按队色重建 robot_ids / client_ids / radar_id / sentry_id
  bool ApplyTeamColor(const std::string& color, std::string* error = nullptr);
  uint16_t RobotId(int slot) const;
  uint16_t ClientId(int slot) const;
};

// 单条命令的收发约束
struct ProtocolLimit {
  uint16_t cmd_id{0};
  std::vector<std::string> allowed_links;  // 允许使用的链路名
  std::string default_link;                // 未指定链路时使用的链路
  uint16_t max_data_bytes{118};            // data 段最大长度
  float max_rate_hz{0.0f};                 // 0 表示事件触发
};

// 主代码话题数据源：0x0305 从小地图位置话题取数
struct RadarMapSource {
  bool enabled{true};
  std::string topic{"/Radar2Sentry"};
  // Radar2Sentry 数组下标 -> 槽位（0 重装、1 3 号步兵、2 4 号步兵、3 哨兵）
  // 注意：不能命名为 slots，Qt 会把 slots 当作关键字宏
  // 2027 主代码仍沿用 2026 六槽布局：0 重装、1 保留、2 3号、3 4号、4 保留、5 哨兵
  int slot_indices[4]{0, 2, 3, 5};
  std::string source_unit{"m"};  // 话题坐标单位：m / cm
  float rate_hz{5.0f};           // 0x0305 发送频率，协议上限 5Hz
  int stale_ms{500};             // 超过该时长未收到话题数据则暂停发送
};

// 主代码话题数据源：己方血量从 /radio_hp 取数（仅用于监控显示）
struct AllyHpSource {
  bool enabled{true};
  std::string topic{"/radio_hp"};
  int slot_indices[4]{0, 2, 3, 5};  // /radio_hp 数组下标 -> 槽位（2026 六槽布局）
};

// 0x0A05 无敌/增益状态转发：雷达收到 0x0A05 后，用 0x0301 子 ID 0x02A0 转发给己方哨兵
struct EnemyBuffForwardConfig {
  bool enabled{true};
  int receiver_slot{3};              // 接收方槽位：3 = 哨兵
  uint16_t sub_id{0x02A0};           // 队伍自定义子 ID
  float max_rate_hz{10.0f};          // 转发频率上限，协议 0x0301 上限 30Hz
};

// sources.yaml：工具箱从主代码现有话题取数的配置
struct SourcesConfig {
  RadarMapSource radar_map;
  AllyHpSource ally_hp;
  EnemyBuffForwardConfig enemy_buff_forward;
};

// 工具箱完整配置
struct ToolConfig {
  std::map<std::string, LinkConfig> links;      // links.yaml
  RolesConfig roles;                            // roles.yaml
  std::map<uint16_t, ProtocolLimit> limits;     // protocol_limits.yaml
  std::map<uint16_t, std::string> topics;       // topic_map.yaml：cmd_id -> ROS 话题
  SourcesConfig sources;                        // sources.yaml（缺失时使用默认值）
  std::string config_dir;                       // 配置目录绝对/相对路径
};

// 从配置目录加载 links.yaml / roles.yaml / protocol_limits.yaml / topic_map.yaml
// 任一文件缺失或字段非法时返回 false，error 给出文件与字段位置
bool LoadToolConfig(const std::string& config_dir, ToolConfig* config, std::string* error = nullptr);

}  // namespace rm27

#endif  // RM27_PROTOCOL__CONFIG_HPP_
