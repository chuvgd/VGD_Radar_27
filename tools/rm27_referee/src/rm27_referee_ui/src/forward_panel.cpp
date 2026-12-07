#include "forward_panel.hpp"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>

#include <nlohmann/json.hpp>
#include <yaml-cpp/yaml.h>

#include <exception>

#include "ros_bridge.hpp"

namespace {

using nlohmann::json;

// 规则表列下标
enum RuleColumn {
  kColName = 0,
  kColSource,
  kColCmd,
  kColSubId,
  kColSlot,
  kColRate,
  kColEnabled,
  kRuleColumnCount,
};

// 可订阅的源话题：显示文本带中文说明，数据存实际话题名
struct SourceOption {
  const char* text;
  const char* topic;
};

const SourceOption kSourceOptions[] = {
  {"/Radar2Sentry（小地图敌我位置）", "/Radar2Sentry"},
  {"/robot_position（对方位置 cm）", "/robot_position"},
  {"/radio_hp（对方血量）", "/radio_hp"},
  {"/radio_fire（对方发弹量）", "/radio_fire"},
  {"/radio_buff（对方增益与主状态）", "/radio_buff"},
  {"/radio_state（宏观状态近似）", "/radio_state"},
  {"/EnemyBuffStatus（对方无敌/增益）", "/EnemyBuffStatus"},
  {"/referee/opponent_position（精确位置）", "/referee/opponent_position"},
  {"/referee/opponent_hp（精确血量）", "/referee/opponent_hp"},
  {"/referee/opponent_ammo（精确发弹量）", "/referee/opponent_ammo"},
  {"/referee/opponent_macro_status（精确宏观状态）", "/referee/opponent_macro_status"},
  {"/referee/opponent_wave_key（波次密钥）", "/referee/opponent_wave_key"},
  {"/referee/radar_decision（雷达自主决策→服务器）", "/referee/radar_decision"},
  {"/referee/radar_info（0x020E 服务器→雷达）", "/referee/radar_info"},
};

QString HexU16(uint16_t value) {
  return QString("0x") + QString("%1").arg(value, 4, 16, QChar('0')).toUpper();
}

// 解析 "0x0305" / "773" 形式的 16 位命令码或子 ID
bool ParseU16(const QString& text, uint16_t* out) {
  QString token = text.trimmed();
  int base = 10;
  if (token.startsWith("0x", Qt::CaseInsensitive)) {
    token = token.mid(2);
    base = 16;
  }
  bool ok = false;
  const uint value = token.toUInt(&ok, base);
  if (!ok || value > 0xFFFFU) {
    return false;
  }
  *out = static_cast<uint16_t>(value);
  return true;
}

bool ParseYamlU16(const YAML::Node& node, uint16_t* out) {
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

QComboBox* MakeSourceCombo(const QString& current, QWidget* parent) {
  auto* combo = new QComboBox(parent);
  for (const auto& option : kSourceOptions) {
    combo->addItem(QString::fromUtf8(option.text), QString::fromUtf8(option.topic));
  }
  const int index = combo->findData(current);
  if (index >= 0) {
    combo->setCurrentIndex(index);
  }
  return combo;
}

QComboBox* MakeSlotCombo(int current, QWidget* parent) {
  auto* combo = new QComboBox(parent);
  combo->addItem("-1 不需要", -1);
  combo->addItem("0 1号重装", 0);
  combo->addItem("1 3号步兵", 1);
  combo->addItem("2 4号步兵", 2);
  combo->addItem("3 7号哨兵", 3);
  const int index = combo->findData(current);
  combo->setCurrentIndex(index >= 0 ? index : 0);
  return combo;
}

QTableWidgetItem* MakeReadItem(const QString& text) {
  auto* item = new QTableWidgetItem(text);
  item->setFlags(item->flags() & ~Qt::ItemIsEditable);
  return item;
}

}  // namespace

ForwardPanel::ForwardPanel(
  const rm27::ToolConfig& config, const std::string& config_dir,
  RosBridge* bridge, QWidget* parent)
: QWidget(parent), config_(config), config_dir_(config_dir), bridge_(bridge) {
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(6, 6, 6, 6);

  // 顶部：链路选择 + 应用按钮 + 结果
  auto* link_row = new QHBoxLayout();
  link_row->addWidget(new QLabel("链路:", this));
  link_combo_ = new QComboBox(this);
  for (const auto& item : config_.links) {
    if (item.second.type != "serial") {
      continue;
    }
    const QString name = QString::fromStdString(item.first);
    // 实际设备与连接状态由 /referee/link_status 刷新，这里先显示等待
    link_combo_->addItem(QString("%1（等待节点状态…）").arg(name), name);
  }
  link_row->addWidget(link_combo_, 1);
  apply_button_ = new QPushButton("应用规则", this);
  link_row->addWidget(apply_button_);
  layout->addLayout(link_row);

  // 规则表
  auto* rules_group = new QGroupBox("转发规则", this);
  auto* rules_layout = new QVBoxLayout(rules_group);
  rules_table_ = new QTableWidget(this);
  rules_table_->setColumnCount(kRuleColumnCount);
  rules_table_->setHorizontalHeaderLabels(
    {"规则名", "源话题", "目标命令", "子 ID", "接收槽位", "频率 Hz", "启用"});
  rules_table_->verticalHeader()->setVisible(false);
  rules_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
  rules_table_->horizontalHeader()->setStretchLastSection(true);
  rules_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  rules_table_->setAlternatingRowColors(true);
  rules_layout->addWidget(rules_table_, 1);

  auto* button_row = new QHBoxLayout();
  add_button_ = new QPushButton("新增规则", this);
  remove_button_ = new QPushButton("删除规则", this);
  button_row->addWidget(add_button_);
  button_row->addWidget(remove_button_);
  button_row->addStretch(1);
  rules_layout->addLayout(button_row);
  layout->addWidget(rules_group, 3);

  // 统计表
  auto* stats_group = new QGroupBox("转发统计（来自 /referee/link_status）", this);
  auto* stats_layout = new QVBoxLayout(stats_group);
  stats_table_ = new QTableWidget(this);
  stats_table_->setColumnCount(11);
  stats_table_->setHorizontalHeaderLabels(
    {"规则", "源", "命令", "启用", "source_hz", "forward_hz", "source_age_ms",
     "latency_ms", "received", "forwarded", "dropped"});
  stats_table_->verticalHeader()->setVisible(false);
  stats_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
  stats_table_->horizontalHeader()->setStretchLastSection(true);
  stats_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  stats_table_->setAlternatingRowColors(true);
  stats_layout->addWidget(stats_table_, 1);
  layout->addWidget(stats_group, 2);

  // 链路指标
  auto* metrics_group = new QGroupBox("链路指标", this);
  auto* metrics_layout = new QVBoxLayout(metrics_group);
  metrics_label_ = new QLabel("等待 /referee/link_status ...", this);
  metrics_label_->setWordWrap(true);
  metrics_layout->addWidget(metrics_label_);
  result_label_ = new QLabel(this);
  result_label_->setWordWrap(true);
  metrics_layout->addWidget(result_label_);
  layout->addWidget(metrics_group);

  connect(link_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) { OnLinkChanged(); });
  connect(add_button_, &QPushButton::clicked, this, &ForwardPanel::OnAddRule);
  connect(remove_button_, &QPushButton::clicked, this, &ForwardPanel::OnRemoveRule);
  connect(apply_button_, &QPushButton::clicked, this, &ForwardPanel::OnApplyRules);
  connect(bridge_, &RosBridge::linkStatusReceived, this, &ForwardPanel::OnLinkStatus);
  connect(bridge_, &RosBridge::forwardRulesResult, this, &ForwardPanel::OnForwardRulesResult);

