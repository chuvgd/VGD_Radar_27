#include "sim_window.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include <nlohmann/json.hpp>
#include <yaml-cpp/yaml.h>

#include <exception>
#include <algorithm>
#include <string>

#include "sim_bridge.hpp"

namespace {

using nlohmann::json;

constexpr int kTopicCount = 10;
constexpr int kSlotCount = 4;
constexpr int kBuffCount = 5;

// 话题短名，顺序与 radar_sim_node 的 rates/topics 键一致
const char* kTopicNames[kTopicCount] = {
  "robot_position", "radio_hp", "radio_fire", "radio_buff", "radio_state",
  "match_info", "radar2sentry", "precise_27", "wave_key", "radar_decision"};

const char* kTopicDescriptions[kTopicCount] = {
  "对方位置 (cm)", "对方血量", "对方发弹量", "对方增益与主状态", "宏观状态（近似）",
  "比赛信息", "雷达小地图位置 (m)", "27 精确数据（4 个话题）", "波次密钥",
  "雷达自主决策（发服务器）"};

const double kDefaultRates[kTopicCount] = {
  10.0, 10.0, 10.0, 10.0, 10.0, 1.0, 5.0, 10.0, 1.0, 1.0};

const char* kSlotLabels[kSlotCount] = {"1号重装", "3号步兵", "4号步兵", "7号哨兵"};

const char* kBuffKeys[kBuffCount] = {
  "health_regen_percent", "cooling_boost", "defense_boost_percent",
  "defense_debuff_percent", "attack_boost_percent"};

const char* kBuffLabels[kBuffCount] = {
  "回血%", "冷却", "防御%", "负防御%", "攻击%"};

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

// 从场景机器人的 home 或 path 首点取初始位置
bool YamlPosition(const YAML::Node& node, double* x, double* y) {
  if (!node) {
    return false;
  }
  if (node["home"] && node["home"].IsSequence() && node["home"].size() >= 2) {
    *x = node["home"][0].as<double>();
    *y = node["home"][1].as<double>();
    return true;
  }
  if (node["path"] && node["path"].IsSequence() && node["path"].size() > 0 &&
      node["path"][0].IsSequence() && node["path"][0].size() >= 2)
  {
    *x = node["path"][0][0].as<double>();
    *y = node["path"][0][1].as<double>();
    return true;
  }
  return false;
}

QSpinBox* MakeIntSpin(int minimum, int maximum, int value, QWidget* parent) {
  auto* spin = new QSpinBox(parent);
  spin->setRange(minimum, maximum);
  spin->setValue(value);
  return spin;
}

QDoubleSpinBox* MakePositionSpin(double value, QWidget* parent) {
  auto* spin = new QDoubleSpinBox(parent);
  spin->setRange(-1000.0, 1000.0);
  spin->setDecimals(2);
  spin->setSingleStep(0.5);
  spin->setValue(value);
  return spin;
}

QTableWidgetItem* MakeReadItem(const QString& text) {
  auto* item = new QTableWidgetItem(text);
  item->setFlags(item->flags() & ~Qt::ItemIsEditable);
  return item;
}

}  // namespace

SimWindow::SimWindow(SimBridge* bridge, const QString& config_dir, QWidget* parent)
: QWidget(parent), bridge_(bridge), config_dir_(config_dir) {
  setWindowTitle("RM27 雷达数据模拟器");
  resize(1360, 900);
  BuildUi();
  LoadDefaults();
  LoadScenario(config_dir_ + "/scenarios/radar_full_match.yaml");

  connect(apply_button_, &QPushButton::clicked, this, &SimWindow::OnApplyConfig);
  connect(effect_button_, &QPushButton::clicked, this, &SimWindow::OnApplyEffect);
  connect(bridge_, &SimBridge::simStatusReceived, this, &SimWindow::OnStatus);
  connect(bridge_, &SimBridge::applyConfigResult, this, &SimWindow::OnApplyResult);
}

