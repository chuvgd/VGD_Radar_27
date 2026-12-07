#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <iomanip>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <yaml-cpp/yaml.h>

#include "ament_index_cpp/get_package_share_directory.hpp"
#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/string.hpp"

#include "radio_interface/msg/buff.hpp"
#include "radio_interface/msg/fire.hpp"
#include "radio_interface/msg/hp.hpp"
#include "radio_interface/msg/position.hpp"
#include "radio_interface/msg/state.hpp"
#include "vision_interface/msg/match_info.hpp"
#include "vision_interface/msg/radar2_sentry.hpp"

#include "rm27_protocol/command_def.hpp"
#include "rm27_protocol/commands.hpp"
#include "rm27_protocol/config.hpp"
#include "rm27_protocol/frame.hpp"
#include "rm27_protocol/ids.hpp"
#include "rm27_protocol/rate_limiter.hpp"
#include "rm27_protocol/serial_port.hpp"

#include "rm27_referee_interfaces/msg/enemy_buff_status.hpp"
#include "rm27_referee_interfaces/msg/opponent_ammo.hpp"
#include "rm27_referee_interfaces/msg/opponent_hp.hpp"
#include "rm27_referee_interfaces/msg/opponent_macro_status.hpp"
#include "rm27_referee_interfaces/msg/opponent_position.hpp"
#include "rm27_referee_interfaces/msg/opponent_wave_key.hpp"
#include "rm27_referee_interfaces/msg/radar_decision.hpp"
#include "rm27_referee_interfaces/msg/radar_info.hpp"
#include "rm27_referee_interfaces/msg/referee_frame.hpp"
#include "rm27_referee_interfaces/srv/apply_forward_rules.hpp"
#include "rm27_referee_interfaces/srv/send_raw_frame.hpp"

