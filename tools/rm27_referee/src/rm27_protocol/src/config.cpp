#include "rm27_protocol/config.hpp"

#include <yaml-cpp/yaml.h>

#include <cstdlib>
#include <exception>
#include <fstream>
#include <set>

#include "rm27_protocol/ids.hpp"

namespace rm27 {
namespace {

void SetError(std::string* error, const std::string& message) {
  if (error != nullptr) {
    *error = message;
  }
}

std::string Join(const std::string& dir, const std::string& file) {
  if (!dir.empty() && dir.back() == '/') {
    return dir + file;
  }
  return dir + "/" + file;
}

bool LoadYaml(const std::string& path, YAML::Node* node, std::string* error) {
  try {
    *node = YAML::LoadFile(path);
    return true;
  } catch (const std::exception& e) {
    SetError(error, "load " + path + " failed: " + e.what());
    return false;
  }
}

// 解析 "0x0305" / "773" 形式的命令码
bool ParseCmdId(const std::string& text, uint16_t* cmd_id) {
  try {
    const unsigned long value = std::stoul(text, nullptr, 0);
    if (value > 0xFFFFUL) {
      return false;
    }
    *cmd_id = static_cast<uint16_t>(value);
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

bool LoadLinks(const YAML::Node& root, ToolConfig* config, std::string* error) {
  if (!root["links"] || !root["links"].IsMap()) {
    SetError(error, "links.yaml: missing map 'links'");
    return false;
  }
  const std::set<std::string> kValidTypes = {"serial", "wireless", "video"};
  for (const auto& item : root["links"]) {
    const std::string name = item.first.as<std::string>();
    const YAML::Node& node = item.second;
    LinkConfig link;
    link.name = name;
    link.type = node["type"] ? node["type"].as<std::string>() : "";
    link.device = node["device"] ? node["device"].as<std::string>() : "";
    link.baud_rate = node["baud_rate"] ? node["baud_rate"].as<int>() : 115200;
    link.max_frame_bytes = node["max_frame_bytes"] ? node["max_frame_bytes"].as<size_t>() : 127;
    link.description = node["description"] ? node["description"].as<std::string>() : "";

    if (kValidTypes.count(link.type) == 0U) {
      SetError(error, "links.yaml: link '" + name + "' has invalid type '" + link.type + "'");
      return false;
    }
    if (link.type == "serial") {
      if (link.device.empty()) {
        SetError(error, "links.yaml: serial link '" + name + "' requires 'device'");
        return false;
      }
      if (link.baud_rate <= 0) {
        SetError(error, "links.yaml: serial link '" + name + "' requires positive 'baud_rate'");
        return false;
      }
    }
    if (link.max_frame_bytes > 127) {
      SetError(error, "links.yaml: link '" + name + "' max_frame_bytes must be <= 127");
      return false;
    }
    config->links[name] = link;
  }
  return true;
}

bool LoadRoles(const YAML::Node& root, RolesConfig* roles, std::string* error) {
  const std::string color = root["team_color"] ? root["team_color"].as<std::string>() : "red";
  roles->team_color_source =
    root["team_color_source"] ? root["team_color_source"].as<std::string>() : "manual";
  if (!roles->ApplyTeamColor(color, error)) {
    return false;
  }
  if (root["radar_id"]) {
    roles->radar_id = root["radar_id"].as<uint16_t>();
  }
  if (root["sentry_id"]) {
    roles->sentry_id = root["sentry_id"].as<uint16_t>();
  }
  if (root["server_id"]) {
    roles->server_id = root["server_id"].as<uint16_t>();
  }
  if (root["team_color_source"] &&
      roles->team_color_source != "manual" && roles->team_color_source != "topic")
  {
    SetError(error, "roles.yaml: team_color_source must be 'manual' or 'topic'");
    return false;
  }
  return true;
}

bool LoadLimits(const YAML::Node& root, ToolConfig* config, std::string* error) {
  if (!root["limits"] || !root["limits"].IsSequence()) {
    SetError(error, "protocol_limits.yaml: missing sequence 'limits'");
    return false;
  }
  for (const auto& node : root["limits"]) {
    ProtocolLimit limit;
    if (!node["cmd_id"]) {
      SetError(error, "protocol_limits.yaml: entry without 'cmd_id'");
      return false;
    }
    if (!ParseCmdId(node["cmd_id"].as<std::string>(), &limit.cmd_id)) {
      SetError(error, "protocol_limits.yaml: invalid cmd_id '" + node["cmd_id"].as<std::string>() + "'");
      return false;
    }
    if (node["allowed_links"] && node["allowed_links"].IsSequence()) {
      for (const auto& link : node["allowed_links"]) {
        limit.allowed_links.push_back(link.as<std::string>());
      }
    }
    if (limit.allowed_links.empty()) {
      SetError(error, "protocol_limits.yaml: cmd " + node["cmd_id"].as<std::string>() +
        " requires non-empty 'allowed_links'");
      return false;
    }
    limit.default_link = node["default_link"] ? node["default_link"].as<std::string>() : limit.allowed_links.front();
    bool default_found = false;
    for (const auto& link : limit.allowed_links) {
      if (link == limit.default_link) {
        default_found = true;
        break;
      }
    }
    if (!default_found) {
      SetError(error, "protocol_limits.yaml: cmd " + node["cmd_id"].as<std::string>() +
        " default_link must be one of allowed_links");
      return false;
    }
    limit.max_data_bytes = node["max_data_bytes"] ? node["max_data_bytes"].as<uint16_t>() : 118;
    if (limit.max_data_bytes > 118) {
      SetError(error, "protocol_limits.yaml: cmd " + node["cmd_id"].as<std::string>() +
        " max_data_bytes must be <= 118");
      return false;
    }
    limit.max_rate_hz = node["max_rate_hz"] ? node["max_rate_hz"].as<float>() : 0.0F;
    config->limits[limit.cmd_id] = limit;
  }
  return true;
}

bool LoadTopics(const YAML::Node& root, ToolConfig* config, std::string* error) {
  if (!root["topics"] || !root["topics"].IsMap()) {
    SetError(error, "topic_map.yaml: missing map 'topics'");
    return false;
  }
  for (const auto& item : root["topics"]) {
    const std::string key = item.first.as<std::string>();
    uint16_t cmd_id = 0;
    if (!ParseCmdId(key, &cmd_id)) {
      SetError(error, "topic_map.yaml: invalid cmd_id key '" + key + "'");
      return false;
    }
    config->topics[cmd_id] = item.second.as<std::string>();
  }
  return true;
}

// sources.yaml 为可选文件；存在时严格校验，不存在时保持默认值
bool LoadSources(const YAML::Node& root, SourcesConfig* sources, std::string* error) {
  auto load_slots = [error](const YAML::Node& node, const char* field, int* slots) {
    if (!node[field]) {
      return true;
    }
    if (!node[field].IsSequence() || node[field].size() != 4U) {
      SetError(error, std::string("sources.yaml: '") + field + "' must be a sequence of 4 integers");
      return false;
    }
    for (size_t i = 0; i < 4; ++i) {
      const int value = node[field][i].as<int>();
      if (value < 0 || value > 5) {
        SetError(error, std::string("sources.yaml: '") + field + "' values must be in 0~5");
        return false;
      }
      slots[i] = value;
    }
    return true;
  };

  if (root["radar_map"]) {
    const YAML::Node& node = root["radar_map"];
    RadarMapSource& src = sources->radar_map;
    src.enabled = node["enabled"] ? node["enabled"].as<bool>() : src.enabled;
    src.topic = node["topic"] ? node["topic"].as<std::string>() : src.topic;
    src.source_unit = node["source_unit"] ? node["source_unit"].as<std::string>() : src.source_unit;
    src.rate_hz = node["rate_hz"] ? node["rate_hz"].as<float>() : src.rate_hz;
    src.stale_ms = node["stale_ms"] ? node["stale_ms"].as<int>() : src.stale_ms;
    if (!load_slots(node, "slots", src.slot_indices)) {
      return false;
    }
    if (src.topic.empty()) {
      SetError(error, "sources.yaml: radar_map.topic must not be empty");
      return false;
    }
    if (src.source_unit != "m" && src.source_unit != "cm") {
      SetError(error, "sources.yaml: radar_map.source_unit must be 'm' or 'cm'");
      return false;
    }
    if (src.rate_hz <= 0.0F) {
      SetError(error, "sources.yaml: radar_map.rate_hz must be positive");
      return false;
    }
    if (src.stale_ms <= 0) {
      SetError(error, "sources.yaml: radar_map.stale_ms must be positive");
      return false;
    }
  }

  if (root["ally_hp"]) {
    const YAML::Node& node = root["ally_hp"];
    AllyHpSource& src = sources->ally_hp;
    src.enabled = node["enabled"] ? node["enabled"].as<bool>() : src.enabled;
    src.topic = node["topic"] ? node["topic"].as<std::string>() : src.topic;
    if (!load_slots(node, "slots", src.slot_indices)) {
      return false;
    }
    if (src.topic.empty()) {
      SetError(error, "sources.yaml: ally_hp.topic must not be empty");
      return false;
    }
  }

  if (root["enemy_buff_forward"]) {
    const YAML::Node& node = root["enemy_buff_forward"];
    EnemyBuffForwardConfig& cfg = sources->enemy_buff_forward;
    cfg.enabled = node["enabled"] ? node["enabled"].as<bool>() : cfg.enabled;
    cfg.receiver_slot = node["receiver_slot"] ? node["receiver_slot"].as<int>() : cfg.receiver_slot;
    cfg.max_rate_hz = node["max_rate_hz"] ? node["max_rate_hz"].as<float>() : cfg.max_rate_hz;
    if (node["sub_id"]) {
      if (!ParseCmdId(node["sub_id"].as<std::string>(), &cfg.sub_id)) {
        SetError(error, "sources.yaml: enemy_buff_forward.sub_id is invalid");
        return false;
      }
    }
    if (cfg.receiver_slot < 0 || cfg.receiver_slot >= 4) {
      SetError(error, "sources.yaml: enemy_buff_forward.receiver_slot must be 0~3");
      return false;
    }
    if (cfg.sub_id < 0x0200 || cfg.sub_id > 0x02FF) {
      SetError(error, "sources.yaml: enemy_buff_forward.sub_id must be in 0x0200~0x02FF");
      return false;
    }
    if (cfg.max_rate_hz <= 0.0F) {
      SetError(error, "sources.yaml: enemy_buff_forward.max_rate_hz must be positive");
      return false;
    }
  }
  return true;
}

bool FileExists(const std::string& path) {
  std::ifstream file(path);
  return file.good();
}

}  // namespace

bool RolesConfig::ApplyTeamColor(const std::string& color, std::string* error) {
  if (color == "red") {
    team_color = "red";
    robot_ids[0] = kIdRedHeavy;
    robot_ids[1] = kIdRedInfantry3;
    robot_ids[2] = kIdRedInfantry4;
    robot_ids[3] = kIdRedSentry;
    radar_id = kIdRedRadar;
    sentry_id = kIdRedSentry;
  } else if (color == "blue") {
    team_color = "blue";
    robot_ids[0] = kIdBlueHeavy;
    robot_ids[1] = kIdBlueInfantry3;
    robot_ids[2] = kIdBlueInfantry4;
    robot_ids[3] = kIdBlueSentry;
    radar_id = kIdBlueRadar;
    sentry_id = kIdBlueSentry;
  } else {
    SetError(error, "team_color must be 'red' or 'blue', got '" + color + "'");
    return false;
  }
  for (int slot = 0; slot < kSlotCount; ++slot) {
    client_ids[slot] = ToClientId(robot_ids[slot]);
  }
  return true;
}

uint16_t RolesConfig::RobotId(int slot) const {
  if (slot < 0 || slot >= kSlotCount) {
    return 0;
  }
  return robot_ids[slot];
}

uint16_t RolesConfig::ClientId(int slot) const {
  if (slot < 0 || slot >= kSlotCount) {
    return 0;
  }
  return client_ids[slot];
}

bool LoadToolConfig(const std::string& config_dir, ToolConfig* config, std::string* error) {
  if (config == nullptr) {
    SetError(error, "config is null");
    return false;
  }
  *config = ToolConfig{};
  config->config_dir = config_dir;

  YAML::Node links;
  if (!LoadYaml(Join(config_dir, "links.yaml"), &links, error) ||
      !LoadLinks(links, config, error))
  {
    return false;
  }

  YAML::Node roles;
  if (!LoadYaml(Join(config_dir, "roles.yaml"), &roles, error) ||
      !LoadRoles(roles, &config->roles, error))
  {
    return false;
  }

  YAML::Node limits;
  if (!LoadYaml(Join(config_dir, "protocol_limits.yaml"), &limits, error) ||
      !LoadLimits(limits, config, error))
  {
    return false;
  }

  YAML::Node topics;
  if (!LoadYaml(Join(config_dir, "topic_map.yaml"), &topics, error) ||
      !LoadTopics(topics, config, error))
  {
    return false;
  }

  // sources.yaml 为可选文件，缺失时使用内置默认值（/Radar2Sentry、/radio_hp）
  const std::string sources_path = Join(config_dir, "sources.yaml");
  if (FileExists(sources_path)) {
    YAML::Node sources;
    if (!LoadYaml(sources_path, &sources, error) ||
        !LoadSources(sources, &config->sources, error))
    {
      return false;
    }
  }

  return true;
}

}  // namespace rm27
