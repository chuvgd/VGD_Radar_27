#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "ament_index_cpp/get_package_share_directory.hpp"
#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/string.hpp"
#include "yaml-cpp/yaml.h"

#include "radio_interface/msg/buff.hpp"
#include "radio_interface/msg/fire.hpp"
#include "radio_interface/msg/hp.hpp"
#include "radio_interface/msg/position.hpp"
#include "radio_interface/msg/state.hpp"
#include "vision_interface/msg/match_info.hpp"
#include "vision_interface/msg/radar2_sentry.hpp"

#include "rm27_referee_interfaces/msg/enemy_buff_status.hpp"
#include "rm27_referee_interfaces/msg/opponent_ammo.hpp"
#include "rm27_referee_interfaces/msg/opponent_hp.hpp"
#include "rm27_referee_interfaces/msg/opponent_macro_status.hpp"
#include "rm27_referee_interfaces/msg/opponent_position.hpp"
#include "rm27_referee_interfaces/msg/opponent_wave_key.hpp"
#include "rm27_referee_interfaces/msg/radar_decision.hpp"
#include "rm27_referee_interfaces/msg/radar_info.hpp"
#include "rm27_referee_interfaces/srv/apply_sim_config.hpp"

#include "rm27_protocol/ids.hpp"

namespace {

using Clock = std::chrono::steady_clock;
using nlohmann::json;

constexpr size_t kSlotCount = 4;

// 仿真话题短名，顺序与规格 4.3 的发布表一致
const std::vector<std::string> kShortNames = {
  "robot_position",
  "radio_hp",
  "radio_fire",
  "radio_buff",
  "radio_state",
  "match_info",
  "radar2sentry",
  "precise_27",
  "wave_key",
  "radar_decision",
};

struct Point {
  double x{0.0};
  double y{0.0};
};

struct BuffConfig {
  int health_regen_percent{0};
  int cooling_boost{0};
  int defense_boost_percent{0};
  int defense_debuff_percent{0};
  int attack_boost_percent{0};
};

struct RobotConfig {
  int slot{0};
  int hp{0};
  int max_hp{0};
  int ammo{0};
  int main_state{0};
  std::vector<Point> path;   // 单位 m
  bool has_home{false};
  Point home;
  double speed_mps{0.0};
  BuffConfig buff;
  int sentry_posture{0};     // 仅对方哨兵槽位使用
};

struct MacroConfig {
  uint16_t remaining_coin{0};
  uint16_t total_coin{0};
  uint32_t buff_status{0};
  uint32_t crossing_status{0};
  // 对方自定义装甲模块当前生效的加固区域（0x0A05 偏移 41~46）
  uint16_t fortify_center_x_mm{0};
  uint16_t fortify_center_y_mm{0};
  uint16_t fortify_radius_mm{0};
};

// 雷达自主决策状态（0x0121，模拟器作为雷达端发出）
struct RadarDecisionConfig {
  int radar_cmd{0};
  int password_cmd{0};
  std::string password{"A1B2C3"};
  int armor_fortify_cmd{0};
  int fortify_center_x_mm{0};
  int fortify_center_y_mm{0};
};

// 服务器下发给雷达的自主决策信息（0x020E）
struct RadarInfoConfig {
  int double_vulnerability_chances{0};
  bool opponent_double_vulnerable{false};
  int own_encryption_level{1};
  bool can_change_password{false};
  bool fortify_active{false};
  int fortify_chances{0};
  int fortify_center_x_mm{0};
  int fortify_center_y_mm{0};
  int fortify_radius_mm{0};
};

struct Scenario {
  std::string name;
  int self_color{0};          // 0 蓝 / 2 红
  int match_time{0};
  int large_energy_status{0};
  std::map<std::string, double> rates;
  std::array<RobotConfig, kSlotCount> ally{};
  std::array<RobotConfig, kSlotCount> opponent{};
  MacroConfig macro;
  RadarDecisionConfig radar_decision;
  RadarInfoConfig radar_info;
  std::string wave_key{"A1B2C3"};
};

// 单个机器人的运动状态：路径相邻点匀速插值，末点回到首点
struct MotionState {
  std::vector<Point> points;
  double speed_mps{0.0};
  bool has_position{false};
  Clock::time_point t0{};