void SimWindow::BuildUi() {
  auto* root = new QVBoxLayout(this);

  // 顶部：场景名 + 运行开关 + 应用配置 + 状态
  auto* top = new QHBoxLayout();
  scenario_label_ = new QLabel("场景: 等待 /radar_sim/status ...", this);
  scenario_label_->setStyleSheet("font-weight: bold;");
  running_check_ = new QCheckBox("运行", this);
  running_check_->setChecked(true);
  apply_button_ = new QPushButton("应用配置", this);
  status_label_ = new QLabel("节点: 等待状态 ...", this);
  top->addWidget(scenario_label_);
  top->addStretch(1);
  top->addWidget(running_check_);
  top->addWidget(apply_button_);
  top->addWidget(status_label_);
  root->addLayout(top);

  // 话题开关表
  auto* topic_group = new QGroupBox("发布话题", this);
  auto* topic_layout = new QVBoxLayout(topic_group);
  auto* topic_table = new QTableWidget(this);
  topic_table->setColumnCount(5);
  topic_table->setHorizontalHeaderLabels({"话题短名", "说明", "频率 Hz", "启用", "已发布数"});
  topic_table->verticalHeader()->setVisible(false);
  topic_table->setRowCount(kTopicCount);
  topic_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
  topic_table->horizontalHeader()->setStretchLastSection(true);
  topic_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  for (int i = 0; i < kTopicCount; ++i) {
    topic_table->setItem(i, 0, MakeReadItem(QString::fromUtf8(kTopicNames[i])));
    topic_table->setItem(i, 1, MakeReadItem(QString::fromUtf8(kTopicDescriptions[i])));
    topic_rate_[i] = new QDoubleSpinBox(this);
    topic_rate_[i]->setRange(0.1, 100.0);
    topic_rate_[i]->setDecimals(1);
    topic_table->setCellWidget(i, 2, topic_rate_[i]);
    topic_enabled_[i] = new QCheckBox(this);
    topic_enabled_[i]->setChecked(true);
    topic_enabled_[i]->setStyleSheet("margin-left: 12px;");
    topic_table->setCellWidget(i, 3, topic_enabled_[i]);
    topic_count_[i] = MakeReadItem("0");
    topic_table->setItem(i, 4, topic_count_[i]);
  }
  topic_layout->addWidget(topic_table);
  root->addWidget(topic_group, 2);

  // 对方四槽表
  auto* opp_group = new QGroupBox("对方四槽", this);
  auto* opp_layout = new QVBoxLayout(opp_group);
  auto* opp_table = new QTableWidget(this);
  opp_table->setColumnCount(10);
  opp_table->setHorizontalHeaderLabels(
    {"血量", "发弹量", "主状态", "回血%", "冷却", "防御%", "负防御%", "攻击%", "X(m)", "Y(m)"});
  opp_table->setVerticalHeaderLabels(
    {QString::fromUtf8(kSlotLabels[0]), QString::fromUtf8(kSlotLabels[1]),
     QString::fromUtf8(kSlotLabels[2]), QString::fromUtf8(kSlotLabels[3])});
  opp_table->setRowCount(kSlotCount);
  opp_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
  opp_table->horizontalHeader()->setStretchLastSection(true);
  opp_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  for (int slot = 0; slot < kSlotCount; ++slot) {
    opp_hp_[slot] = MakeIntSpin(0, 65535, 0, this);
    opp_table->setCellWidget(slot, 0, opp_hp_[slot]);
    opp_ammo_[slot] = MakeIntSpin(0, 65535, 0, this);
    opp_table->setCellWidget(slot, 1, opp_ammo_[slot]);
    opp_state_[slot] = new QComboBox(this);
    opp_state_[slot]->addItem("0 存活", 0);
    opp_state_[slot]->addItem("1 战亡", 1);
    opp_state_[slot]->addItem("2 无敌不虚弱", 2);
    opp_state_[slot]->addItem("3 无敌且虚弱", 3);
    opp_table->setCellWidget(slot, 2, opp_state_[slot]);
    for (int buff = 0; buff < kBuffCount; ++buff) {
      opp_buff_[slot][buff] = MakeIntSpin(0, 65535, 0, this);
      opp_table->setCellWidget(slot, 3 + buff, opp_buff_[slot][buff]);
    }
    opp_x_[slot] = MakePositionSpin(0.0, this);
    opp_table->setCellWidget(slot, 8, opp_x_[slot]);
    opp_y_[slot] = MakePositionSpin(0.0, this);
    opp_table->setCellWidget(slot, 9, opp_y_[slot]);
  }
  opp_layout->addWidget(opp_table);
  root->addWidget(opp_group, 3);

  // 下部：己方四槽 + 宏/波密钥/效果预设
  auto* bottom = new QHBoxLayout();

  auto* ally_group = new QGroupBox("己方四槽", this);
  auto* ally_layout = new QVBoxLayout(ally_group);
  auto* ally_table = new QTableWidget(this);
  ally_table->setColumnCount(4);
  ally_table->setHorizontalHeaderLabels({"血量", "血量上限", "X(m)", "Y(m)"});
  ally_table->setVerticalHeaderLabels(
    {QString::fromUtf8(kSlotLabels[0]), QString::fromUtf8(kSlotLabels[1]),
     QString::fromUtf8(kSlotLabels[2]), QString::fromUtf8(kSlotLabels[3])});
  ally_table->setRowCount(kSlotCount);
  ally_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
  ally_table->horizontalHeader()->setStretchLastSection(true);
  ally_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  for (int slot = 0; slot < kSlotCount; ++slot) {
    ally_hp_[slot] = MakeIntSpin(0, 65535, 0, this);
    ally_table->setCellWidget(slot, 0, ally_hp_[slot]);
    ally_max_hp_[slot] = MakeIntSpin(0, 65535, 0, this);
    ally_table->setCellWidget(slot, 1, ally_max_hp_[slot]);
    ally_x_[slot] = MakePositionSpin(0.0, this);
    ally_table->setCellWidget(slot, 2, ally_x_[slot]);
    ally_y_[slot] = MakePositionSpin(0.0, this);
    ally_table->setCellWidget(slot, 3, ally_y_[slot]);
  }
  ally_layout->addWidget(ally_table);
  bottom->addWidget(ally_group, 2);

  auto* ctrl_group = new QGroupBox("宏 / 波密钥 / 效果预设", this);
  auto* ctrl_layout = new QVBoxLayout(ctrl_group);
  auto* macro_form = new QFormLayout();
  remaining_coin_ = MakeIntSpin(0, 65535, 300, this);
  total_coin_ = MakeIntSpin(0, 65535, 1200, this);
  buff_status_ = new QLineEdit("1", this);
  buff_status_->setValidator(
    new QRegularExpressionValidator(QRegularExpression("\\d{0,10}"), buff_status_));
  crossing_status_ = new QLineEdit("0", this);
  crossing_status_->setValidator(
    new QRegularExpressionValidator(QRegularExpression("\\d{0,10}"), crossing_status_));
  fortify_center_x_ = MakeIntSpin(0, 65535, 0, this);
  fortify_center_y_ = MakeIntSpin(0, 65535, 0, this);
  fortify_radius_ = MakeIntSpin(0, 65535, 0, this);
  wave_key_ = new QLineEdit("A1B2C3", this);
  wave_key_->setMaxLength(6);
  wave_key_->setValidator(
    new QRegularExpressionValidator(QRegularExpression("[A-Za-z0-9]{0,6}"), wave_key_));
  macro_form->addRow("剩余金币:", remaining_coin_);
  macro_form->addRow("累计金币:", total_coin_);
  macro_form->addRow("buff_status:", buff_status_);
  macro_form->addRow("crossing_status:", crossing_status_);
  macro_form->addRow("加固圆心 X(mm):", fortify_center_x_);
  macro_form->addRow("加固圆心 Y(mm):", fortify_center_y_);
  macro_form->addRow("加固半径(mm):", fortify_radius_);
  macro_form->addRow("wave_key:", wave_key_);
  ctrl_layout->addLayout(macro_form);

  auto* effect_row = new QHBoxLayout();
  preset_combo_ = new QComboBox(this);
  preset_combo_->addItem("设为存活并清除增益");
  preset_combo_->addItem("设为战亡");
  preset_combo_->addItem("设为无敌不虚弱（清除增益）");
  preset_combo_->addItem("设为无敌且虚弱（清除增益）");
  preset_combo_->addItem("清除全部增益");
  preset_combo_->addItem("回血+20 / 冷却+30 / 攻击+20");
  slot_combo_ = new QComboBox(this);
  for (int slot = 0; slot < kSlotCount; ++slot) {
    slot_combo_->addItem(QString::fromUtf8(kSlotLabels[slot]), slot);
  }
  effect_button_ = new QPushButton("应用效果", this);
  effect_row->addWidget(preset_combo_, 2);
  effect_row->addWidget(slot_combo_, 1);
  effect_row->addWidget(effect_button_);
  ctrl_layout->addLayout(effect_row);

  result_label_ = new QLabel(this);
  result_label_->setWordWrap(true);
  ctrl_layout->addWidget(result_label_);
  ctrl_layout->addStretch(1);
  bottom->addWidget(ctrl_group, 2);

  root->addLayout(bottom, 2);
}