  // 每秒刷新一次链路显示，节点退出后能及时标记为未上报
  refresh_timer_ = new QTimer(this);
  refresh_timer_->setInterval(1000);
  connect(refresh_timer_, &QTimer::timeout, this, &ForwardPanel::RefreshLinkItems);
  refresh_timer_->start();

  OnLinkChanged();
}

QString ForwardPanel::CurrentLink() const {
  return link_combo_->currentData().toString();
}

void ForwardPanel::OnLinkChanged() {
  LoadRules(CurrentLink());
  stats_table_->setRowCount(0);
  result_label_->clear();
  UpdateMetrics();
}

void ForwardPanel::LoadRules(const QString& link) {
  rules_table_->setRowCount(0);
  if (link.isEmpty()) {
    return;
  }
  const std::string path = config_dir_ + "/comm_rules.yaml";
  YAML::Node root;
  try {
    root = YAML::LoadFile(path);
  } catch (const std::exception& e) {
    result_label_->setStyleSheet("color: #c0392b;");
    result_label_->setText(
      QString("未加载 %1：%2").arg(QString::fromStdString(path), e.what()));
    return;
  }

  const YAML::Node rules = root["links"][link.toStdString()]["rules"];
  if (!rules || !rules.IsSequence()) {
    return;
  }
  for (const auto& node : rules) {
    if (!node.IsMap()) {
      continue;
    }
    QString name = node["name"] ? QString::fromStdString(node["name"].as<std::string>())
                                : QString("rule_%1").arg(rules_table_->rowCount());
    QString source = node["source"] ? QString::fromStdString(node["source"].as<std::string>())
                                    : QString();
    uint16_t cmd_id = 0;
    if (!ParseYamlU16(node["cmd_id"], &cmd_id)) {
      continue;
    }
    uint16_t sub_id = 0;
    if (node["sub_id"]) {
      ParseYamlU16(node["sub_id"], &sub_id);
    }
    int receiver_slot = -1;
    if (node["receiver_slot"]) {
      receiver_slot = node["receiver_slot"].as<int>();
    }
    double rate_hz = node["rate_hz"] ? node["rate_hz"].as<double>() : 1.0;
    bool enabled = node["enabled"] ? node["enabled"].as<bool>() : true;
    AppendRule(name, source, cmd_id, sub_id, receiver_slot, rate_hz, enabled);
  }
}