  Point PositionAt(Clock::time_point now) const {
    if (!has_position || points.empty()) {
      return Point{0.0, 0.0};
    }
    if (points.size() == 1 || speed_mps <= 0.0) {
      return points.front();
    }

    double total = 0.0;
    for (size_t i = 0; i < points.size(); ++i) {
      total += Distance(points[i], points[(i + 1) % points.size()]);
    }
    if (total <= 1e-9) {
      return points.front();
    }

    const double elapsed = std::chrono::duration<double>(now - t0).count();
    double remain = std::fmod(std::max(0.0, elapsed) * speed_mps, total);
    for (size_t i = 0; i < points.size(); ++i) {
      const Point& a = points[i];
      const Point& b = points[(i + 1) % points.size()];
      const double segment = Distance(a, b);
      if (segment <= 1e-9) {
        continue;
      }
      if (remain <= segment) {
        const double t = remain / segment;
        return Point{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
      }
      remain -= segment;
    }
    return points.back();
  }

  static double Distance(const Point& a, const Point& b) {
    return std::hypot(b.x - a.x, b.y - a.y);
  }
};

int YamlInt(const YAML::Node& node, const char* key, int fallback) {
  if (!node || !node[key]) {
    return fallback;
  }
  return node[key].as<int>();
}

double YamlDouble(const YAML::Node& node, const char* key, double fallback) {
  if (!node || !node[key]) {
    return fallback;
  }
  return node[key].as<double>();
}

std::string YamlString(const YAML::Node& node, const char* key, const std::string& fallback) {
  if (!node || !node[key]) {
    return fallback;
  }
  return node[key].as<std::string>();
}

std::vector<Point> ParsePath(const YAML::Node& node, const std::string& field) {
  std::vector<Point> out;
  if (!node || node.IsNull()) {
    return out;
  }
  if (!node.IsSequence()) {
    throw std::runtime_error(field + " 必须是 [[x,y],...] 坐标序列");
  }
  for (const auto& item : node) {
    if (!item.IsSequence() || item.size() < 2) {
      throw std::runtime_error(field + " 中每个点必须是 [x,y]");
    }
    out.push_back(Point{item[0].as<double>(), item[1].as<double>()});
  }
  return out;
}

Point ParsePoint(const YAML::Node& node, const std::string& field) {
  if (!node || !node.IsSequence() || node.size() < 2) {
    throw std::runtime_error(field + " 必须是 [x,y]");
  }
  return Point{node[0].as<double>(), node[1].as<double>()};
}

void ParseBuff(const YAML::Node& node, BuffConfig* buff) {
  if (!node) {
    return;
  }
  if (!node.IsMap()) {
    throw std::runtime_error("buff 必须是对象");
  }
  buff->health_regen_percent = YamlInt(node, "health_regen_percent", buff->health_regen_percent);
  buff->cooling_boost = YamlInt(node, "cooling_boost", buff->cooling_boost);
  buff->defense_boost_percent = YamlInt(node, "defense_boost_percent", buff->defense_boost_percent);
  buff->defense_debuff_percent =
    YamlInt(node, "defense_debuff_percent", buff->defense_debuff_percent);
  buff->attack_boost_percent = YamlInt(node, "attack_boost_percent", buff->attack_boost_percent);
}

RobotConfig ParseRobot(const YAML::Node& node, int fallback_slot) {
  if (!node || !node.IsMap()) {
    throw std::runtime_error("机器人配置必须是对象");
  }
  RobotConfig robot;
  robot.slot = YamlInt(node, "slot", fallback_slot);
  if (robot.slot < 0 || robot.slot >= static_cast<int>(kSlotCount)) {
    throw std::runtime_error("robot slot 必须在 0~3 之间");
  }
  robot.hp = YamlInt(node, "hp", 0);
  robot.max_hp = YamlInt(node, "max_hp", 0);
  robot.ammo = YamlInt(node, "ammo", 0);
  robot.main_state = YamlInt(node, "main_state", 0);
  if (robot.main_state < 0 || robot.main_state > 3) {
    throw std::runtime_error("main_state 必须在 0~3 之间");
  }
  robot.path = ParsePath(node["path"], "path");
  if (node["home"]) {
    robot.home = ParsePoint(node["home"], "home");
    robot.has_home = true;
  }
  robot.speed_mps = YamlDouble(node, "speed_mps", 0.0);
  ParseBuff(node["buff"], &robot.buff);
  robot.sentry_posture = YamlInt(node, "sentry_posture", 0);
  return robot;
}

bool IsValidWaveKey(const std::string& key) {
  if (key.size() != 6) {
    return false;
  }
  for (const char c : key) {
    const auto uc = static_cast<unsigned char>(c);
    if (std::isalnum(uc) == 0) {
      return false;
    }
  }
  return true;
}

std::string BasenameWithoutYaml(const std::string& path) {
  size_t begin = path.find_last_of('/');
  begin = (begin == std::string::npos) ? 0 : begin + 1;
  std::string name = path.substr(begin);
  const std::string suffix = ".yaml";
  if (name.size() > suffix.size() &&
      name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0)
  {
    name.resize(name.size() - suffix.size());
  }
  return name;
}

uint16_t ToCm(double meters) {
  if (!std::isfinite(meters)) {
    return 0;
  }
  const double cm = std::round(meters * 100.0);
  if (cm <= 0.0) {
    return 0;
  }
  if (cm >= 65535.0) {
    return 65535;
  }
  return static_cast<uint16_t>(cm);
}

uint8_t ToU8(int value) {
  return static_cast<uint8_t>(std::clamp(value, 0, 255));
}

uint16_t ToU16(int value) {
  return static_cast<uint16_t>(std::clamp(value, 0, 65535));
}

int JsonInt(const json& value, const std::string& field) {
  if (!value.is_number()) {
    throw std::runtime_error("字段 " + field + " 必须是数字");
  }
  return static_cast<int>(std::lround(value.get<double>()));
}

double JsonDouble(const json& value, const std::string& field) {
  if (!value.is_number()) {
    throw std::runtime_error("字段 " + field + " 必须是数字");
  }
  return value.get<double>();
}

uint32_t JsonU32(const json& value, const std::string& field) {
  if (!value.is_number()) {
    throw std::runtime_error("字段 " + field + " 必须是整数");
  }
  const long long raw = value.get<long long>();
  if (raw < 0 || raw > 0xFFFFFFFFLL) {
    throw std::runtime_error("字段 " + field + " 超出 uint32 范围");
  }
  return static_cast<uint32_t>(raw);
}

std::vector<Point> JsonPath(const json& value, const std::string& field) {
  if (!value.is_array()) {
    throw std::runtime_error(field + " 必须是 [[x,y],...] 坐标序列");
  }
  std::vector<Point> out;
  for (const auto& item : value) {
    if (!item.is_array() || item.size() < 2) {
      throw std::runtime_error(field + " 中每个点必须是 [x,y]");
    }
    out.push_back(Point{
      JsonDouble(item[0], field),
      JsonDouble(item[1], field)});
  }
  return out;
}

void UpdateBuffFromJson(const json& value, BuffConfig* buff) {
  if (!value.is_object()) {
    throw std::runtime_error("buff 必须是对象");
  }
  if (value.contains("health_regen_percent")) {
    buff->health_regen_percent = JsonInt(value["health_regen_percent"], "health_regen_percent");
  }
  if (value.contains("cooling_boost")) {
    buff->cooling_boost = JsonInt(value["cooling_boost"], "cooling_boost");
  }
  if (value.contains("defense_boost_percent")) {
    buff->defense_boost_percent =
      JsonInt(value["defense_boost_percent"], "defense_boost_percent");
  }
  if (value.contains("defense_debuff_percent")) {
    buff->defense_debuff_percent =
      JsonInt(value["defense_debuff_percent"], "defense_debuff_percent");
  }
  if (value.contains("attack_boost_percent")) {
    buff->attack_boost_percent = JsonInt(value["attack_boost_percent"], "attack_boost_percent");
  }
}

}  // namespace

// 雷达端数据模拟器：
//   按场景 YAML 生成真实雷达/无线电同名话题，以及 27 赛季精确话题。
//   只发布话题，绝不打开或写入串口。
class RadarSimNode : public rclcpp::Node {
 public:
  RadarSimNode() : Node("radar_sim_node") {
    config_dir_ = declare_parameter<std::string>("config_dir", "");
    const std::string scenario_spec = declare_parameter<std::string>("scenario", "radar_full_match");
    scenario_dir_ = declare_parameter<std::string>("scenario_dir", "");
    rate_scale_ = declare_parameter<double>("rate_scale", 1.0);

    if (config_dir_.empty()) {
      try {
        config_dir_ = ament_index_cpp::get_package_share_directory("rm27_referee_node") + "/config";
      } catch (const std::exception&) {
        config_dir_ = "config";
      }
    }
    if (scenario_dir_.empty()) {
      scenario_dir_ = config_dir_ + "/scenarios";
    }
    if (!std::isfinite(rate_scale_) || rate_scale_ <= 0.0) {
      rate_scale_ = 1.0;
    }

    for (const auto& name : kShortNames) {
      enabled_[name] = true;
      counts_[name] = 0;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    ReloadScenarioLocked(scenario_spec);
    InitPublishers();
    RebuildTimersLocked();

    status_pub_ = create_publisher<std_msgs::msg::String>("/radar_sim/status", 10);
    status_timer_ = create_wall_timer(
      std::chrono::seconds(1), [this]() { PublishStatus(); });

    apply_service_ = create_service<rm27_referee_interfaces::srv::ApplySimConfig>(
      "/radar_sim/apply_config",
      [this](
        const std::shared_ptr<rm27_referee_interfaces::srv::ApplySimConfig::Request> request,
        std::shared_ptr<rm27_referee_interfaces::srv::ApplySimConfig::Response> response) {
        ApplyConfig(request, response);
      });

    RCLCPP_INFO(
      get_logger(), "雷达模拟器已启动：场景 %s（%s），rate_scale %.2f",
      scenario_.name.c_str(), scenario_path_.c_str(), rate_scale_);
    for (const auto& name : kShortNames) {
      RCLCPP_INFO(
        get_logger(), "  话题 %-14s %.2f Hz，%s",
        name.c_str(), scenario_.rates[name], enabled_[name] ? "启用" : "停用");
    }
  }

 private:
  // ---------------- 场景加载 ----------------

  std::string ResolveScenarioPath(const std::string& spec) const {
    if (spec.empty()) {
      return scenario_dir_ + "/radar_full_match.yaml";
    }
    const bool looks_like_path = spec[0] == '/' ||
      spec.find('/') != std::string::npos ||
      (spec.size() > 5 && spec.compare(spec.size() - 5, 5, ".yaml") == 0);
    if (!looks_like_path) {
      return scenario_dir_ + "/" + spec + ".yaml";
    }
    return spec[0] == '/' ? spec : scenario_dir_ + "/" + spec;
  }

  void FillDefaultRates(std::map<std::string, double>* rates) const {
    static const std::map<std::string, double> kDefaults = {
      {"robot_position", 10.0},
      {"radio_hp", 10.0},
      {"radio_fire", 10.0},
      {"radio_buff", 10.0},
      {"radio_state", 10.0},
      {"match_info", 1.0},
      {"radar2sentry", 5.0},
      {"precise_27", 10.0},
      {"wave_key", 1.0},
      {"radar_decision", 1.0},
    };
    for (const auto& item : kDefaults) {
      if (rates->find(item.first) == rates->end()) {
        (*rates)[item.first] = item.second;
      }
    }
  }

  void ReloadScenarioLocked(const std::string& spec) {
    const std::string path = ResolveScenarioPath(spec);
    Scenario parsed;
    ParseScenarioFile(path, &parsed);

    // 先解析到临时对象，成功后再整体替换，避免失败时破坏当前状态
    scenario_ = std::move(parsed);
    scenario_path_ = path;
    ResetMotionsLocked(Clock::now());
  }

  void ParseScenarioFile(const std::string& path, Scenario* scenario) const {
    YAML::Node root;
    try {
      root = YAML::LoadFile(path);
    } catch (const std::exception& e) {
      throw std::runtime_error("加载场景失败: " + path + "：" + e.what());
    }
    if (!root.IsMap()) {
      throw std::runtime_error("场景文件根节点必须是映射: " + path);
    }

    scenario->name = YamlString(root, "name", BasenameWithoutYaml(path));
    scenario->self_color = YamlInt(root, "self_color", 0);
    if (scenario->self_color != 0 && scenario->self_color != 2) {
      throw std::runtime_error("self_color 只能是 0（蓝）或 2（红）");
    }

    const YAML::Node match = root["match"];
    scenario->match_time = YamlInt(match, "match_time", 0);
    scenario->large_energy_status = YamlInt(match, "large_energy_status", 0);

    FillDefaultRates(&scenario->rates);
    const YAML::Node publish = root["publish"];
    if (publish) {
      if (!publish.IsMap()) {
        throw std::runtime_error("publish 必须是映射");
      }
      for (const auto& name : kShortNames) {
        if (publish[name]) {
          scenario->rates[name] = publish[name].as<double>();
        }
      }
    }

    if (root["ally"]) {
      if (!root["ally"].IsSequence()) {
        throw std::runtime_error("ally 必须是序列");
      }
      int index = 0;
      for (const auto& node : root["ally"]) {
        const RobotConfig robot = ParseRobot(node, index);
        scenario->ally[robot.slot] = robot;
        ++index;
      }
    }

    if (root["opponent"]) {
      if (!root["opponent"].IsSequence()) {
        throw std::runtime_error("opponent 必须是序列");
      }
      int index = 0;
      for (const auto& node : root["opponent"]) {
        const RobotConfig robot = ParseRobot(node, index);
        scenario->opponent[robot.slot] = robot;
        ++index;
      }
    }

    const YAML::Node macro = root["macro"];
    if (macro) {
      scenario->macro.remaining_coin = static_cast<uint16_t>(
        std::clamp(YamlInt(macro, "remaining_coin", 0), 0, 65535));
      scenario->macro.total_coin = static_cast<uint16_t>(
        std::clamp(YamlInt(macro, "total_coin", 0), 0, 65535));
      if (macro["buff_status"]) {
        scenario->macro.buff_status = macro["buff_status"].as<uint32_t>();
      }
      if (macro["crossing_status"]) {
        scenario->macro.crossing_status = macro["crossing_status"].as<uint32_t>();
      }
      scenario->macro.fortify_center_x_mm = static_cast<uint16_t>(
        std::clamp(YamlInt(macro, "fortify_center_x", 0), 0, 65535));
      scenario->macro.fortify_center_y_mm = static_cast<uint16_t>(
        std::clamp(YamlInt(macro, "fortify_center_y", 0), 0, 65535));
      scenario->macro.fortify_radius_mm = static_cast<uint16_t>(
        std::clamp(YamlInt(macro, "fortify_radius", 0), 0, 65535));
    }

    if (root["wave_key"]) {
      const std::string key = root["wave_key"].as<std::string>();
      if (!IsValidWaveKey(key)) {
        throw std::runtime_error("wave_key 必须是 6 位 ASCII 字母或数字");
      }
      scenario->wave_key = key;
    }

    const YAML::Node decision = root["radar_decision"];
    if (decision) {
      scenario->radar_decision.radar_cmd = YamlInt(decision, "radar_cmd", 0);
      scenario->radar_decision.password_cmd = YamlInt(decision, "password_cmd", 0);
      if (decision["password"]) {
        const std::string password = decision["password"].as<std::string>();
        if (!IsValidWaveKey(password)) {
          throw std::runtime_error("radar_decision.password 必须是 6 位 ASCII 字母或数字");
        }
        scenario->radar_decision.password = password;
      }
      scenario->radar_decision.armor_fortify_cmd =
        YamlInt(decision, "armor_fortify_cmd", 0);
      scenario->radar_decision.fortify_center_x_mm =
        YamlInt(decision, "fortify_center_x", 0);
      scenario->radar_decision.fortify_center_y_mm =
        YamlInt(decision, "fortify_center_y", 0);
    }

    const YAML::Node radar_info = root["radar_info"];
    if (radar_info) {
      scenario->radar_info.double_vulnerability_chances =
        YamlInt(radar_info, "double_vulnerability_chances", 0);
      scenario->radar_info.opponent_double_vulnerable =
        YamlInt(radar_info, "opponent_double_vulnerable", 0) != 0;
      scenario->radar_info.own_encryption_level =
        YamlInt(radar_info, "own_encryption_level", 1);
      scenario->radar_info.can_change_password =
        YamlInt(radar_info, "can_change_password", 0) != 0;
      scenario->radar_info.fortify_active =
        YamlInt(radar_info, "fortify_active", 0) != 0;
      scenario->radar_info.fortify_chances =
        YamlInt(radar_info, "fortify_chances", 0);
      scenario->radar_info.fortify_center_x_mm =
        YamlInt(radar_info, "fortify_center_x", 0);
      scenario->radar_info.fortify_center_y_mm =
        YamlInt(radar_info, "fortify_center_y", 0);
      scenario->radar_info.fortify_radius_mm =
        YamlInt(radar_info, "fortify_radius", 0);
    }
  }

  void ResetMotionsLocked(Clock::time_point t0) {
    for (size_t slot = 0; slot < kSlotCount; ++slot) {
      motions_[0][slot] = BuildMotion(scenario_.ally[slot], t0);
      motions_[1][slot] = BuildMotion(scenario_.opponent[slot], t0);
    }
  }

  static MotionState BuildMotion(const RobotConfig& robot, Clock::time_point t0) {
    MotionState motion;
    motion.t0 = t0;
    motion.speed_mps = robot.speed_mps;
    if (!robot.path.empty()) {
      motion.points = robot.path;
      motion.has_position = true;
    } else if (robot.has_home) {
      motion.points.push_back(robot.home);
      motion.has_position = true;
    }
    return motion;
  }

  // ---------------- 发布器与定时器 ----------------

  void InitPublishers() {
    robot_position_pub_ = create_publisher<radio_interface::msg::Position>("/robot_position", 10);
    radio_hp_pub_ = create_publisher<radio_interface::msg::Hp>("/radio_hp", 10);
    radio_fire_pub_ = create_publisher<radio_interface::msg::Fire>("/radio_fire", 10);
    radio_buff_pub_ = create_publisher<radio_interface::msg::Buff>("/radio_buff", 10);
    radio_state_pub_ = create_publisher<radio_interface::msg::State>("/radio_state", 10);
    match_info_pub_ = create_publisher<vision_interface::msg::MatchInfo>("/match_info", 10);
    radar2sentry_pub_ = create_publisher<vision_interface::msg::Radar2Sentry>(
      "/Radar2Sentry", 10);

    opponent_position_pub_ =
      create_publisher<rm27_referee_interfaces::msg::OpponentPosition>(
      "/referee/opponent_position", 10);
    opponent_hp_pub_ = create_publisher<rm27_referee_interfaces::msg::OpponentHp>(
      "/referee/opponent_hp", 10);
    opponent_ammo_pub_ = create_publisher<rm27_referee_interfaces::msg::OpponentAmmo>(
      "/referee/opponent_ammo", 10);
    opponent_macro_pub_ =
      create_publisher<rm27_referee_interfaces::msg::OpponentMacroStatus>(
      "/referee/opponent_macro_status", 10);
    opponent_wave_key_pub_ =
      create_publisher<rm27_referee_interfaces::msg::OpponentWaveKey>(
      "/referee/opponent_wave_key", 10);
    enemy_buff_pub_ = create_publisher<rm27_referee_interfaces::msg::EnemyBuffStatus>(
      "/EnemyBuffStatus", 10);
    radar_decision_pub_ =
      create_publisher<rm27_referee_interfaces::msg::RadarDecision>(
      "/referee/radar_decision", 10);
    radar_info_pub_ = create_publisher<rm27_referee_interfaces::msg::RadarInfo>(
      "/referee/radar_info", 10);
  }

  void RebuildTimersLocked() {
    for (auto& item : timers_) {
      item.second->cancel();
    }
    timers_.clear();

    for (const auto& name : kShortNames) {
      const auto rate_it = scenario_.rates.find(name);
      if (rate_it == scenario_.rates.end() || rate_it->second <= 0.0) {
        continue;
      }
      double period = 1.0 / (rate_it->second * rate_scale_);
      period = std::clamp(period, 1e-3, 3600.0);
      timers_[name] = create_wall_timer(
        std::chrono::duration<double>(period),
        [this, name]() { OnTimer(name); });
    }
  }

  void OnTimer(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!running_ || !enabled_[name]) {
      return;
    }
    if (name == "robot_position") {
      PublishRobotPosition();
    } else if (name == "radio_hp") {
      PublishRadioHp();
    } else if (name == "radio_fire") {
      PublishRadioFire();
    } else if (name == "radio_buff") {
      PublishRadioBuff();
      PublishEnemyBuffStatus();
    } else if (name == "radio_state") {
      PublishRadioState();
    } else if (name == "match_info") {
      PublishMatchInfo();
    } else if (name == "radar2sentry") {
      PublishRadar2Sentry();
    } else if (name == "precise_27") {
      PublishPrecise();
    } else if (name == "wave_key") {
      PublishWaveKey();
    } else if (name == "radar_decision") {
      PublishRadarDecision();
    } else {
      return;
    }
    ++counts_[name];
  }