void SimWindow::LoadDefaults() {
  for (int i = 0; i < kTopicCount; ++i) {
    topic_rate_[i]->setValue(kDefaultRates[i]);
    topic_enabled_[i]->setChecked(true);
    topic_count_[i]->setText("0");
  }

  const int ally_default[kSlotCount][4] = {
    {400, 400, 2, 2}, {350, 350, 3, 3}, {350, 350, 4, 4}, {400, 400, 5, 5}};
  for (int slot = 0; slot < kSlotCount; ++slot) {
    ally_hp_[slot]->setValue(ally_default[slot][0]);
    ally_max_hp_[slot]->setValue(ally_default[slot][1]);
    ally_x_[slot]->setValue(ally_default[slot][2]);
    ally_y_[slot]->setValue(ally_default[slot][3]);
  }

  const int opp_default[kSlotCount][4] = {
    {400, 100, 0, 0}, {350, 120, 0, 1}, {350, 120, 0, 2}, {400, 80, 0, 3}};
  const double opp_xy[kSlotCount][2] = {
    {24, 12}, {21, 12}, {22, 10}, {21, 9}};
  for (int slot = 0; slot < kSlotCount; ++slot) {
    opp_hp_[slot]->setValue(opp_default[slot][0]);
    opp_ammo_[slot]->setValue(opp_default[slot][1]);
    opp_state_[slot]->setCurrentIndex(opp_default[slot][2]);
    for (int buff = 0; buff < kBuffCount; ++buff) {
      opp_buff_[slot][buff]->setValue(0);
    }
    opp_x_[slot]->setValue(opp_xy[slot][0]);
    opp_y_[slot]->setValue(opp_xy[slot][1]);
  }

  remaining_coin_->setValue(300);
  total_coin_->setValue(1200);
  buff_status_->setText("1");
  crossing_status_->setText("0");
  fortify_center_x_->setValue(0);
  fortify_center_y_->setValue(0);
  fortify_radius_->setValue(0);
  wave_key_->setText("A1B2C3");
}