void ForwardPanel::AppendRule(
  const QString& name, const QString& source, uint16_t cmd_id, uint16_t sub_id,
  int receiver_slot, double rate_hz, bool enabled) {
  const int row = rules_table_->rowCount();
  rules_table_->insertRow(row);

  auto* name_item = new QTableWidgetItem(name);
  rules_table_->setItem(row, kColName, name_item);
  rules_table_->setCellWidget(row, kColSource, MakeSourceCombo(source, this));

  auto* cmd_item = new QTableWidgetItem(HexU16(cmd_id));
  cmd_item->setToolTip("支持十六进制（0x0305）或十进制（773）");
  rules_table_->setItem(row, kColCmd, cmd_item);

  rules_table_->setItem(
    row, kColSubId, new QTableWidgetItem(sub_id == 0 ? QString() : HexU16(sub_id)));
  rules_table_->setCellWidget(row, kColSlot, MakeSlotCombo(receiver_slot, this));

  auto* rate_spin = new QDoubleSpinBox(this);
  rate_spin->setRange(0.1, 100.0);
  rate_spin->setDecimals(1);
  rate_spin->setValue(rate_hz > 0.0 ? rate_hz : 1.0);
  rules_table_->setCellWidget(row, kColRate, rate_spin);

  auto* enabled_box = new QCheckBox(this);
  enabled_box->setChecked(enabled);
  enabled_box->setStyleSheet("margin-left: 12px;");
  rules_table_->setCellWidget(row, kColEnabled, enabled_box);
}

void ForwardPanel::OnAddRule() {
  AppendRule(
    QString("rule_%1").arg(rules_table_->rowCount()), "/Radar2Sentry", 0x0305, 0,
    -1, 5.0, true);
}