  // ---------------- 各话题内容 ----------------

  Point OpponentPositionAt(size_t slot, Clock::time_point now) const {
    return motions_[1][slot].PositionAt(now);
  }

  Point AllyPositionAt(size_t slot, Clock::time_point now) const {
    return motions_[0][slot].PositionAt(now);
  }

  void PublishRobotPosition() {
    const auto now = Clock::now();
    radio_interface::msg::Position msg;
    msg.x.fill(0);
    msg.y.fill(0);
    for (size_t slot = 0; slot < kSlotCount; ++slot) {
      const Point position = OpponentPositionAt(slot, now);
      const int index = rm27::kLegacySlotIndex6[slot];
      msg.x[index] = ToCm(position.x);
      msg.y[index] = ToCm(position.y);
    }
    robot_position_pub_->publish(msg);
  }

  void PublishRadioHp() {
    radio_interface::msg::Hp msg;
    msg.hp.fill(0);
    for (size_t slot = 0; slot < kSlotCount; ++slot) {
      msg.hp[rm27::kLegacySlotIndex6[slot]] = ToU16(scenario_.opponent[slot].hp);
    }
    radio_hp_pub_->publish(msg);
  }

  void PublishRadioFire() {
    radio_interface::msg::Fire msg;
    msg.fire.fill(0);
    for (size_t slot = 0; slot < kSlotCount; ++slot) {
      msg.fire[rm27::kLegacySlotIndex5[slot]] = ToU16(scenario_.opponent[slot].ammo);
    }
    radio_fire_pub_->publish(msg);
  }