void SimWindow::LoadScenario(const QString& path) {
  YAML::Node root;
  try {
    root = YAML::LoadFile(path.toStdString());
  } catch (const std::exception&) {
    scenario_label_->setText("场景: radar_full_match（默认值，未找到场景文件）");
    return;
  }
  const std::string name = root["name"] ? root["name"].as<std::string>() : "radar_full_match";
  scenario_label_->setText(QString("场景: %1").arg(QString::fromStdString(name)));

  const YAML::Node publish = root["publish"];
  if (publish && publish.IsMap()) {
    for (int i = 0; i < kTopicCount; ++i) {
      if (publish[kTopicNames[i]]) {
        topic_rate_[i]->setValue(publish[kTopicNames[i]].as<double>());
      }
    }
  }

  if (root["ally"] && root["ally"].IsSequence()) {
    int index = 0;
    for (const auto& node : root["ally"]) {
      const int slot = YamlInt(node, "slot", index);
      if (slot >= 0 && slot < kSlotCount) {
        ally_hp_[slot]->setValue(YamlInt(node, "hp", 0));
        ally_max_hp_[slot]->setValue(YamlInt(node, "max_hp", 0));
        double x = 0.0;
        double y = 0.0;
        if (YamlPosition(node, &x, &y)) {
          ally_x_[slot]->setValue(x);
          ally_y_[slot]->setValue(y);
        }
      }
      ++index;
    }
  }

  if (root["opponent"] && root["opponent"].IsSequence()) {
    int index = 0;
    for (const auto& node : root["opponent"]) {
      const int slot = YamlInt(node, "slot", index);
      if (slot >= 0 && slot < kSlotCount) {
        opp_hp_[slot]->setValue(YamlInt(node, "hp", 0));
        opp_ammo_[slot]->setValue(YamlInt(node, "ammo", 0));
        opp_state_[slot]->setCurrentIndex(
          std::max(0, std::min(3, YamlInt(node, "main_state", 0))));
        const YAML::Node buff = node["buff"];
        if (buff && buff.IsMap()) {
          for (int b = 0; b < kBuffCount; ++b) {
            opp_buff_[slot][b]->setValue(YamlInt(buff, kBuffKeys[b], 0));
          }
        }
        double x = 0.0;
        double y = 0.0;
        if (YamlPosition(node, &x, &y)) {
          opp_x_[slot]->setValue(x);
          opp_y_[slot]->setValue(y);
        }
      }
      ++index;
    }
  }

  const YAML::Node macro = root["macro"];
  if (macro) {
    remaining_coin_->setValue(YamlInt(macro, "remaining_coin", 300));
    total_coin_->setValue(YamlInt(macro, "total_coin", 1200));
    if (macro["buff_status"]) {
      buff_status_->setText(QString::number(macro["buff_status"].as<unsigned long long>()));
    }
    if (macro["crossing_status"]) {
      crossing_status_->setText(
        QString::number(macro["crossing_status"].as<unsigned long long>()));
    }
    fortify_center_x_->setValue(YamlInt(macro, "fortify_center_x", 0));
    fortify_center_y_->setValue(YamlInt(macro, "fortify_center_y", 0));
    fortify_radius_->setValue(YamlInt(macro, "fortify_radius", 0));
  }
  if (root["wave_key"]) {
    wave_key_->setText(QString::fromStdString(root["wave_key"].as<std::string>()));
  }
}