void ForwardPanel::OnRemoveRule() {
  const int row = rules_table_->currentRow();
  if (row >= 0) {
    rules_table_->removeRow(row);
  }
}

QString ForwardPanel::BuildRulesJson(QString* error) const {
  json root;
  root["rules"] = json::array();
  for (int row = 0; row < rules_table_->rowCount(); ++row) {
    QTableWidgetItem* name_item = rules_table_->item(row, kColName);
    QTableWidgetItem* cmd_item = rules_table_->item(row, kColCmd);
    QTableWidgetItem* sub_item = rules_table_->item(row, kColSubId);
    auto* source_combo = qobject_cast<QComboBox*>(rules_table_->cellWidget(row, kColSource));
    auto* slot_combo = qobject_cast<QComboBox*>(rules_table_->cellWidget(row, kColSlot));
    auto* rate_spin = qobject_cast<QDoubleSpinBox*>(rules_table_->cellWidget(row, kColRate));
    auto* enabled_box = qobject_cast<QCheckBox*>(rules_table_->cellWidget(row, kColEnabled));
    if (name_item == nullptr || cmd_item == nullptr || source_combo == nullptr ||
        slot_combo == nullptr || rate_spin == nullptr || enabled_box == nullptr)
    {
      *error = QString("第 %1 行控件不完整").arg(row + 1);
      return {};
    }

    uint16_t cmd_id = 0;
    if (!ParseU16(cmd_item->text(), &cmd_id)) {
      *error = QString("第 %1 行目标命令 \"%2\" 不是合法命令码")
                 .arg(row + 1)
                 .arg(cmd_item->text());
      return {};
    }
    uint16_t sub_id = 0;
    if (sub_item != nullptr && !sub_item->text().trimmed().isEmpty() &&
        !ParseU16(sub_item->text(), &sub_id))
    {
      *error = QString("第 %1 行子 ID \"%2\" 不是合法十六进制")
                 .arg(row + 1)
                 .arg(sub_item->text());
      return {};
    }

    const QString source = source_combo->currentData().toString();
    if (cmd_id == 0x0301) {
      if (sub_id == 0) {
        sub_id = 0x02A0;
      }
      if (sub_id == 0x0121) {
        if (source != "/referee/radar_decision") {
          *error = QString("第 %1 行 0x0121 只能使用 /referee/radar_decision 源").arg(row + 1);
          return {};
        }
      } else if (sub_id != 0x02A0) {
        *error = QString("第 %1 行 0x0301 子 ID 只能是 0x02A0 或 0x0121").arg(row + 1);
        return {};
      }
    } else if (sub_id != 0) {
      *error = QString("第 %1 行子 ID 只用于 0x0301").arg(row + 1);
      return {};
    }

    json item;
    const QString name = name_item->text().trimmed();
    item["name"] = name.isEmpty() ? QString("rule_%1").arg(row).toStdString() : name.toStdString();
    item["source"] = source.toStdString();
    item["cmd_id"] = cmd_id;
    if (sub_id != 0) {
      item["sub_id"] = sub_id;
    }
    const int slot = slot_combo->currentData().toInt();
    if (slot >= 0 && sub_id != 0x0121) {
      item["receiver_slot"] = slot;
    }
    item["enabled"] = enabled_box->isChecked();
    item["rate_hz"] = rate_spin->value();
    root["rules"].push_back(std::move(item));
  }
  return QString::fromStdString(root.dump());
}

void ForwardPanel::OnApplyRules() {
  const QString link = CurrentLink();
  if (link.isEmpty()) {
    result_label_->setStyleSheet("color: #c0392b;");
    result_label_->setText("没有可用链路");
    return;
  }
  QString error;
  const QString rules_json = BuildRulesJson(&error);
  if (!error.isEmpty()) {
    result_label_->setStyleSheet("color: #c0392b;");
    result_label_->setText("未应用：" + error);
    return;
  }
  if (!bridge_->CallApplyForwardRules(link, rules_json, &error)) {
    result_label_->setStyleSheet("color: #c0392b;");
    result_label_->setText(error);
    return;
  }
  result_label_->setStyleSheet("");
  result_label_->setText(QString("已提交到链路 %1，等待节点返回…").arg(link));
}