  void PublishRadioBuff() {
    radio_interface::msg::Buff msg;
    msg.heal.fill(0);
    msg.cooldown.fill(0);
    msg.defence.fill(0);
    msg.undefence.fill(0);
    msg.attack.fill(0);
    msg.main_posture.fill(0);
    for (size_t slot = 0; slot < kSlotCount; ++slot) {
      const RobotConfig& robot = scenario_.opponent[slot];
      const int index = rm27::kLegacySlotIndex5[slot];
      msg.heal[index] = ToU8(robot.buff.health_regen_percent);
      msg.cooldown[index] = ToU16(robot.buff.cooling_boost);
      msg.defence[index] = ToU8(robot.buff.defense_boost_percent);
      msg.undefence[index] = ToU8(robot.buff.defense_debuff_percent);
      msg.attack[index] = ToU16(robot.buff.attack_boost_percent);
      msg.main_posture[index] = ToU8(robot.main_state);
    }
    msg.sentry_posture = ToU8(scenario_.opponent[3].sentry_posture);
    radio_buff_pub_->publish(msg);
  }

  // 0x0A04 位域到旧 State 字段的近似映射（spec 5）
  void PublishRadioState() {
    const uint32_t buff = scenario_.macro.buff_status;
    const uint32_t cross = scenario_.macro.crossing_status;

    radio_interface::msg::State msg;
    msg.remaining_coin = scenario_.macro.remaining_coin;
    msg.total_coin = scenario_.macro.total_coin;
    msg.supply_area_occupied = static_cast<uint8_t>(buff & 0x1U);
    msg.central_highland_status = static_cast<uint8_t>((buff >> 14U) & 0x3U);
    msg.trapezoid_highland_occupied = static_cast<uint8_t>((buff >> 13U) & 0x1U);
    msg.sentry_patrol_status = 0;
    msg.front_sentry_gain_status =
      static_cast<uint8_t>(std::min<uint32_t>((buff >> 18U) & 0x7U, uint32_t{3}));
    msg.base_gain_occupied = ((buff >> 7U) & 0x7U) != 0U ? 1 : 0;
    // 通道检测位按 crossing_status 低位近似映射，其余保持 0
    msg.enemy_front_channel_detected = static_cast<uint8_t>(cross & 0x1U);
    msg.enemy_back_channel_detected = static_cast<uint8_t>((cross >> 1U) & 0x1U);
    msg.own_front_channel_detected = static_cast<uint8_t>((cross >> 2U) & 0x1U);
    msg.own_back_channel_detected = static_cast<uint8_t>((cross >> 3U) & 0x1U);
    msg.highland_upper_detected = static_cast<uint8_t>((cross >> 4U) & 0x1U);
    msg.flying_slope_back_detected = static_cast<uint8_t>((cross >> 5U) & 0x1U);
    msg.highway_upper_detected = static_cast<uint8_t>((cross >> 6U) & 0x1U);
    radio_state_pub_->publish(msg);
  }