void SimWindow::OnApplyEffect() {
  const int slot = slot_combo_->currentData().toInt();
  const int preset = preset_combo_->currentIndex();
  if (slot < 0 || slot >= kSlotCount) {
    return;
  }

  auto clear_buffs = [this](int target) {
    for (int b = 0; b < kBuffCount; ++b) {
      opp_buff_[target][b]->setValue(0);
    }
  };

  if (preset == 0) {  // 存活并清除增益
    opp_state_[slot]->setCurrentIndex(0);
    clear_buffs(slot);
  } else if (preset == 1) {  // 战亡
    opp_state_[slot]->setCurrentIndex(1);
    opp_hp_[slot]->setValue(0);
  } else if (preset == 2) {  // 无敌不虚弱
    opp_state_[slot]->setCurrentIndex(2);
    clear_buffs(slot);
  } else if (preset == 3) {  // 无敌且虚弱
    opp_state_[slot]->setCurrentIndex(3);
    clear_buffs(slot);
  } else if (preset == 4) {  // 清除全部增益
    for (int target = 0; target < kSlotCount; ++target) {
      clear_buffs(target);
    }
  } else if (preset == 5) {  // 回血/冷却/攻击增益
    opp_buff_[slot][0]->setValue(20);
    opp_buff_[slot][1]->setValue(30);
    opp_buff_[slot][4]->setValue(20);
  }
  result_label_->setStyleSheet("");
  result_label_->setText(
    QString("已将效果应用到 %1，点击“应用配置”后下发").arg(kSlotLabels[slot]));
}