void ForwardPanel::OnForwardRulesResult(
  const QString& link, bool accepted, const QString& message) {
  result_label_->setStyleSheet(accepted ? "color: #1e8449;" : "color: #c0392b;");
  result_label_->setText(
    QString("[%1] %2%3").arg(link, accepted ? "成功：" : "失败：", message));
}

void ForwardPanel::OnLinkStatus(const QString& status) {
  json obj;
  try {
    obj = json::parse(status.toStdString());
  } catch (const std::exception&) {
    return;
  }
  if (!obj.is_object() || !obj.contains("link")) {
    return;
  }
  const QString link = QString::fromStdString(obj["link"].get<std::string>());

  // 每条链路的状态都缓存，切换链路时无需等待下一帧
  LinkRuntime& runtime = runtime_[link];
  runtime.device = QString::fromStdString(obj.value("device", std::string()));
  runtime.connected = obj.value("connected", false);
  runtime.has_status = true;
  runtime.since_status.start();

  const uint64_t tx_frames = obj.value("tx_frames", 0ULL);
  const double tx_rate = obj.value("tx_rate_bps", 0.0);
  const uint64_t rx_frames = obj.value("rx_frames", 0ULL);
  const double rx_rate = obj.value("rx_rate_bps", 0.0);
  const uint64_t crc_errors = obj.value("crc_errors", 0ULL);
  const uint64_t length_errors = obj.value("length_errors", 0ULL);
  const double latency_avg = obj.value("forward_latency_ms_avg", 0.0);
  const double latency_max = obj.value("forward_latency_ms_max", 0.0);

  runtime.summary =
    QString("链路 %1（%2）：%3    TX 帧 %4，速率 %5 B/s    RX 帧 %6，速率 %7 B/s\n"
            "CRC 错误 %8    长度错误 %9    转发延迟 平均 %10 ms / 最大 %11 ms")
      .arg(link)
      .arg(runtime.device.isEmpty() ? "设备未知" : runtime.device)
      .arg(runtime.connected ? "已连接" : "未连接，等待串口")
      .arg(tx_frames)
      .arg(tx_rate, 0, 'f', 1)
      .arg(rx_frames)
      .arg(rx_rate, 0, 'f', 1)
      .arg(crc_errors)
      .arg(length_errors)
      .arg(latency_avg, 0, 'f', 2)
      .arg(latency_max, 0, 'f', 2);

  UpdateLinkItem(link);
  if (link != CurrentLink()) {
    return;
  }
  UpdateMetrics();

  if (!obj.contains("rules") || !obj["rules"].is_array()) {
    stats_table_->setRowCount(0);
    return;
  }
  const json& rules = obj["rules"];
  stats_table_->setRowCount(static_cast<int>(rules.size()));
  int row = 0;
  for (const auto& item : rules) {
    const QString name =
      QString::fromStdString(item.value("name", std::string()));
    const QString source =
      QString::fromStdString(item.value("source", std::string()));
    const uint16_t cmd_id = static_cast<uint16_t>(item.value("cmd_id", 0U));
    const bool enabled = item.value("enabled", false);
    const double source_hz = item.value("source_hz", 0.0);
    const double forward_hz = item.value("forward_hz", 0.0);
    const double age_ms = item.value("source_age_ms", -1.0);
    const double latency_ms = item.value("latency_ms", 0.0);
    const uint64_t received = item.value("received", 0ULL);
    const uint64_t forwarded = item.value("forwarded", 0ULL);
    const uint64_t dropped = item.value("dropped", 0ULL);
    const bool rate_clamped = item.value("rate_clamped", false);

    QString display_name = name;
    if (rate_clamped) {
      const double rate_hz = item.value("rate_hz", 0.0);
      const double requested = item.value("requested_rate_hz", rate_hz);
      display_name += QString("（降频 %1→%2 Hz）")
        .arg(requested, 0, 'f', 1).arg(rate_hz, 0, 'f', 1);
    }
    auto* name_item = MakeReadItem(display_name);
    if (rate_clamped) {
      name_item->setForeground(QColor(0xc0, 0x39, 0x2b));
      name_item->setToolTip("请求频率超过协议上限，节点已自动降到上限频率");
    }
    stats_table_->setItem(row, 0, name_item);
    stats_table_->setItem(row, 1, MakeReadItem(source));
    stats_table_->setItem(row, 2, MakeReadItem(HexU16(cmd_id)));
    stats_table_->setItem(row, 3, MakeReadItem(enabled ? "是" : "否"));
    stats_table_->setItem(row, 4, MakeReadItem(QString::number(source_hz, 'f', 1)));
    stats_table_->setItem(row, 5, MakeReadItem(QString::number(forward_hz, 'f', 1)));
    stats_table_->setItem(
      row, 6, MakeReadItem(age_ms < 0.0 ? "-" : QString::number(age_ms, 'f', 1)));
    stats_table_->setItem(row, 7, MakeReadItem(QString::number(latency_ms, 'f', 2)));
    stats_table_->setItem(row, 8, MakeReadItem(QString::number(received)));
    stats_table_->setItem(row, 9, MakeReadItem(QString::number(forwarded)));
    stats_table_->setItem(row, 10, MakeReadItem(QString::number(dropped)));
    ++row;
  }
}