  void PublishMatchInfo() {
    vision_interface::msg::MatchInfo msg;
    msg.self_color = static_cast<int8_t>(scenario_.self_color);
    msg.match_time = static_cast<int16_t>(scenario_.match_time);
    msg.robot_hp.fill(0);
    for (size_t slot = 0; slot < kSlotCount; ++slot) {
      // MatchInfo.robot_hp 为 uint8[16]，按类型截断到 0~255
      msg.robot_hp[slot] = ToU8(scenario_.ally[slot].hp);
    }
    msg.marks.fill(0);
    msg.ultimate = 0;
    msg.eventtype = 0;
    msg.large_energy_status = static_cast<uint8_t>(
      std::clamp(scenario_.large_energy_status, 0, 255));
    msg.dart_hit_target = 0;
    msg.dart_selected_target = 0;
    msg.sentry_go_kill = 0;
    msg.mark_progress.fill(false);
    match_info_pub_->publish(msg);
  }

  void PublishRadar2Sentry() {
    const auto now = Clock::now();
    vision_interface::msg::Radar2Sentry msg;
    msg.radar_enemy_x.fill(0.0F);
    msg.radar_enemy_y.fill(0.0F);
    msg.radar_ally_x.fill(0.0F);
    msg.radar_ally_y.fill(0.0F);
    for (size_t slot = 0; slot < kSlotCount; ++slot) {
      const Point enemy = OpponentPositionAt(slot, now);
      const Point ally = AllyPositionAt(slot, now);
      const int index = rm27::kLegacySlotIndex6[slot];
      msg.radar_enemy_x[index] = static_cast<float>(enemy.x);
      msg.radar_enemy_y[index] = static_cast<float>(enemy.y);
      msg.radar_ally_x[index] = static_cast<float>(ally.x);
      msg.radar_ally_y[index] = static_cast<float>(ally.y);
    }
    radar2sentry_pub_->publish(msg);
  }