namespace {

using SteadyTime = std::chrono::steady_clock::time_point;

constexpr size_t kReadChunk = 4096;
constexpr auto kPollPeriod = std::chrono::milliseconds(10);
constexpr auto kReconnectPeriod = std::chrono::seconds(2);
constexpr auto kStatWindow = std::chrono::seconds(1);

constexpr uint16_t kCmdMapRobotData = 0x0305;
constexpr uint16_t kCmdRobotInteraction = 0x0301;
constexpr uint16_t kCmdCustomInfo = 0x0308;
constexpr uint16_t kCmdOpponentPosition = 0x0A01;
constexpr uint16_t kCmdOpponentHp = 0x0A02;
constexpr uint16_t kCmdOpponentAmmo = 0x0A03;
constexpr uint16_t kCmdOpponentMacroStatus = 0x0A04;
constexpr uint16_t kCmdOpponentBuff = 0x0A05;
constexpr uint16_t kCmdOpponentWaveKey = 0x0A06;
constexpr uint16_t kCmdRadarInfo = 0x020E;

constexpr const char* kTopicRadar2Sentry = "/Radar2Sentry";
constexpr const char* kTopicRobotPosition = "/robot_position";
constexpr const char* kTopicRadioHp = "/radio_hp";
constexpr const char* kTopicRadioFire = "/radio_fire";
constexpr const char* kTopicRadioBuff = "/radio_buff";
constexpr const char* kTopicRadioState = "/radio_state";
constexpr const char* kTopicMatchInfo = "/match_info";
constexpr const char* kTopicEnemyBuffStatus = "/EnemyBuffStatus";
constexpr const char* kTopicOpponentPosition = "/referee/opponent_position";
constexpr const char* kTopicOpponentHp = "/referee/opponent_hp";
constexpr const char* kTopicOpponentAmmo = "/referee/opponent_ammo";
constexpr const char* kTopicOpponentMacroStatus = "/referee/opponent_macro_status";
constexpr const char* kTopicOpponentWaveKey = "/referee/opponent_wave_key";
constexpr const char* kTopicRadarDecision = "/referee/radar_decision";
constexpr const char* kTopicRadarInfo = "/referee/radar_info";

// 链路名 -> RefereeFrame.link 的取值（0 常规串口、1 雷达无线、2 图传）
uint8_t LinkIndex(const std::string& name) {
  if (name == "radar_wireless") {
    return 1;
  }
  if (name == "video") {
    return 2;
  }
  return 0;
}

std::string HexId(uint16_t id) {
  std::ostringstream oss;
  oss << "0x" << std::uppercase << std::hex << std::setfill('0') << std::setw(4) << id;
  return oss.str();
}

std::string Number(double value) {
  std::ostringstream oss;
  oss << std::fixed << std::setprecision(1) << value;
  return oss.str();
}

// 话题坐标 -> 协议 cm 坐标；(0,0) 表示未发送该机器人位置
rm27::SlotPosition ToSlotPosition(float x, float y, bool source_is_meter) {
  rm27::SlotPosition position;
  if (!std::isfinite(x) || !std::isfinite(y)) {
    return position;
  }
  const double scale = source_is_meter ? 100.0 : 1.0;
  const double cx = std::round(static_cast<double>(x) * scale);
  const double cy = std::round(static_cast<double>(y) * scale);
  if (cx == 0.0 && cy == 0.0) {
    return position;
  }
  position.x_cm = static_cast<uint16_t>(std::clamp(cx, 0.0, 65535.0));
  position.y_cm = static_cast<uint16_t>(std::clamp(cy, 0.0, 65535.0));
  return position;
}

uint16_t ReadU16(const std::vector<uint8_t>& data, size_t offset) {
  return static_cast<uint16_t>(
    static_cast<uint16_t>(data[offset]) |
    (static_cast<uint16_t>(data[offset + 1]) << 8U));
}

void SetBit(uint32_t* value, int bit, bool on) {
  if (on) {
    *value |= (1U << static_cast<uint32_t>(bit));
  }
}

// 解析 YAML 中的十进制整数或 "0x0305" 字符串
bool ParseU16Node(const YAML::Node& node, uint16_t* out) {
  if (!node || !node.IsScalar()) {
    return false;
  }
  try {
    const unsigned long value = std::stoul(node.Scalar(), nullptr, 0);
    if (value > 0xFFFFUL) {
      return false;
    }
    *out = static_cast<uint16_t>(value);
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

bool ParseJsonU16(const nlohmann::json& node, uint16_t* out) {
  try {
    if (node.is_number_integer() || node.is_number_unsigned()) {
      const long long value = node.get<long long>();
      if (value < 0 || value > 0xFFFFLL) {
        return false;
      }
      *out = static_cast<uint16_t>(value);
      return true;
    }
    if (node.is_string()) {
      const unsigned long value = std::stoul(node.get<std::string>(), nullptr, 0);
      if (value > 0xFFFFUL) {
        return false;
      }
      *out = static_cast<uint16_t>(value);
      return true;
    }
  } catch (const std::exception&) {
    return false;
  }
  return false;
}

bool IsForwardSource(const std::string& source) {
  return source == kTopicRadar2Sentry || source == kTopicRobotPosition ||
         source == kTopicRadioHp || source == kTopicRadioFire ||
         source == kTopicRadioBuff || source == kTopicRadioState ||
         source == kTopicEnemyBuffStatus || source == kTopicOpponentPosition ||
         source == kTopicOpponentHp || source == kTopicOpponentAmmo ||
         source == kTopicOpponentMacroStatus || source == kTopicOpponentWaveKey ||
         source == kTopicRadarDecision || source == kTopicRadarInfo;
}

std::string SupportedSourceList() {
  return "/Radar2Sentry, /robot_position, /radio_hp, /radio_fire, /radio_buff, "
         "/radio_state, /EnemyBuffStatus, /referee/opponent_position, "
         "/referee/opponent_hp, /referee/opponent_ammo, "
         "/referee/opponent_macro_status, /referee/opponent_wave_key, "
         "/referee/radar_decision, /referee/radar_info";
}

bool SourceAllowsCmd(const std::string& source, uint16_t cmd_id) {
  if (source == kTopicRadar2Sentry) {
    return cmd_id == kCmdMapRobotData;
  }
  if (source == kTopicRobotPosition) {
    return cmd_id == kCmdOpponentPosition;
  }
  if (source == kTopicRadioHp) {
    return cmd_id == kCmdOpponentHp;
  }
  if (source == kTopicRadioFire) {
    return cmd_id == kCmdOpponentAmmo;
  }
  if (source == kTopicRadioBuff || source == kTopicEnemyBuffStatus) {
    return cmd_id == kCmdOpponentBuff || cmd_id == kCmdRobotInteraction;
  }
  if (source == kTopicRadioState) {
    return cmd_id == kCmdOpponentMacroStatus;
  }
  if (source == kTopicOpponentPosition) {
    return cmd_id == kCmdOpponentPosition;
  }
  if (source == kTopicOpponentHp) {
    return cmd_id == kCmdOpponentHp;
  }
  if (source == kTopicOpponentAmmo) {
    return cmd_id == kCmdOpponentAmmo;
  }
  if (source == kTopicOpponentMacroStatus) {
    return cmd_id == kCmdOpponentMacroStatus;
  }
  if (source == kTopicOpponentWaveKey) {
    return cmd_id == kCmdOpponentWaveKey;
  }
  if (source == kTopicRadarDecision) {
    return cmd_id == kCmdRobotInteraction;
  }
  if (source == kTopicRadarInfo) {
    return cmd_id == kCmdRadarInfo;
  }
  return false;
}

}  // namespace

// 多机通信节点：订阅雷达/无线电话题，按转发规则组 2027 协议帧写串口。
// 每条串口链路一个进程实例，由参数 link 选择 radar_serial / sentry_serial。
class Rm27CommNode : public rclcpp::Node {
 public:
  Rm27CommNode() : Node("rm27_comm_node") {
    config_dir_ = declare_parameter<std::string>("config_dir", "");
    link_name_ = declare_parameter<std::string>("link", "radar_serial");

    if (config_dir_.empty()) {
      config_dir_ = ament_index_cpp::get_package_share_directory("rm27_referee_node") + "/config";
    }

    std::string error;
    if (!rm27::LoadToolConfig(config_dir_, &config_, &error)) {
      RCLCPP_FATAL(get_logger(), "加载配置失败: %s", error.c_str());
      throw std::runtime_error(error);
    }

    const auto it = config_.links.find(link_name_);
    if (it == config_.links.end()) {
      RCLCPP_FATAL(get_logger(), "links.yaml 中不存在链路 '%s'", link_name_.c_str());
      throw std::runtime_error("unknown link: " + link_name_);
    }
    if (it->second.type != "serial") {
      RCLCPP_FATAL(
        get_logger(), "链路 '%s' 的类型是 '%s'，本节点只支持 serial",
        link_name_.c_str(), it->second.type.c_str());
      throw std::runtime_error("link is not serial: " + link_name_);
    }
    link_ = it->second;
    link_index_ = LinkIndex(link_.name);

    // 可选：临时覆盖 links.yaml 中的设备名（例如改用虚拟串口做联调）
    const std::string device_override = declare_parameter<std::string>("device", "");
    if (!device_override.empty()) {
      link_.device = device_override;
    }

    frame_pub_ = create_publisher<rm27_referee_interfaces::msg::RefereeFrame>("/referee/frame", 100);
    status_pub_ = create_publisher<std_msgs::msg::String>("/referee/link_status", 10);

    service_name_ = "/referee/" + link_.name + "/send_raw_frame";
    send_srv_ = create_service<rm27_referee_interfaces::srv::SendRawFrame>(
      service_name_,
      [this](
        const std::shared_ptr<rm27_referee_interfaces::srv::SendRawFrame::Request> request,
        std::shared_ptr<rm27_referee_interfaces::srv::SendRawFrame::Response> response) {
        HandleSend(request, response);
      });

    rules_service_name_ = "/referee/" + link_.name + "/apply_forward_rules";
    rules_srv_ = create_service<rm27_referee_interfaces::srv::ApplyForwardRules>(
      rules_service_name_,
      [this](
        const std::shared_ptr<rm27_referee_interfaces::srv::ApplyForwardRules::Request> request,
        std::shared_ptr<rm27_referee_interfaces::srv::ApplyForwardRules::Response> response) {
        HandleApplyRules(request, response);
      });

    InitSubscriptions();
    LoadRulesFromConfig();

    RCLCPP_INFO(
      get_logger(), "多机通信节点 %s (%s @ %d)，配置目录 %s，规则服务 %s",
      link_.name.c_str(), link_.device.c_str(), link_.baud_rate, config_dir_.c_str(),
      rules_service_name_.c_str());

    timer_ = create_wall_timer(kPollPeriod, [this]() { Tick(); });
  }

 private:
  // 同一命令只保留一个手动周期发送任务，重复请求会覆盖
  struct TxJob {
    uint16_t cmd_id{0};
    std::vector<uint8_t> data;
    std::chrono::milliseconds period{100};
    SteadyTime next_due{};
    rm27::RateLimiter limiter;
  };

  // 源话题缓存：最新消息 + 本地接收时间
  template <typename MsgT>
  struct SourceBuffer {
    typename MsgT::SharedPtr msg;
    SteadyTime stamp{};
    uint64_t received{0};
  };

  struct ForwardRule {
    std::string name;
    std::string source;
    uint16_t cmd_id{0};
    uint16_t sub_id{0};
    int receiver_slot{-1};
    bool enabled{true};
    double rate_hz{1.0};
    double requested_rate_hz{1.0};  // 配置原始请求频率，用于提示降频
    bool rate_clamped{false};       // 是否因协议上限被降频
    int stale_ms{1000};          // 源数据超过该时长未更新则暂停转发
    SteadyTime next_due{};       // 绝对节拍，避免 10ms 轮询累积漂移

    // 运行时统计
    SteadyTime last_send{};
    uint64_t received{0};
    uint64_t forwarded{0};
    uint64_t dropped{0};
    double latency_ms{0.0};
    std::deque<SteadyTime> forward_times;
  };

  // ---------------- 订阅与源缓存 ----------------

  void InitSubscriptions() {
    // 统一使用 SensorDataQoS（best effort），可同时兼容 reliable / best effort 发布方
    SubscribeSource(kTopicRadar2Sentry, &radar_map_);
    SubscribeSource(kTopicRobotPosition, &robot_position_);
    SubscribeSource(kTopicRadioHp, &radio_hp_);
    SubscribeSource(kTopicRadioFire, &radio_fire_);
    SubscribeSource(kTopicRadioBuff, &radio_buff_);
    SubscribeSource(kTopicRadioState, &radio_state_);
    SubscribeSource(kTopicMatchInfo, &match_info_);
    SubscribeSource(kTopicEnemyBuffStatus, &enemy_buff_status_);
    SubscribeSource(kTopicOpponentPosition, &opponent_position_);
    SubscribeSource(kTopicOpponentHp, &opponent_hp_);
    SubscribeSource(kTopicOpponentAmmo, &opponent_ammo_);
    SubscribeSource(kTopicOpponentMacroStatus, &opponent_macro_status_);
    SubscribeSource(kTopicOpponentWaveKey, &opponent_wave_key_);
    SubscribeSource(kTopicRadarDecision, &radar_decision_);
    SubscribeSource(kTopicRadarInfo, &radar_info_);
  }

  template <typename MsgT>
  void SubscribeSource(const std::string& topic, SourceBuffer<MsgT>* buffer) {
    auto sub = create_subscription<MsgT>(
      topic, rclcpp::SensorDataQoS(),
      [this, topic, buffer](typename MsgT::SharedPtr msg) {
        buffer->msg = msg;
        buffer->stamp = std::chrono::steady_clock::now();
        ++buffer->received;
        NotifySource(topic);
      });
    source_subs_.push_back(sub);
  }

  void NotifySource(const std::string& topic) {
    const SteadyTime now = std::chrono::steady_clock::now();
    auto& arrivals = source_arrivals_[topic];
    arrivals.push_back(now);
    while (!arrivals.empty() && now - arrivals.front() > kStatWindow) {
      arrivals.pop_front();
    }
    for (auto& rule : rules_) {
      if (rule.source == topic) {
        ++rule.received;
      }
    }
  }

  template <typename MsgT>
  static bool SourceReady(const SourceBuffer<MsgT>& buffer, SteadyTime* stamp) {
    if (!buffer.msg) {
      return false;
    }
    *stamp = buffer.stamp;
    return true;
  }

  bool FindSourceStamp(const std::string& source, SteadyTime* stamp) const {
    if (source == kTopicRadar2Sentry) {
      return SourceReady(radar_map_, stamp);
    }
    if (source == kTopicRobotPosition) {
      return SourceReady(robot_position_, stamp);
    }
    if (source == kTopicRadioHp) {
      return SourceReady(radio_hp_, stamp);
    }
    if (source == kTopicRadioFire) {
      return SourceReady(radio_fire_, stamp);
    }
    if (source == kTopicRadioBuff) {
      return SourceReady(radio_buff_, stamp);
    }
    if (source == kTopicRadioState) {
      return SourceReady(radio_state_, stamp);
    }
    if (source == kTopicEnemyBuffStatus) {
      return SourceReady(enemy_buff_status_, stamp);
    }
    if (source == kTopicOpponentPosition) {
      return SourceReady(opponent_position_, stamp);
    }
    if (source == kTopicOpponentHp) {
      return SourceReady(opponent_hp_, stamp);
    }
    if (source == kTopicOpponentAmmo) {
      return SourceReady(opponent_ammo_, stamp);
    }
    if (source == kTopicOpponentMacroStatus) {
      return SourceReady(opponent_macro_status_, stamp);
    }
    if (source == kTopicOpponentWaveKey) {
      return SourceReady(opponent_wave_key_, stamp);
    }
    if (source == kTopicRadarDecision) {
      return SourceReady(radar_decision_, stamp);
    }
    if (source == kTopicRadarInfo) {
      return SourceReady(radar_info_, stamp);
    }
    return false;
  }

  double SourceHz(const std::string& source, SteadyTime now) {
    auto it = source_arrivals_.find(source);
    if (it == source_arrivals_.end()) {
      return 0.0;
    }
    auto& arrivals = it->second;
    while (!arrivals.empty() && now - arrivals.front() > kStatWindow) {
      arrivals.pop_front();
    }
    return static_cast<double>(arrivals.size());
  }

  // ---------------- 规则加载与校验 ----------------

  void LoadRulesFromConfig() {
    const std::string path = config_dir_ + "/comm_rules.yaml";
    YAML::Node root;
    try {
      root = YAML::LoadFile(path);
    } catch (const std::exception& e) {
      RCLCPP_WARN(get_logger(), "未加载 comm_rules.yaml: %s", e.what());
      return;
    }

    const YAML::Node links = root["links"];
    if (!links || !links.IsMap() || !links[link_.name]) {
      RCLCPP_WARN(get_logger(), "comm_rules.yaml 中没有链路 '%s' 的规则", link_.name.c_str());
      return;
    }
    const YAML::Node rules = links[link_.name]["rules"];
    if (!rules || !rules.IsSequence()) {
      RCLCPP_WARN(get_logger(), "comm_rules.yaml: links.%s.rules 不是序列", link_.name.c_str());
      return;
    }

    std::vector<ForwardRule> loaded;
    size_t index = 0;
    for (const auto& node : rules) {
      ForwardRule rule;
      std::string error;
      if (!ParseRuleYaml(node, index, &rule, &error) ||
          !ValidateRule(&rule, &error))
      {
        RCLCPP_WARN(
          get_logger(), "跳过第 %zu 条转发规则: %s", index, error.c_str());
        ++index;
        continue;
      }
      loaded.push_back(std::move(rule));
      ++index;
    }

    rules_ = std::move(loaded);
    ResetForwardStats();
    RCLCPP_INFO(
      get_logger(), "从 %s 加载 %zu 条转发规则", path.c_str(), rules_.size());
    for (const auto& rule : rules_) {
      if (rule.rate_clamped) {
        RCLCPP_WARN(
          get_logger(), "规则 %s 请求 %s Hz 超过协议上限，已降为 %s Hz",
          rule.name.c_str(), Number(rule.requested_rate_hz).c_str(),
          Number(rule.rate_hz).c_str());
      }
    }
  }

  static bool ParseRuleYaml(
    const YAML::Node& node, size_t index, ForwardRule* rule, std::string* error) {
    if (!node.IsMap()) {
      *error = "规则不是映射";
      return false;
    }
    try {
      rule->name = node["name"]
        ? node["name"].as<std::string>()
        : "rule_" + std::to_string(index);
      if (!node["source"]) {
        *error = "缺少 source";
        return false;
      }
      rule->source = node["source"].as<std::string>();
      if (!node["cmd_id"] || !ParseU16Node(node["cmd_id"], &rule->cmd_id)) {
        *error = "cmd_id 缺失或非法";
        return false;
      }
      if (node["sub_id"] && !ParseU16Node(node["sub_id"], &rule->sub_id)) {
        *error = "sub_id 非法";
        return false;
      }
      if (node["receiver_slot"]) {
        rule->receiver_slot = node["receiver_slot"].as<int>();
      }
      if (node["enabled"]) {
        rule->enabled = node["enabled"].as<bool>();
      }
      if (node["rate_hz"]) {
        rule->rate_hz = node["rate_hz"].as<double>();
      }
      if (node["stale_ms"]) {
        rule->stale_ms = node["stale_ms"].as<int>();
      }
    } catch (const std::exception& e) {
      *error = std::string("字段解析失败: ") + e.what();
      return false;
    }
    return true;
  }

  static bool ParseRuleJson(
    const nlohmann::json& node, size_t index, ForwardRule* rule, std::string* error) {
    if (!node.is_object()) {
      *error = "规则不是 JSON 对象";
      return false;
    }
    try {
      if (node.contains("name") && node["name"].is_string()) {
        rule->name = node["name"].get<std::string>();
      } else {
        rule->name = "rule_" + std::to_string(index);
      }
      if (!node.contains("source") || !node["source"].is_string()) {
        *error = "缺少字符串字段 source";
        return false;
      }
      rule->source = node["source"].get<std::string>();
      if (!node.contains("cmd_id") || !ParseJsonU16(node["cmd_id"], &rule->cmd_id)) {
        *error = "cmd_id 缺失或非法";
        return false;
      }
      if (node.contains("sub_id") && !ParseJsonU16(node["sub_id"], &rule->sub_id)) {
        *error = "sub_id 非法";
        return false;
      }
      if (node.contains("receiver_slot") && !node["receiver_slot"].is_null()) {
        if (!node["receiver_slot"].is_number_integer()) {
          *error = "receiver_slot 必须是整数";
          return false;
        }
        rule->receiver_slot = node["receiver_slot"].get<int>();
      }
      if (node.contains("enabled") && !node["enabled"].is_null()) {
        if (!node["enabled"].is_boolean()) {
          *error = "enabled 必须是布尔值";
          return false;
        }
        rule->enabled = node["enabled"].get<bool>();
      }
      if (node.contains("rate_hz") && !node["rate_hz"].is_null()) {
        if (!node["rate_hz"].is_number()) {
          *error = "rate_hz 必须是数字";
          return false;
        }
        rule->rate_hz = node["rate_hz"].get<double>();
      }
      if (node.contains("stale_ms") && !node["stale_ms"].is_null()) {
        if (!node["stale_ms"].is_number_integer()) {
          *error = "stale_ms 必须是整数";
          return false;
        }
        rule->stale_ms = node["stale_ms"].get<int>();
      }
    } catch (const std::exception& e) {
      *error = std::string("字段解析失败: ") + e.what();
      return false;
    }
    return true;
  }

  static bool ValidateRule(ForwardRule* rule, std::string* error) {
    if (!IsForwardSource(rule->source)) {
      *error = "未知 source '" + rule->source + "'，支持: " + SupportedSourceList();
      return false;
    }
    if (!SourceAllowsCmd(rule->source, rule->cmd_id)) {
      *error = "源 " + rule->source + " 不支持命令 " + HexId(rule->cmd_id);
      return false;
    }
    if (!std::isfinite(rule->rate_hz) || rule->rate_hz <= 0.0) {
      *error = "rate_hz 必须为正数";
      return false;
    }
    if (rule->stale_ms <= 0) {
      *error = "stale_ms 必须为正数";
      return false;
    }
    // 按协议上限限制转发频率，避免配置写错导致链路上行违规
    rule->requested_rate_hz = rule->rate_hz;
    rule->rate_clamped = false;
    const rm27::CommandDef* def = rm27::FindCommand(rule->cmd_id);
    if (def != nullptr) {
      if (def->max_rate_hz <= 0.0F) {
        *error = "命令 " + HexId(rule->cmd_id) + " 为事件触发，不支持周期转发";
        return false;
      }
      if (rule->rate_hz > def->max_rate_hz) {
        rule->rate_hz = def->max_rate_hz;
        rule->rate_clamped = true;
      }
    }
    if (rule->cmd_id == kCmdRobotInteraction) {
      if (rule->sub_id == 0) {
        rule->sub_id = rule->source == kTopicRadarDecision
          ? rm27::kSubIdRadarDecision
          : rm27::kSubIdEnemyBuffForward;
      }
      if (rule->sub_id == rm27::kSubIdRadarDecision) {
        // 0x0121 的接收者是裁判系统服务器，不使用机器人槽位
        if (rule->source != kTopicRadarDecision) {
          *error = "0x0121 只能由 " + std::string(kTopicRadarDecision) + " 转发";
          return false;
        }
        rule->receiver_slot = -1;
      } else if (rule->sub_id == rm27::kSubIdEnemyBuffForward) {
        if (rule->receiver_slot < 0 || rule->receiver_slot >= rm27::kSlotCount) {
          *error = "0x02A0 规则需要 receiver_slot 0~3";
          return false;
        }
      } else {
        *error = "0x0301 转发仅支持子 ID 0x02A0 / 0x0121";
        return false;
      }
    } else if (rule->sub_id != 0) {
      *error = "sub_id 仅 0x0301 使用";
      return false;
    }
    return true;
  }

  void HandleApplyRules(
    const std::shared_ptr<rm27_referee_interfaces::srv::ApplyForwardRules::Request> request,
    std::shared_ptr<rm27_referee_interfaces::srv::ApplyForwardRules::Response> response) {
    response->accepted = false;

    nlohmann::json root;
    try {
      root = nlohmann::json::parse(request->rules_json);
    } catch (const std::exception& e) {
      response->message = std::string("非法 JSON: ") + e.what();
      return;
    }
    if (!root.is_object() || !root.contains("rules") || !root["rules"].is_array()) {
      response->message = "JSON 缺少数组字段 rules";
      return;
    }

    std::vector<ForwardRule> parsed;
    size_t index = 0;
    for (const auto& node : root["rules"]) {
      ForwardRule rule;
      std::string error;
      if (!ParseRuleJson(node, index, &rule, &error) ||
          !ValidateRule(&rule, &error))
      {
        response->message = "第 " + std::to_string(index) + " 条规则非法: " + error;
        return;
      }
      parsed.push_back(std::move(rule));
      ++index;
    }

    rules_ = std::move(parsed);
    ResetForwardStats();
    response->accepted = true;

    std::string message = "已应用 " + std::to_string(rules_.size()) + " 条转发规则";
    std::string clamped;
    for (const auto& rule : rules_) {
      if (!rule.rate_clamped) {
        continue;
      }
      if (!clamped.empty()) {
        clamped += "；";
      }
      clamped += rule.name + " 请求 " + Number(rule.requested_rate_hz) + " Hz → 生效 " +
        Number(rule.rate_hz) + " Hz（协议上限）";
    }
    if (!clamped.empty()) {
      message += "。已降频：" + clamped;
    }
    response->message = message;
  }

  void ResetForwardStats() {
    forward_latency_sum_ms_ = 0.0;
    forward_latency_count_ = 0;
    forward_latency_max_ms_ = 0.0;
    cmd_limiters_.clear();
    for (auto& rule : rules_) {
      rule.last_send = SteadyTime{};
      rule.next_due = SteadyTime{};
      rule.received = 0;
      rule.forwarded = 0;
      rule.dropped = 0;
      rule.latency_ms = 0.0;
      rule.forward_times.clear();
    }
  }

  // ---------------- 组帧 ----------------

  uint16_t LocalSenderId() const {
    if (link_.name.find("radar") != std::string::npos) {
      return config_.roles.radar_id;
    }
    if (link_.name.find("sentry") != std::string::npos) {
      return config_.roles.sentry_id;
    }
    return config_.roles.radar_id;
  }

  // 把 0x0A05 内容装入 0x0301 子 ID 0x02A0
  bool WrapInteraction(
    const ForwardRule& rule, const std::vector<uint8_t>& content,
    std::vector<uint8_t>* data, std::string* error) const {
    rm27::InteractionHeader header;
    header.data_cmd_id = rule.sub_id;
    header.sender_id = LocalSenderId();
    header.receiver_id = rule.sub_id == rm27::kSubIdRadarDecision
      ? rm27::kIdServer
      : config_.roles.RobotId(rule.receiver_slot);
    return rm27::PackInteractionSubId(
      rule.sub_id, header, content.data(), content.size(), data, error);
  }

  bool BuildPayload(
    const ForwardRule& rule, std::vector<uint8_t>* data, std::string* error) const {
    if (rule.source == kTopicRadar2Sentry) {
      if (!radar_map_.msg) {
        *error = "源数据不存在";
        return false;
      }
      rm27::MapRobotData value;
      const int* slots = config_.sources.radar_map.slot_indices;
      for (int slot = 0; slot < rm27::kSlotCount; ++slot) {
        const int index = slots[slot];
        value.opponent[slot] = ToSlotPosition(
          radar_map_.msg->radar_enemy_x[index], radar_map_.msg->radar_enemy_y[index], true);
        value.ally[slot] = ToSlotPosition(
          radar_map_.msg->radar_ally_x[index], radar_map_.msg->radar_ally_y[index], true);
      }
      return rm27::PackMapRobotData(value, data, error);
    }

    if (rule.source == kTopicRobotPosition) {
      if (!robot_position_.msg) {
        *error = "源数据不存在";
        return false;
      }
      rm27::OpponentPosition value;
      for (int slot = 0; slot < rm27::kSlotCount; ++slot) {
        const int index = rm27::kLegacySlotIndex6[slot];
        value.opponent[slot].x_cm = robot_position_.msg->x[index];
        value.opponent[slot].y_cm = robot_position_.msg->y[index];
      }
      return rm27::PackOpponentPosition(value, data, error);
    }

    if (rule.source == kTopicRadioHp) {
      if (!radio_hp_.msg) {
        *error = "源数据不存在";
        return false;
      }
      rm27::OpponentHp value;
      for (int slot = 0; slot < rm27::kSlotCount; ++slot) {
        value.hp[slot] = radio_hp_.msg->hp[rm27::kLegacySlotIndex6[slot]];
      }
      return rm27::PackOpponentHp(value, data, error);
    }

    if (rule.source == kTopicRadioFire) {
      if (!radio_fire_.msg) {
        *error = "源数据不存在";
        return false;
      }
      // 旧 /radio_fire 为 2026 五槽布局：0 重装、1 保留、2 3号、3 4号、4 哨兵
      rm27::OpponentAmmo value;
      for (int slot = 0; slot < rm27::kSlotCount; ++slot) {
        value.allowed_ammo[slot] = radio_fire_.msg->fire[rm27::kLegacySlotIndex5[slot]];
      }
      return rm27::PackOpponentAmmo(value, data, error);
    }

    if (rule.source == kTopicRadioBuff) {
      if (!radio_buff_.msg) {
        *error = "源数据不存在";
        return false;
      }
      rm27::OpponentBuffStatus buff;
      for (int slot = 0; slot < rm27::kSlotCount; ++slot) {
        const int index = rm27::kLegacySlotIndex5[slot];
        buff.buff[slot].health_regen_percent = radio_buff_.msg->heal[index];
        buff.buff[slot].cooling_boost = radio_buff_.msg->cooldown[index];
        buff.buff[slot].defense_boost_percent = radio_buff_.msg->defence[index];
        buff.buff[slot].defense_debuff_percent = radio_buff_.msg->undefence[index];
        buff.buff[slot].attack_boost_percent = radio_buff_.msg->attack[index];
        buff.main_state[slot] = static_cast<rm27::MainState>(
          std::min<uint8_t>(radio_buff_.msg->main_posture[index], 3));
      }
      buff.sentry_posture = radio_buff_.msg->sentry_posture;

      std::vector<uint8_t> content;
      if (!rm27::PackOpponentBuffStatus(buff, &content, error)) {
        return false;
      }
      if (rule.cmd_id == kCmdOpponentBuff) {
        *data = std::move(content);
        return true;
      }
      return WrapInteraction(rule, content, data, error);
    }

    if (rule.source == kTopicRadioState) {
      if (!radio_state_.msg) {
        *error = "源数据不存在";
        return false;
      }
      rm27::OpponentMacroStatus value;
      value.remaining_coin = radio_state_.msg->remaining_coin;
      value.total_coin = radio_state_.msg->total_coin;

      // 旧 /radio_state 字段为离散状态，0x0A04 为位域；这里做 lossy 近似还原：
      //   buff_status：补给区 bit0，基地 bit7-9（非 0 记 1），制高点 bit13，
      //                中央高地 bit14-15，前哨 bit18-20（上限 3）
      uint32_t buff = 0;
      SetBit(&buff, 0, radio_state_.msg->supply_area_occupied != 0);
      SetBit(&buff, 7, radio_state_.msg->base_gain_occupied != 0);
      SetBit(&buff, 13, radio_state_.msg->trapezoid_highland_occupied != 0);
      buff |= (static_cast<uint32_t>(radio_state_.msg->central_highland_status) & 0x3U) << 14U;
      buff |= (static_cast<uint32_t>(
        std::min<uint8_t>(radio_state_.msg->front_sentry_gain_status, 3)) & 0x7U) << 18U;
      value.buff_status = buff;

      // crossing_status：旧字段没有精确位号，按通道检测顺序放在 bit0~bit6（lossy）
      uint32_t crossing = 0;
      SetBit(&crossing, 0, radio_state_.msg->enemy_front_channel_detected != 0);
      SetBit(&crossing, 1, radio_state_.msg->enemy_back_channel_detected != 0);
      SetBit(&crossing, 2, radio_state_.msg->own_front_channel_detected != 0);
      SetBit(&crossing, 3, radio_state_.msg->own_back_channel_detected != 0);
      SetBit(&crossing, 4, radio_state_.msg->highland_upper_detected != 0);
      SetBit(&crossing, 5, radio_state_.msg->flying_slope_back_detected != 0);
      SetBit(&crossing, 6, radio_state_.msg->highway_upper_detected != 0);
      value.crossing_status = crossing;

      return rm27::PackOpponentMacroStatus(value, data, error);
    }

    if (rule.source == kTopicEnemyBuffStatus) {
      if (!enemy_buff_status_.msg) {
        *error = "源数据不存在";
        return false;
      }
      rm27::OpponentBuffStatus buff;
      for (int slot = 0; slot < rm27::kSlotCount; ++slot) {
        if (enemy_buff_status_.msg->valid[slot] == 0) {
          continue;
        }
        buff.buff[slot].health_regen_percent = enemy_buff_status_.msg->health_regen[slot];
        buff.buff[slot].cooling_boost = enemy_buff_status_.msg->cooling_boost[slot];
        buff.buff[slot].defense_boost_percent = enemy_buff_status_.msg->defense_boost[slot];
        buff.buff[slot].defense_debuff_percent = enemy_buff_status_.msg->defense_debuff[slot];
        buff.buff[slot].attack_boost_percent = enemy_buff_status_.msg->attack_boost[slot];
        buff.main_state[slot] = static_cast<rm27::MainState>(
          std::min<uint8_t>(enemy_buff_status_.msg->main_state[slot], 3));
      }
      buff.sentry_posture = enemy_buff_status_.msg->sentry_posture;
      buff.fortify_center_x_mm = enemy_buff_status_.msg->fortify_center_x;
      buff.fortify_center_y_mm = enemy_buff_status_.msg->fortify_center_y;
      buff.fortify_radius_mm = enemy_buff_status_.msg->fortify_radius;

      std::vector<uint8_t> content;
      if (!rm27::PackOpponentBuffStatus(buff, &content, error)) {
        return false;
      }
      if (rule.cmd_id == kCmdOpponentBuff) {
        *data = std::move(content);
        return true;
      }
      return WrapInteraction(rule, content, data, error);
    }

    if (rule.source == kTopicOpponentPosition) {
      if (!opponent_position_.msg) {
        *error = "源数据不存在";
        return false;
      }
      rm27::OpponentPosition value;
      for (int slot = 0; slot < rm27::kSlotCount; ++slot) {
        value.opponent[slot].x_cm = opponent_position_.msg->x_cm[slot];
        value.opponent[slot].y_cm = opponent_position_.msg->y_cm[slot];
      }
      return rm27::PackOpponentPosition(value, data, error);
    }

    if (rule.source == kTopicOpponentHp) {
      if (!opponent_hp_.msg) {
        *error = "源数据不存在";
        return false;
      }
      rm27::OpponentHp value;
      for (int slot = 0; slot < rm27::kSlotCount; ++slot) {
        value.hp[slot] = opponent_hp_.msg->hp[slot];
      }
      return rm27::PackOpponentHp(value, data, error);
    }

    if (rule.source == kTopicOpponentAmmo) {
      if (!opponent_ammo_.msg) {
        *error = "源数据不存在";
        return false;
      }
      rm27::OpponentAmmo value;
      for (int slot = 0; slot < rm27::kSlotCount; ++slot) {
        value.allowed_ammo[slot] = opponent_ammo_.msg->allowed_ammo[slot];
      }
      return rm27::PackOpponentAmmo(value, data, error);
    }

    if (rule.source == kTopicOpponentMacroStatus) {
      if (!opponent_macro_status_.msg) {
        *error = "源数据不存在";
        return false;
      }
      rm27::OpponentMacroStatus value;
      value.remaining_coin = opponent_macro_status_.msg->remaining_coin;
      value.total_coin = opponent_macro_status_.msg->total_coin;
      value.buff_status = opponent_macro_status_.msg->buff_status;
      value.crossing_status = opponent_macro_status_.msg->crossing_status;
      return rm27::PackOpponentMacroStatus(value, data, error);
    }

    if (rule.source == kTopicOpponentWaveKey) {
      if (!opponent_wave_key_.msg) {
        *error = "源数据不存在";
        return false;
      }
      rm27::OpponentWaveKey value;
      for (size_t i = 0; i < 6; ++i) {
        value.key[i] = opponent_wave_key_.msg->key[i];
      }
      return rm27::PackOpponentWaveKey(value, data, error);
    }

    if (rule.source == kTopicRadarDecision) {
      if (!radar_decision_.msg) {
        *error = "源数据不存在";
        return false;
      }
      rm27::RadarDecision value;
      value.radar_cmd = radar_decision_.msg->radar_cmd;
      value.password_cmd = radar_decision_.msg->password_cmd;
      for (size_t i = 0; i < 6; ++i) {
        value.password[i] = radar_decision_.msg->password[i];
      }
      value.armor_fortify_cmd = radar_decision_.msg->armor_fortify_cmd;
      value.fortify_center_x_mm = radar_decision_.msg->fortify_center_x;
      value.fortify_center_y_mm = radar_decision_.msg->fortify_center_y;

      std::vector<uint8_t> content;
      if (!rm27::PackRadarDecision(value, &content, error)) {
        return false;
      }
      return WrapInteraction(rule, content, data, error);
    }

    if (rule.source == kTopicRadarInfo) {
      if (!radar_info_.msg) {
        *error = "源数据不存在";
        return false;
      }
      rm27::RadarInfo value;
      value.double_vulnerability_chances = radar_info_.msg->double_vulnerability_chances;
      value.opponent_double_vulnerable = radar_info_.msg->opponent_double_vulnerable;
      value.own_encryption_level = radar_info_.msg->own_encryption_level;
      value.can_change_password = radar_info_.msg->can_change_password;
      value.fortify_active = radar_info_.msg->fortify_active;
      value.fortify_chances = radar_info_.msg->fortify_chances;
      value.fortify_center_x_mm = radar_info_.msg->fortify_center_x;
      value.fortify_center_y_mm = radar_info_.msg->fortify_center_y;
      value.fortify_radius_mm = radar_info_.msg->fortify_radius;
      return rm27::PackRadarInfo(value, data, error);
    }

    *error = "未实现的转发源: " + rule.source;
    return false;
  }

  // ---------------- 转发调度 ----------------

  void ForwardTick() {
    if (rules_.empty()) {
      return;
    }
    const SteadyTime now = std::chrono::steady_clock::now();
    for (auto& rule : rules_) {
      if (!rule.enabled) {
        continue;
      }
      SteadyTime source_stamp;
      if (!FindSourceStamp(rule.source, &source_stamp)) {
        continue;
      }
      if (now - source_stamp > std::chrono::milliseconds(rule.stale_ms)) {
        continue;
      }

      const auto period = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::duration<double>(1.0 / rule.rate_hz));
      if (rule.next_due == SteadyTime{}) {
        rule.next_due = now;
      }
      if (now < rule.next_due) {
        continue;
      }
      rule.next_due += period;
      // 定时器被长时间阻塞时不做补偿式连发
      if (now - rule.next_due > std::chrono::seconds(1)) {
        rule.next_due = now + period;
      }
      rule.last_send = now;

      // 同一命令码的所有规则共享协议级限流器（例如 0x0301 整体 <=30Hz）
      const rm27::CommandDef* def = rm27::FindCommand(rule.cmd_id);
      const double max_hz = def != nullptr ? def->max_rate_hz : 0.0F;
      if (max_hz > 0.0F) {
        rm27::RateLimiter& limiter = cmd_limiters_[rule.cmd_id];
        limiter.SetMaxHz(max_hz);
        if (!limiter.Allow(now)) {
          ++rule.dropped;
          continue;
        }
      }

      std::vector<uint8_t> data;
      std::string error;
      if (!BuildPayload(rule, &data, &error)) {
        ++rule.dropped;
        RCLCPP_WARN_THROTTLE(
          get_logger(), *get_clock(), 5000,
          "规则 %s 组帧失败: %s", rule.name.c_str(), error.c_str());
        continue;
      }
      if (!SendFrame(rule.cmd_id, data, &error)) {
        ++rule.dropped;
        RCLCPP_WARN_THROTTLE(
          get_logger(), *get_clock(), 5000,
          "规则 %s 发送失败: %s", rule.name.c_str(), error.c_str());
        continue;
      }

      const SteadyTime done = std::chrono::steady_clock::now();
      const double latency =
        std::chrono::duration<double, std::milli>(done - source_stamp).count();
      rule.latency_ms = latency;
      rule.forward_times.push_back(done);
      while (!rule.forward_times.empty() &&
             done - rule.forward_times.front() > kStatWindow)
      {
        rule.forward_times.pop_front();
      }
      ++rule.forwarded;
      forward_latency_sum_ms_ += latency;
      ++forward_latency_count_;
      forward_latency_max_ms_ = std::max(forward_latency_max_ms_, latency);
    }
  }

  double ForwardHz(ForwardRule* rule, SteadyTime now) {
    while (!rule->forward_times.empty() &&
           now - rule->forward_times.front() > kStatWindow)
    {
      rule->forward_times.pop_front();
    }
    return static_cast<double>(rule->forward_times.size());
  }

  // ---------------- 串口轮询与收发 ----------------

  void Tick() {
    if (!port_.IsOpen()) {
      TryOpen();
    }
    if (port_.IsOpen()) {
      ReadAndPublish();
    }
    RunJobs();
    ForwardTick();
    PublishStatusIfDue();
  }

  void TryOpen() {
    const SteadyTime now = std::chrono::steady_clock::now();
    if (now - last_open_attempt_ < kReconnectPeriod) {
      return;
    }
    last_open_attempt_ = now;

    std::string error;
    if (!port_.Open(link_.device, link_.baud_rate, &error)) {
      if (last_status_ != error) {
        last_status_ = error;
        RCLCPP_WARN_THROTTLE(
          get_logger(), *get_clock(), 5000, "串口未就绪: %s（每 2 秒重试）", error.c_str());
      }
      return;
    }
    parser_.Reset();
    last_status_ = "connected";
    RCLCPP_INFO(get_logger(), "串口已打开: %s", link_.device.c_str());
  }

  void ReadAndPublish() {
    uint8_t buffer[kReadChunk];
    for (;;) {
      const int n = port_.Read(buffer, sizeof(buffer));
      if (n < 0) {
        RCLCPP_ERROR_THROTTLE(get_logger(), *get_clock(), 5000, "串口读失败，关闭后重连");
        port_.Close();
        return;
      }
      if (n == 0) {
        break;
      }
      rx_bytes_ += static_cast<uint64_t>(n);
      parser_.Append(buffer, static_cast<size_t>(n));
    }

    rm27::Frame frame;
    std::string error;
    for (;;) {
      const rm27::ParseStatus status = parser_.Next(&frame, &error);
      if (status == rm27::ParseStatus::kNeedMore) {
        break;
      }
      if (status == rm27::ParseStatus::kCrcError) {
        ++crc_errors_;
        RCLCPP_DEBUG(get_logger(), "CRC 错误: %s", error.c_str());
        continue;
      }
      if (status == rm27::ParseStatus::kLengthError) {
        ++length_errors_;
        RCLCPP_DEBUG(get_logger(), "长度非法: %s", error.c_str());
        continue;
      }
      PublishFrame(frame.cmd_id, frame.seq, frame.data, 0);
      if (frame.cmd_id == kCmdOpponentBuff) {
        ++rx_enemy_buff_frames_;
      }
      ++rx_frames_;
    }
  }

  // 0x0301 / 0x0308 的收发 ID 位于 data 段内，解析出来方便 UI 显示
  static void FillIds(
    uint16_t cmd_id, const std::vector<uint8_t>& data,
    rm27_referee_interfaces::msg::RefereeFrame* msg) {
    if (cmd_id == kCmdRobotInteraction && data.size() >= 6) {
      msg->sender_id = ReadU16(data, 2);
      msg->receiver_id = ReadU16(data, 4);
    } else if (cmd_id == kCmdCustomInfo && data.size() >= 4) {
      msg->sender_id = ReadU16(data, 0);
      msg->receiver_id = ReadU16(data, 2);
    }
  }

  void PublishFrame(
    uint16_t cmd_id, uint8_t seq, const std::vector<uint8_t>& data, uint8_t direction) {
    rm27_referee_interfaces::msg::RefereeFrame msg;
    msg.stamp = now();
    msg.direction = direction;
    msg.link = link_index_;
    msg.cmd_id = cmd_id;
    msg.seq = seq;
    msg.data_len = static_cast<uint8_t>(data.size());
    msg.crc_ok = true;  // RX 由解析器过滤 CRC 错误；TX 组帧必然正确
    for (size_t i = 0; i < data.size() && i < msg.data.size(); ++i) {
      msg.data[i] = data[i];
    }
    FillIds(cmd_id, data, &msg);
    frame_pub_->publish(msg);
  }

  bool SendFrame(uint16_t cmd_id, const std::vector<uint8_t>& data, std::string* error) {
    if (!port_.IsOpen()) {
      if (error != nullptr) {
        *error = "串口未打开";
      }
      return false;
    }

    std::string encode_error;
    const std::vector<uint8_t> raw = rm27::EncodeFrame(tx_seq_, cmd_id, data, &encode_error);
    if (raw.empty()) {
      if (error != nullptr) {
        *error = encode_error;
      }
      return false;
    }
    if (!port_.WriteAll(raw.data(), raw.size(), error)) {
      return false;
    }

    ++tx_frames_;
    tx_bytes_ += raw.size();
    PublishFrame(cmd_id, tx_seq_, data, 1);
    ++tx_seq_;
    return true;
  }

  void RunJobs() {
    if (jobs_.empty()) {
      return;
    }
    const SteadyTime now = std::chrono::steady_clock::now();
    for (auto& item : jobs_) {
      TxJob& job = item.second;
      if (now < job.next_due) {
        continue;
      }
      job.next_due += job.period;
      // 定时器被长时间阻塞时不做补偿式连发，避免瞬间刷爆链路
      if (now - job.next_due > std::chrono::seconds(1)) {
        job.next_due = now + job.period;
      }
      if (!port_.IsOpen() || !job.limiter.Allow(now)) {
        continue;
      }
      std::string error;
      if (!SendFrame(job.cmd_id, job.data, &error)) {
        RCLCPP_WARN_THROTTLE(
          get_logger(), *get_clock(), 2000, "周期发送 %s 失败: %s",
          HexId(job.cmd_id).c_str(), error.c_str());
      }
    }
  }

  // ---------------- 手动发送服务 ----------------

  static bool PrepareIds(
    uint16_t cmd_id, uint16_t sender_id, uint16_t receiver_id,
    std::vector<uint8_t>* data, std::string* error) {
    if (cmd_id == kCmdRobotInteraction) {
      if (data->size() < 6) {
        *error = "0x0301 的 data 至少 6 字节（子 ID + 发送 ID + 接收 ID）";
        return false;
      }
      (*data)[2] = static_cast<uint8_t>(sender_id & 0xFFU);
      (*data)[3] = static_cast<uint8_t>((sender_id >> 8U) & 0xFFU);
      (*data)[4] = static_cast<uint8_t>(receiver_id & 0xFFU);
      (*data)[5] = static_cast<uint8_t>((receiver_id >> 8U) & 0xFFU);
    } else if (cmd_id == kCmdCustomInfo) {
      if (data->size() < 4) {
        *error = "0x0308 的 data 至少 4 字节（发送 ID + 接收 ID）";
        return false;
      }
      (*data)[0] = static_cast<uint8_t>(sender_id & 0xFFU);
      (*data)[1] = static_cast<uint8_t>((sender_id >> 8U) & 0xFFU);
      (*data)[2] = static_cast<uint8_t>(receiver_id & 0xFFU);
      (*data)[3] = static_cast<uint8_t>((receiver_id >> 8U) & 0xFFU);
    }
    return true;
  }

  void HandleSend(
    const std::shared_ptr<rm27_referee_interfaces::srv::SendRawFrame::Request> request,
    std::shared_ptr<rm27_referee_interfaces::srv::SendRawFrame::Response> response) {
    response->accepted = false;

    const uint16_t cmd_id = request->cmd_id;
    const auto limit_it = config_.limits.find(cmd_id);
    if (limit_it == config_.limits.end()) {
      response->message = "命令码 " + HexId(cmd_id) + " 未在 protocol_limits.yaml 登记";
      return;
    }
    const rm27::ProtocolLimit& limit = limit_it->second;
    if (std::find(limit.allowed_links.begin(), limit.allowed_links.end(), link_.name) ==
        limit.allowed_links.end())
    {
      response->message = "命令码 " + HexId(cmd_id) + " 不允许在链路 " + link_.name + " 上发送";
      return;
    }

    // 取消周期发送只需要命令码，先于长度校验处理
    if (request->cancel) {
      const size_t erased = jobs_.erase(cmd_id);
      response->accepted = erased > 0;
      response->message = erased > 0
        ? "已取消 " + HexId(cmd_id) + " 的周期发送"
        : "没有 " + HexId(cmd_id) + " 的周期发送任务";
      return;
    }

    const size_t len = std::min<size_t>(request->data_len, request->data.size());
    const rm27::CommandDef* def = rm27::FindCommand(cmd_id);
    if (def != nullptr && (len < def->min_data_len || len > def->max_data_len)) {
      response->message =
        "data 长度 " + std::to_string(len) + " 不在协议范围 " +
        std::to_string(def->min_data_len) + "~" + std::to_string(def->max_data_len) + " 字节内";
      return;
    }
    if (len > limit.max_data_bytes) {
      response->message = "data 长度 " + std::to_string(len) + " 超过该命令上限 " +
        std::to_string(limit.max_data_bytes) + " 字节";
      return;
    }

    std::vector<uint8_t> data(request->data.begin(), request->data.begin() + len);
    std::string error;
    if (!PrepareIds(cmd_id, request->sender_id, request->receiver_id, &data, &error)) {
      response->message = error;
      return;
    }

    if (request->periodic) {
      if (limit.max_rate_hz <= 0.0F) {
        response->message = "命令码 " + HexId(cmd_id) + " 为事件触发，不支持周期发送";
        return;
      }
      if (request->rate_hz <= 0.0F) {
        response->message = "periodic=true 时 rate_hz 必须大于 0";
        return;
      }
      double rate = request->rate_hz;
      std::string note;
      if (rate > limit.max_rate_hz) {
        note = "（请求频率超过协议上限 " + Number(limit.max_rate_hz) + " Hz，已自动降频）";
        rate = limit.max_rate_hz;
      }

      TxJob job;
      job.cmd_id = cmd_id;
      job.data = data;
      job.period = std::chrono::milliseconds(
        std::max<int64_t>(1, static_cast<int64_t>(std::llround(1000.0 / rate))));
      job.next_due = std::chrono::steady_clock::now();
      job.limiter.SetMaxHz(rate);
      jobs_[cmd_id] = std::move(job);

      response->accepted = true;
      response->message = "已开始周期发送 " + HexId(cmd_id) + "，频率 " + Number(rate) + " Hz" +
        (port_.IsOpen() ? "" : "（串口未打开，打开后自动开始）") + note;
      return;
    }

    if (!port_.IsOpen()) {
      response->message = "串口未打开：" + link_.device + "（" + last_status_ + "）";
      return;
    }
    rm27::RateLimiter& limiter = shot_limiters_[cmd_id];
    limiter.SetMaxHz(limit.max_rate_hz);
    if (!limiter.Allow()) {
      const auto remaining = limiter.Remaining();
      response->message = "发送过于频繁，" +
        std::to_string((remaining.count() + 999) / 1000) + " ms 后可重试";
      return;
    }
    if (!SendFrame(cmd_id, data, &error)) {
      response->message = "发送失败：" + error;
      return;
    }
    response->accepted = true;
    response->message = "已发送 " + HexId(cmd_id) + "，data " + std::to_string(data.size()) +
      " 字节，整帧 " + std::to_string(rm27::kFrameOverhead + data.size()) + " 字节";
  }

  // ---------------- 状态发布 ----------------

  void PublishStatusIfDue() {
    const SteadyTime now = std::chrono::steady_clock::now();
    const auto elapsed = std::chrono::duration<double>(now - last_status_time_).count();
    if (elapsed < 1.0) {
      return;
    }

    const double rx_frame_rate =
      static_cast<double>(rx_frames_ - last_status_rx_frames_) / elapsed;
    const double tx_byte_rate =
      static_cast<double>(tx_bytes_ - last_status_tx_bytes_) / elapsed;
    const double rx_byte_rate =
      static_cast<double>(rx_bytes_ - last_status_rx_bytes_) / elapsed;

    last_status_time_ = now;
    last_status_rx_frames_ = rx_frames_;
    last_status_tx_bytes_ = tx_bytes_;
    last_status_rx_bytes_ = rx_bytes_;

    nlohmann::json root;
    root["link"] = link_.name;
    root["device"] = link_.device;
    root["baud_rate"] = link_.baud_rate;
    root["connected"] = port_.IsOpen();

    // 兼容旧 UI 的字段
    root["frames"] = rx_frames_;
    root["bytes"] = rx_bytes_;
    root["frames_per_sec"] = rx_frame_rate;
    root["periodic_jobs"] = jobs_.size();
    root["enemy_buff_received"] = rx_enemy_buff_frames_;
    root["self_color"] = match_info_.msg
      ? static_cast<int>(match_info_.msg->self_color)
      : 0;

    root["tx_frames"] = tx_frames_;
    root["tx_bytes"] = tx_bytes_;
    root["tx_rate_bps"] = tx_byte_rate;
    // 8N1 每字节 10 bit；估算串口发送占用率，超过 0.8 时应提高波特率或降频
    root["tx_utilization"] =
      link_.baud_rate > 0 ? tx_byte_rate * 10.0 / static_cast<double>(link_.baud_rate) : 0.0;
    root["rx_frames"] = rx_frames_;
    root["rx_bytes"] = rx_bytes_;
    root["rx_rate_bps"] = rx_byte_rate;
    root["crc_errors"] = crc_errors_;
    root["length_errors"] = length_errors_;
    root["forward_latency_ms_avg"] =
      forward_latency_count_ > 0
      ? forward_latency_sum_ms_ / static_cast<double>(forward_latency_count_)
      : 0.0;
    root["forward_latency_ms_max"] = forward_latency_max_ms_;

    nlohmann::json ally_hp = nlohmann::json::array();
    for (int slot = 0; slot < rm27::kSlotCount; ++slot) {
      const int index = config_.sources.ally_hp.slot_indices[slot];
      ally_hp.push_back(radio_hp_.msg ? static_cast<int>(radio_hp_.msg->hp[index]) : -1);
    }
    root["ally_hp"] = std::move(ally_hp);

    nlohmann::json rules = nlohmann::json::array();
    for (auto& rule : rules_) {
      SteadyTime source_stamp;
      const bool has_source = FindSourceStamp(rule.source, &source_stamp);
      nlohmann::json item;
      item["name"] = rule.name;
      item["source"] = rule.source;
      item["cmd_id"] = rule.cmd_id;
      if (rule.sub_id != 0) {
        item["sub_id"] = rule.sub_id;
      }
      item["receiver_slot"] = rule.receiver_slot;
      item["enabled"] = rule.enabled;
      item["rate_hz"] = rule.rate_hz;
      item["requested_rate_hz"] = rule.requested_rate_hz;
      item["rate_clamped"] = rule.rate_clamped;
      item["stale_ms"] = rule.stale_ms;
      const rm27::CommandDef* def = rm27::FindCommand(rule.cmd_id);
      if (def != nullptr) {
        item["cmd_name"] = def->name;
      }
      item["source_hz"] = SourceHz(rule.source, now);
      item["forward_hz"] = ForwardHz(&rule, now);
      item["source_age_ms"] = has_source
        ? std::chrono::duration<double, std::milli>(now - source_stamp).count()
        : -1.0;
      item["latency_ms"] = rule.latency_ms;
      item["received"] = rule.received;
      item["forwarded"] = rule.forwarded;
      item["dropped"] = rule.dropped;
      rules.push_back(std::move(item));
    }
    root["rules"] = std::move(rules);

    std_msgs::msg::String msg;
    msg.data = root.dump();
    status_pub_->publish(msg);
  }

  std::string config_dir_;
  std::string link_name_;
  std::string service_name_;
  std::string rules_service_name_;
  rm27::ToolConfig config_;
  rm27::LinkConfig link_;
  uint8_t link_index_{0};

  rm27::SerialPort port_;
  rm27::FrameParser parser_;

  rclcpp::Publisher<rm27_referee_interfaces::msg::RefereeFrame>::SharedPtr frame_pub_;
  rclcpp::Publisher<std_msgs::msg::String>::SharedPtr status_pub_;
  rclcpp::Service<rm27_referee_interfaces::srv::SendRawFrame>::SharedPtr send_srv_;
  rclcpp::Service<rm27_referee_interfaces::srv::ApplyForwardRules>::SharedPtr rules_srv_;
  rclcpp::TimerBase::SharedPtr timer_;

  // 源话题缓存
  std::vector<rclcpp::SubscriptionBase::SharedPtr> source_subs_;
  SourceBuffer<vision_interface::msg::Radar2Sentry> radar_map_;
  SourceBuffer<radio_interface::msg::Position> robot_position_;
  SourceBuffer<radio_interface::msg::Hp> radio_hp_;
  SourceBuffer<radio_interface::msg::Fire> radio_fire_;
  SourceBuffer<radio_interface::msg::Buff> radio_buff_;
  SourceBuffer<radio_interface::msg::State> radio_state_;
  SourceBuffer<vision_interface::msg::MatchInfo> match_info_;
  SourceBuffer<rm27_referee_interfaces::msg::EnemyBuffStatus> enemy_buff_status_;
  SourceBuffer<rm27_referee_interfaces::msg::OpponentPosition> opponent_position_;
  SourceBuffer<rm27_referee_interfaces::msg::OpponentHp> opponent_hp_;
  SourceBuffer<rm27_referee_interfaces::msg::OpponentAmmo> opponent_ammo_;
  SourceBuffer<rm27_referee_interfaces::msg::OpponentMacroStatus> opponent_macro_status_;
  SourceBuffer<rm27_referee_interfaces::msg::OpponentWaveKey> opponent_wave_key_;
  SourceBuffer<rm27_referee_interfaces::msg::RadarDecision> radar_decision_;
  SourceBuffer<rm27_referee_interfaces::msg::RadarInfo> radar_info_;

  std::map<std::string, std::deque<SteadyTime>> source_arrivals_;
  std::vector<ForwardRule> rules_;
  std::map<uint16_t, rm27::RateLimiter> cmd_limiters_;  // 按命令码共享的协议级限流器

  // 手动周期发送与限频
  std::map<uint16_t, TxJob> jobs_;
  std::map<uint16_t, rm27::RateLimiter> shot_limiters_;
  uint8_t tx_seq_{0};
  uint64_t tx_frames_{0};
  uint64_t tx_bytes_{0};

  // 接收与链路统计
  uint64_t rx_frames_{0};
  uint64_t rx_bytes_{0};
  uint64_t crc_errors_{0};
  uint64_t length_errors_{0};
  uint64_t rx_enemy_buff_frames_{0};

  // 转发延迟统计（应用规则时重置）
  double forward_latency_sum_ms_{0.0};
  double forward_latency_max_ms_{0.0};
  uint64_t forward_latency_count_{0};

  SteadyTime last_open_attempt_{};
  SteadyTime last_status_time_{std::chrono::steady_clock::now()};
  uint64_t last_status_rx_frames_{0};
  uint64_t last_status_tx_bytes_{0};
  uint64_t last_status_rx_bytes_{0};
  std::string last_status_;
};

int main(int argc, char** argv) {
  rclcpp::init(argc, argv);
  try {
    auto node = std::make_shared<Rm27CommNode>();
    rclcpp::spin(node);
  } catch (const std::exception& e) {
    RCLCPP_ERROR(rclcpp::get_logger("rm27_comm_node"), "节点启动失败: %s", e.what());
    rclcpp::shutdown();
    return 1;
  }
  rclcpp::shutdown();
  return 0;
}