// 用节点上报的实际设备名与连接状态刷新链路下拉文本
void ForwardPanel::UpdateLinkItem(const QString& link) {
  const int index = link_combo_->findData(link);
  if (index < 0) {
    return;
  }
  QString text;
  const auto it = runtime_.find(link);
  if (it == runtime_.end() || !it->second.has_status) {
    text = QString("%1（等待节点状态…）").arg(link);
  } else {
    const LinkRuntime& runtime = it->second;
    const bool stale =
      runtime.since_status.isValid() && runtime.since_status.elapsed() > 3000;
    QString state = "节点未上报";
    if (!stale) {
      state = runtime.connected ? "已连接" : "未连接";
    }
    text = QString("%1（%2，%3）")
             .arg(link, runtime.device.isEmpty() ? "设备未知" : runtime.device, state);
  }
  link_combo_->setItemText(index, text);
}

void ForwardPanel::RefreshLinkItems() {
  for (int i = 0; i < link_combo_->count(); ++i) {
    UpdateLinkItem(link_combo_->itemData(i).toString());
  }
  UpdateMetrics();
}

// 根据当前链路状态刷新指标文字与颜色
void ForwardPanel::UpdateMetrics() {
  const QString link = CurrentLink();
  if (link.isEmpty()) {
    metrics_label_->setStyleSheet("color: #c0392b;");
    metrics_label_->setText("没有可用的串口链路");
    return;
  }

  const auto it = runtime_.find(link);
  if (it == runtime_.end() || !it->second.has_status) {
    link_combo_->setStyleSheet("color: #c0392b;");
    metrics_label_->setStyleSheet("color: #c0392b;");
    metrics_label_->setText(
      QString("链路 %1：节点未运行或未上报状态（等待 /referee/link_status）").arg(link));
    return;
  }

  const LinkRuntime& runtime = it->second;
  const bool stale =
    runtime.since_status.isValid() && runtime.since_status.elapsed() > 3000;
  const bool ok = runtime.connected && !stale;
  link_combo_->setStyleSheet(ok ? "" : "color: #c0392b;");
  metrics_label_->setStyleSheet(ok ? "color: #1e8449;" : "color: #c0392b;");
  metrics_label_->setText(
    stale
    ? runtime.summary + "\n（超过 3 秒未收到该链路状态，节点可能已退出）"
    : runtime.summary);
}