  void PublishPrecise() {
    const auto now = Clock::now();

    rm27_referee_interfaces::msg::OpponentPosition position;
    position.x_cm.fill(0);
    position.y_cm.fill(0);
    for (size_t slot = 0; slot < kSlotCount; ++slot) {
      const Point point = OpponentPositionAt(slot, now);
      position.x_cm[slot] = ToCm(point.x);
      position.y_cm[slot] = ToCm(point.y);
    }
    opponent_position_pub_->publish(position);

    rm27_referee_interfaces::msg::OpponentHp hp;
    hp.hp.fill(0);
    for (size_t slot = 0; slot < kSlotCount; ++slot) {
      hp.hp[slot] = ToU16(scenario_.opponent[slot].hp);
    }
    opponent_hp_pub_->publish(hp);

    rm27_referee_interfaces::msg::OpponentAmmo ammo;
    ammo.allowed_ammo.fill(0);
    for (size_t slot = 0; slot < kSlotCount; ++slot) {
      ammo.allowed_ammo[slot] = ToU16(scenario_.opponent[slot].ammo);
    }
    opponent_ammo_pub_->publish(ammo);

    rm27_referee_interfaces::msg::OpponentMacroStatus macro;
    macro.remaining_coin = scenario_.macro.remaining_coin;
    macro.total_coin = scenario_.macro.total_coin;
    macro.buff_status = scenario_.macro.buff_status;
    macro.crossing_status = scenario_.macro.crossing_status;
    opponent_macro_pub_->publish(macro);
    PublishRadarInfo();
  }

  void PublishWaveKey() {
    rm27_referee_interfaces::msg::OpponentWaveKey msg;
    msg.key.fill(0);
    for (size_t i = 0; i < msg.key.size() && i < scenario_.wave_key.size(); ++i) {
      msg.key[i] = static_cast<uint8_t>(scenario_.wave_key[i]);
    }
    opponent_wave_key_pub_->publish(msg);
  }

  void PublishRadarDecision() {
    rm27_referee_interfaces::msg::RadarDecision msg;
    msg.password.fill(0);
    msg.radar_cmd = ToU8(scenario_.radar_decision.radar_cmd);
    msg.password_cmd = ToU8(scenario_.radar_decision.password_cmd);
    for (size_t i = 0;
         i < msg.password.size() && i < scenario_.radar_decision.password.size(); ++i)
    {
      msg.password[i] = static_cast<uint8_t>(scenario_.radar_decision.password[i]);
    }
    msg.armor_fortify_cmd = ToU8(scenario_.radar_decision.armor_fortify_cmd);
    msg.fortify_center_x = ToU16(scenario_.radar_decision.fortify_center_x_mm);
    msg.fortify_center_y = ToU16(scenario_.radar_decision.fortify_center_y_mm);
    radar_decision_pub_->publish(msg);
  }

  void PublishRadarInfo() {
    rm27_referee_interfaces::msg::RadarInfo msg;
    msg.double_vulnerability_chances =
      ToU8(scenario_.radar_info.double_vulnerability_chances);
    msg.opponent_double_vulnerable = scenario_.radar_info.opponent_double_vulnerable;
    msg.own_encryption_level = ToU8(scenario_.radar_info.own_encryption_level);
    msg.can_change_password = scenario_.radar_info.can_change_password;
    msg.fortify_active = scenario_.radar_info.fortify_active;
    msg.fortify_chances = ToU8(scenario_.radar_info.fortify_chances);
    msg.fortify_center_x = ToU16(scenario_.radar_info.fortify_center_x_mm);
    msg.fortify_center_y = ToU16(scenario_.radar_info.fortify_center_y_mm);
    msg.fortify_radius = ToU16(scenario_.radar_info.fortify_radius_mm);
    radar_info_pub_->publish(msg);
  }

  void PublishEnemyBuffStatus() {
    rm27_referee_interfaces::msg::EnemyBuffStatus msg;
    msg.main_state.fill(0);
    msg.health_regen.fill(0);
    msg.cooling_boost.fill(0);
    msg.defense_boost.fill(0);
    msg.defense_debuff.fill(0);
    msg.attack_boost.fill(0);
    msg.valid.fill(1);
    for (size_t slot = 0; slot < kSlotCount; ++slot) {
      const RobotConfig& robot = scenario_.opponent[slot];
      msg.main_state[slot] = ToU8(robot.main_state);
      msg.health_regen[slot] = ToU8(robot.buff.health_regen_percent);
      msg.cooling_boost[slot] = ToU16(robot.buff.cooling_boost);
      msg.defense_boost[slot] = ToU8(robot.buff.defense_boost_percent);
      msg.defense_debuff[slot] = ToU8(robot.buff.defense_debuff_percent);
      msg.attack_boost[slot] = ToU16(robot.buff.attack_boost_percent);
    }
    msg.sentry_posture = ToU8(scenario_.opponent[3].sentry_posture);
    msg.fortify_center_x = scenario_.macro.fortify_center_x_mm;
    msg.fortify_center_y = scenario_.macro.fortify_center_y_mm;
    msg.fortify_radius = scenario_.macro.fortify_radius_mm;
    enemy_buff_pub_->publish(msg);
  }

  // ---------------- 运行状态 ----------------

  void PublishStatus() {
    std::lock_guard<std::mutex> lock(mutex_);
    json status;
    status["running"] = running_;
    status["scenario"] = scenario_.name;

    json rates = json::object();
    json topics = json::object();
    json counts = json::object();
    for (const auto& name : kShortNames) {
      rates[name] = scenario_.rates[name];
      topics[name] = enabled_[name];
      counts[name] = counts_[name];
    }
    status["rates"] = std::move(rates);
    status["topics"] = std::move(topics);
    status["counts"] = std::move(counts);

    std_msgs::msg::String msg;
    msg.data = status.dump();
    status_pub_->publish(msg);
  }

  // ---------------- 配置服务 ----------------