QString SimWindow::BuildConfigJson(QString* error) const {
  json root;
  root["running"] = running_check_->isChecked();

  json rates = json::object();
  json topics = json::object();
  for (int i = 0; i < kTopicCount; ++i) {
    rates[kTopicNames[i]] = topic_rate_[i]->value();
    topics[kTopicNames[i]] = topic_enabled_[i]->isChecked();
  }
  root["rates"] = std::move(rates);
  root["topics"] = std::move(topics);

  root["ally"] = json::array();
  for (int slot = 0; slot < kSlotCount; ++slot) {
    json item;
    item["slot"] = slot;
    item["hp"] = ally_hp_[slot]->value();
    item["max_hp"] = ally_max_hp_[slot]->value();
    item["position"] = json::array({ally_x_[slot]->value(), ally_y_[slot]->value()});
    root["ally"].push_back(std::move(item));
  }

  root["opponent"] = json::array();
  for (int slot = 0; slot < kSlotCount; ++slot) {
    json item;
    item["slot"] = slot;
    item["hp"] = opp_hp_[slot]->value();
    item["ammo"] = opp_ammo_[slot]->value();
    item["main_state"] = opp_state_[slot]->currentData().toInt();
    item["position"] = json::array({opp_x_[slot]->value(), opp_y_[slot]->value()});
    json buff = json::object();
    for (int b = 0; b < kBuffCount; ++b) {
      buff[kBuffKeys[b]] = opp_buff_[slot][b]->value();
    }
    item["buff"] = std::move(buff);
    root["opponent"].push_back(std::move(item));
  }

  json macro;
  macro["remaining_coin"] = remaining_coin_->value();
  macro["total_coin"] = total_coin_->value();

  bool ok = false;
  const qulonglong buff_status = buff_status_->text().trimmed().toULongLong(&ok, 10);
  if (!ok || buff_status > 0xFFFFFFFFULL) {
    *error = "buff_status 必须是 0~4294967295 的整数";
    return {};
  }
  const qulonglong crossing_status = crossing_status_->text().trimmed().toULongLong(&ok, 10);
  if (!ok || crossing_status > 0xFFFFFFFFULL) {
    *error = "crossing_status 必须是 0~4294967295 的整数";
    return {};
  }
  macro["buff_status"] = static_cast<uint32_t>(buff_status);
  macro["crossing_status"] = static_cast<uint32_t>(crossing_status);
  macro["fortify_center_x"] = fortify_center_x_->value();
  macro["fortify_center_y"] = fortify_center_y_->value();
  macro["fortify_radius"] = fortify_radius_->value();
  root["macro"] = std::move(macro);

  const QString wave_key = wave_key_->text().trimmed();
  const QRegularExpression pattern("^[A-Za-z0-9]{6}$");
  if (!pattern.match(wave_key).hasMatch()) {
    *error = "wave_key 必须是 6 位英文字母或数字";
    return {};
  }
  root["wave_key"] = wave_key.toStdString();

  return QString::fromStdString(root.dump());
}

void SimWindow::OnApplyConfig() {
  QString error;
  const QString config_json = BuildConfigJson(&error);
  if (!error.isEmpty()) {
    result_label_->setStyleSheet("color: #c0392b;");
    result_label_->setText("未应用：" + error);
    return;
  }
  if (!bridge_->CallApplyConfig(config_json, &error)) {
    result_label_->setStyleSheet("color: #c0392b;");
    result_label_->setText(error);
    return;
  }
  result_label_->setStyleSheet("");
  result_label_->setText("已提交配置，等待模拟器节点返回…");
}

void SimWindow::OnStatus(const QString& status) {
  json obj;
  try {
    obj = json::parse(status.toStdString());
  } catch (const std::exception&) {
    return;
  }
  if (!obj.is_object()) {
    return;
  }
  if (obj.contains("scenario")) {
    scenario_label_->setText(
      QString("场景: %1").arg(QString::fromStdString(obj["scenario"].get<std::string>())));
  }
  const bool running = obj.value("running", false);
  status_label_->setText(QString("节点: %1").arg(running ? "运行中" : "已暂停"));

  if (!obj.contains("counts") || !obj["counts"].is_object()) {
    return;
  }
  const json& counts = obj["counts"];
  for (int i = 0; i < kTopicCount; ++i) {
    if (counts.contains(kTopicNames[i])) {
      topic_count_[i]->setText(QString::number(counts[kTopicNames[i]].get<uint64_t>()));
    }
  }
}

void SimWindow::OnApplyResult(bool accepted, const QString& message) {
  result_label_->setStyleSheet(accepted ? "color: #1e8449;" : "color: #c0392b;");
  result_label_->setText((accepted ? "成功：" : "失败：") + message);
}