  void ApplyConfig(
    const std::shared_ptr<rm27_referee_interfaces::srv::ApplySimConfig::Request> request,
    std::shared_ptr<rm27_referee_interfaces::srv::ApplySimConfig::Response> response)
  {
    std::lock_guard<std::mutex> lock(mutex_);
    json config;
    try {
      config = json::parse(request->config_json);
    } catch (const std::exception& e) {
      response->accepted = false;
      response->message = std::string("JSON 解析失败: ") + e.what();
      return;
    }
    if (!config.is_object()) {
      response->accepted = false;
      response->message = "配置必须是 JSON 对象";
      return;
    }

    try {
      bool need_rebuild = false;

      if (config.contains("running")) {
        if (!config["running"].is_boolean()) {
          throw std::runtime_error("running 必须是布尔值");
        }
        running_ = config["running"].get<bool>();
      }

      if (config.contains("scenario")) {
        if (!config["scenario"].is_string()) {
          throw std::runtime_error("scenario 必须是字符串");
        }
        ReloadScenarioLocked(config["scenario"].get<std::string>());
        need_rebuild = true;
      }

      if (config.contains("rates")) {
        const json& rates = config["rates"];
        if (!rates.is_object()) {
          throw std::runtime_error("rates 必须是对象");
        }
        for (auto it = rates.begin(); it != rates.end(); ++it) {
          if (enabled_.find(it.key()) == enabled_.end()) {
            throw std::runtime_error("未知话题短名: " + it.key());
          }
          const double rate = JsonDouble(it.value(), it.key());
          if (rate <= 0.0) {
            throw std::runtime_error("话题 " + it.key() + " 的频率必须大于 0");
          }
          scenario_.rates[it.key()] = rate;
        }
        need_rebuild = true;
      }

      if (config.contains("topics")) {
        const json& topics = config["topics"];
        if (!topics.is_object()) {
          throw std::runtime_error("topics 必须是对象");
        }
        for (auto it = topics.begin(); it != topics.end(); ++it) {
          if (enabled_.find(it.key()) == enabled_.end()) {
            throw std::runtime_error("未知话题短名: " + it.key());
          }
          if (!it.value().is_boolean()) {
            throw std::runtime_error("话题 " + it.key() + " 的开关必须是布尔值");
          }
          enabled_[it.key()] = it.value().get<bool>();
        }
      }

      if (config.contains("ally")) {
        UpdateRobotsLocked(config["ally"], true);
      }
      if (config.contains("opponent")) {
        UpdateRobotsLocked(config["opponent"], false);
      }

      if (config.contains("macro")) {
        UpdateMacroLocked(config["macro"]);
      }
      if (config.contains("radar_decision")) {
        UpdateRadarDecisionLocked(config["radar_decision"]);
      }

      if (config.contains("wave_key")) {
        if (!config["wave_key"].is_string()) {
          throw std::runtime_error("wave_key 必须是字符串");
        }
        const std::string key = config["wave_key"].get<std::string>();
        if (!IsValidWaveKey(key)) {
          throw std::runtime_error("wave_key 必须是 6 位 ASCII 字母或数字");
        }
        scenario_.wave_key = key;
      }

      if (need_rebuild) {
        RebuildTimersLocked();
      }

      response->accepted = true;
      response->message = "配置已应用";
    } catch (const std::exception& e) {
      response->accepted = false;
      response->message = e.what();
    }
  }

  void UpdateRobotsLocked(const json& items, bool is_ally) {
    if (!items.is_array()) {
      throw std::runtime_error(std::string(is_ally ? "ally" : "opponent") + " 必须是数组");
    }
    auto& robots = is_ally ? scenario_.ally : scenario_.opponent;
    auto& motions = motions_[is_ally ? 0 : 1];
    const auto now = Clock::now();

    for (const auto& item : items) {
      if (!item.is_object()) {
        throw std::runtime_error("机器人配置项必须是对象");
      }
      if (!item.contains("slot")) {
        throw std::runtime_error("机器人配置项缺少 slot");
      }
      const int slot = JsonInt(item["slot"], "slot");
      if (slot < 0 || slot >= static_cast<int>(kSlotCount)) {
        throw std::runtime_error("未知 slot: " + std::to_string(slot));
      }

      RobotConfig& robot = robots[slot];
      robot.slot = slot;

      if (item.contains("hp")) {
        robot.hp = JsonInt(item["hp"], "hp");
      }
      if (item.contains("max_hp")) {
        robot.max_hp = JsonInt(item["max_hp"], "max_hp");
      }
      if (item.contains("ammo")) {
        robot.ammo = JsonInt(item["ammo"], "ammo");
      }
      if (item.contains("main_state")) {
        const int state = JsonInt(item["main_state"], "main_state");
        if (state < 0 || state > 3) {
          throw std::runtime_error("main_state 必须在 0~3 之间");
        }
        robot.main_state = state;
      }
      if (item.contains("path")) {
        robot.path = JsonPath(item["path"], "path");
      }
      if (item.contains("home")) {
        const json& home = item["home"];
        if (!home.is_array() || home.size() < 2) {
          throw std::runtime_error("home 必须是 [x,y]");
        }
        robot.home = Point{JsonDouble(home[0], "home"), JsonDouble(home[1], "home")};
        robot.has_home = true;
      }
      if (item.contains("position")) {
        // position 等价于把 path 设为单点
        const json& position = item["position"];
        if (!position.is_array() || position.size() < 2) {
          throw std::runtime_error("position 必须是 [x,y]");
        }
        robot.path.clear();
        robot.path.push_back(Point{
          JsonDouble(position[0], "position"),
          JsonDouble(position[1], "position")});
      }
      if (item.contains("speed_mps")) {
        robot.speed_mps = JsonDouble(item["speed_mps"], "speed_mps");
      }
      if (item.contains("buff")) {
        UpdateBuffFromJson(item["buff"], &robot.buff);
      }
      if (item.contains("sentry_posture")) {
        robot.sentry_posture = JsonInt(item["sentry_posture"], "sentry_posture");
      }

      motions[slot] = BuildMotion(robot, now);
    }
  }

  void UpdateMacroLocked(const json& macro) {
    if (!macro.is_object()) {
      throw std::runtime_error("macro 必须是对象");
    }
    if (macro.contains("remaining_coin")) {
      const int coin = JsonInt(macro["remaining_coin"], "remaining_coin");
      if (coin < 0 || coin > 65535) {
        throw std::runtime_error("remaining_coin 必须在 0~65535 之间");
      }
      scenario_.macro.remaining_coin = static_cast<uint16_t>(coin);
    }
    if (macro.contains("total_coin")) {
      const int coin = JsonInt(macro["total_coin"], "total_coin");
      if (coin < 0 || coin > 65535) {
        throw std::runtime_error("total_coin 必须在 0~65535 之间");
      }
      scenario_.macro.total_coin = static_cast<uint16_t>(coin);
    }
    if (macro.contains("buff_status")) {
      scenario_.macro.buff_status = JsonU32(macro["buff_status"], "buff_status");
    }
    if (macro.contains("crossing_status")) {
      scenario_.macro.crossing_status = JsonU32(macro["crossing_status"], "crossing_status");
    }
    if (macro.contains("fortify_center_x")) {
      const int value = JsonInt(macro["fortify_center_x"], "fortify_center_x");
      scenario_.macro.fortify_center_x_mm = static_cast<uint16_t>(std::clamp(value, 0, 65535));
    }
    if (macro.contains("fortify_center_y")) {
      const int value = JsonInt(macro["fortify_center_y"], "fortify_center_y");
      scenario_.macro.fortify_center_y_mm = static_cast<uint16_t>(std::clamp(value, 0, 65535));
    }
    if (macro.contains("fortify_radius")) {
      const int value = JsonInt(macro["fortify_radius"], "fortify_radius");
      scenario_.macro.fortify_radius_mm = static_cast<uint16_t>(std::clamp(value, 0, 65535));
    }
  }

  void UpdateRadarDecisionLocked(const json& decision) {
    if (!decision.is_object()) {
      throw std::runtime_error("radar_decision 必须是对象");
    }
    if (decision.contains("radar_cmd")) {
      const int value = JsonInt(decision["radar_cmd"], "radar_cmd");
      scenario_.radar_decision.radar_cmd = std::clamp(value, 0, 255);
    }
    if (decision.contains("password_cmd")) {
      const int value = JsonInt(decision["password_cmd"], "password_cmd");
      scenario_.radar_decision.password_cmd = std::clamp(value, 0, 255);
    }
    if (decision.contains("password")) {
      if (!decision["password"].is_string()) {
        throw std::runtime_error("radar_decision.password 必须是字符串");
      }
      const std::string password = decision["password"].get<std::string>();
      if (!IsValidWaveKey(password)) {
        throw std::runtime_error("radar_decision.password 必须是 6 位 ASCII 字母或数字");
      }
      scenario_.radar_decision.password = password;
    }
    if (decision.contains("armor_fortify_cmd")) {
      const int value = JsonInt(decision["armor_fortify_cmd"], "armor_fortify_cmd");
      scenario_.radar_decision.armor_fortify_cmd = std::clamp(value, 0, 255);
    }
    if (decision.contains("fortify_center_x")) {
      const int value = JsonInt(decision["fortify_center_x"], "fortify_center_x");
      scenario_.radar_decision.fortify_center_x_mm = std::clamp(value, 0, 65535);
    }
    if (decision.contains("fortify_center_y")) {
      const int value = JsonInt(decision["fortify_center_y"], "fortify_center_y");
      scenario_.radar_decision.fortify_center_y_mm = std::clamp(value, 0, 65535);
    }
  }

  std::string config_dir_;
  std::string scenario_dir_;
  std::string scenario_path_;
  double rate_scale_{1.0};

  mutable std::mutex mutex_;
  Scenario scenario_;
  bool running_{true};
  std::map<std::string, bool> enabled_;
  std::map<std::string, uint64_t> counts_;
  std::array<std::array<MotionState, kSlotCount>, 2> motions_{};
  std::map<std::string, rclcpp::TimerBase::SharedPtr> timers_;

  rclcpp::Publisher<radio_interface::msg::Position>::SharedPtr robot_position_pub_;
  rclcpp::Publisher<radio_interface::msg::Hp>::SharedPtr radio_hp_pub_;
  rclcpp::Publisher<radio_interface::msg::Fire>::SharedPtr radio_fire_pub_;
  rclcpp::Publisher<radio_interface::msg::Buff>::SharedPtr radio_buff_pub_;
  rclcpp::Publisher<radio_interface::msg::State>::SharedPtr radio_state_pub_;
  rclcpp::Publisher<vision_interface::msg::MatchInfo>::SharedPtr match_info_pub_;
  rclcpp::Publisher<vision_interface::msg::Radar2Sentry>::SharedPtr radar2sentry_pub_;
  rclcpp::Publisher<rm27_referee_interfaces::msg::RadarDecision>::SharedPtr
    radar_decision_pub_;
  rclcpp::Publisher<rm27_referee_interfaces::msg::RadarInfo>::SharedPtr radar_info_pub_;
  rclcpp::Publisher<rm27_referee_interfaces::msg::OpponentPosition>::SharedPtr
    opponent_position_pub_;
  rclcpp::Publisher<rm27_referee_interfaces::msg::OpponentHp>::SharedPtr opponent_hp_pub_;
  rclcpp::Publisher<rm27_referee_interfaces::msg::OpponentAmmo>::SharedPtr opponent_ammo_pub_;
  rclcpp::Publisher<rm27_referee_interfaces::msg::OpponentMacroStatus>::SharedPtr
    opponent_macro_pub_;
  rclcpp::Publisher<rm27_referee_interfaces::msg::OpponentWaveKey>::SharedPtr
    opponent_wave_key_pub_;
  rclcpp::Publisher<rm27_referee_interfaces::msg::EnemyBuffStatus>::SharedPtr enemy_buff_pub_;
  rclcpp::Publisher<std_msgs::msg::String>::SharedPtr status_pub_;

  rclcpp::TimerBase::SharedPtr status_timer_;
  rclcpp::Service<rm27_referee_interfaces::srv::ApplySimConfig>::SharedPtr apply_service_;
};

int main(int argc, char** argv) {
  rclcpp::init(argc, argv);
  try {
    auto node = std::make_shared<RadarSimNode>();
    rclcpp::spin(node);
  } catch (const std::exception& e) {
    RCLCPP_FATAL(rclcpp::get_logger("radar_sim_node"), "节点启动失败: %s", e.what());
    rclcpp::shutdown();
    return 1;
  }
  rclcpp::shutdown();
  return 0;
}
