#include "send_panel.hpp"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStringList>
#include <QTimer>

#include <algorithm>
#include <cmath>

#include "rm27_protocol/command_def.hpp"
#include "rm27_protocol/commands.hpp"
#include "rm27_protocol/frame.hpp"
#include "rm27_protocol/ids.hpp"
#include "rm27_referee_interfaces/srv/send_raw_frame.hpp"

#include "ros_bridge.hpp"

namespace {

const char* kSlotNames[rm27::kSlotCount] = {"1号重装", "3号步兵", "4号步兵", "7号哨兵"};

struct SubIdItem {
  uint16_t id;
  const char* name;
};

const SubIdItem kSubIdItems[] = {
  {rm27::kSubIdDeleteLayer, "删除图层"},
  {rm27::kSubIdDrawOne, "绘制一个图形"},
  {rm27::kSubIdDrawTwo, "绘制两个图形"},
  {rm27::kSubIdDrawFive, "绘制五个图形"},
  {rm27::kSubIdDrawSeven, "绘制七个图形"},
  {rm27::kSubIdCharacter, "显示字符"},
  {rm27::kSubIdSentryDecision, "哨兵自主决策"},
  {rm27::kSubIdRadarDecision, "雷达自主决策"},
  {rm27::kSubIdEnemyBuffForward, "无敌/增益状态转发"},
};

QString SubIdName(uint16_t sub_id) {
  for (const auto& item : kSubIdItems) {
    if (item.id == sub_id) {
      return QString::fromUtf8(item.name);
    }
  }
  if (sub_id >= rm27::kSubIdInterRobotMin && sub_id <= rm27::kSubIdInterRobotMax) {
    return "机器人之间通信";
  }
  return "未知子 ID";
}

QString HexU16(uint16_t value) {
  return QString("0x") + QString("%1").arg(value, 4, 16, QChar('0')).toUpper();
}

// 解析 "AA BB" / "AABB" / "0xAA,0xBB" 形式的十六进制字节串
bool ParseHex(const QString& text, std::vector<uint8_t>* out, QString* error) {
  QString cleaned;
  for (int i = 0; i < text.size(); ++i) {
    const QChar c = text[i];
    if (c == '0' && i + 1 < text.size() && (text[i + 1] == 'x' || text[i + 1] == 'X')) {
      ++i;
      continue;
    }
    if (c.isSpace() || c == ',' || c == ';') {
      continue;
    }
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
      *error = QString("包含非十六进制字符 '%1'").arg(c);
      return false;
    }
    cleaned.append(c);
  }
  if (cleaned.size() % 2 != 0) {
    *error = "十六进制字符个数必须为偶数";
    return false;
  }
  out->clear();
  for (int i = 0; i < cleaned.size(); i += 2) {
    bool ok = false;
    const uint value = cleaned.mid(i, 2).toUInt(&ok, 16);
    if (!ok) {
      *error = "十六进制解析失败";
      return false;
    }
    out->push_back(static_cast<uint8_t>(value));
  }
  return true;
}

QString HexText(const std::vector<uint8_t>& data) {
  QStringList lines;
  for (size_t i = 0; i < data.size(); i += 16) {
    QStringList bytes;
    for (size_t j = i; j < data.size() && j < i + 16; ++j) {
      bytes << QString("%1").arg(data[j], 2, 16, QChar('0')).toUpper();
    }
    lines << bytes.join(' ');
  }
  return lines.join('\n');
}

}  // namespace

SendPanel::SendPanel(const rm27::ToolConfig& config, RosBridge* bridge, QWidget* parent)
: QWidget(parent), config_(config), bridge_(bridge) {
  auto* layout = new QGridLayout(this);
  layout->setContentsMargins(8, 8, 8, 8);

  link_combo_ = new QComboBox(this);
  for (const auto& item : config_.links) {
    // 手动发送只针对串口链路；无线/图传链路没有对应的通信节点
    if (item.second.type != "serial") {
      continue;
    }
    const QString name = QString::fromStdString(item.first);
    // 实际设备与连接状态由 /referee/link_status 刷新，这里先显示等待
    link_combo_->addItem(QString("%1（等待节点状态…）").arg(name), name);
  }

  command_combo_ = new QComboBox(this);

  sender_spin_ = new QSpinBox(this);
  sender_spin_->setRange(0, 0xFFFF);
  sender_spin_->setDisplayIntegerBase(16);
  sender_spin_->setPrefix("0x");

  receiver_combo_ = new QComboBox(this);
  receiver_combo_->addItem("0x0000 广播/不填", 0);
  receiver_combo_->addItem("0x8080 裁判系统服务器", rm27::kIdServer);
  for (int slot = 0; slot < rm27::kSlotCount; ++slot) {
    receiver_combo_->addItem(
      HexU16(config_.roles.robot_ids[slot]) + " 己方" + kSlotNames[slot],
      config_.roles.robot_ids[slot]);
  }
  for (int slot = 0; slot < rm27::kSlotCount; ++slot) {
    receiver_combo_->addItem(
      HexU16(config_.roles.client_ids[slot]) + " 己方" + kSlotNames[slot] + "选手端",
      config_.roles.client_ids[slot]);
  }

  sub_id_combo_ = new QComboBox(this);
  sub_id_combo_->setEditable(true);
  sub_id_combo_->setInsertPolicy(QComboBox::NoInsert);
  sub_id_combo_->setMaximumWidth(220);
  for (const auto& item : kSubIdItems) {
    sub_id_combo_->addItem(QString("%1 %2").arg(HexU16(item.id), QString::fromUtf8(item.name)));
  }
  sub_id_combo_->setCurrentText("0x0121 雷达自主决策");
  sub_id_combo_->setEnabled(false);
  sub_id_combo_->setToolTip(
    "0x0301 的子内容 ID，可从下拉选择，也可直接输入 4 位十六进制（如 0x0255）");

  rate_spin_ = new QDoubleSpinBox(this);
  rate_spin_->setRange(0.1, 50.0);
  rate_spin_->setDecimals(1);
  rate_spin_->setSuffix(" Hz");
  rate_spin_->setValue(1.0);

  data_edit_ = new QPlainTextEdit(this);
  data_edit_->setPlaceholderText("data 段的十六进制字节，如 \"AA BB CC\"");
  data_edit_->setFixedHeight(76);
  QFont mono("Monospace");
  mono.setStyleHint(QFont::TypeWriter);
  data_edit_->setFont(mono);

  fill_button_ = new QPushButton("按协议长度补零", this);
  send_once_button_ = new QPushButton("发送一次", this);
  send_periodic_button_ = new QPushButton("周期发送", this);
  cancel_button_ = new QPushButton("停止周期", this);

  size_label_ = new QLabel(this);
  result_label_ = new QLabel(this);
  result_label_->setWordWrap(true);

  layout->addWidget(new QLabel("链路:", this), 0, 0);
  layout->addWidget(link_combo_, 0, 1);
  layout->addWidget(new QLabel("命令:", this), 0, 2);
  layout->addWidget(command_combo_, 0, 3, 1, 3);

  layout->addWidget(new QLabel("发送 ID:", this), 1, 0);
  layout->addWidget(sender_spin_, 1, 1);
  layout->addWidget(new QLabel("接收 ID:", this), 1, 2);
  layout->addWidget(receiver_combo_, 1, 3);
  layout->addWidget(new QLabel("子 ID:", this), 1, 4);
  layout->addWidget(sub_id_combo_, 1, 5);

  layout->addWidget(new QLabel("数据:", this), 2, 0, Qt::AlignTop);
  layout->addWidget(data_edit_, 2, 1, 1, 4);
  layout->addWidget(fill_button_, 2, 5);

  layout->addWidget(size_label_, 3, 0, 1, 4);
  layout->addWidget(rate_spin_, 3, 4);
  layout->addWidget(send_periodic_button_, 3, 5);

  auto* actions = new QHBoxLayout();
  actions->addWidget(send_once_button_);
  actions->addWidget(cancel_button_);
  actions->addStretch(1);
  layout->addLayout(actions, 4, 0, 1, 6);
  layout->addWidget(result_label_, 5, 0, 1, 6);

  // 当前链路的实际串口设备与连接状态，避免配置显示与实际不一致时误判
  link_status_label_ = new QLabel("串口: 等待节点状态…", this);
  link_status_label_->setWordWrap(true);
  layout->addWidget(link_status_label_, 6, 0, 1, 6);

  connect(link_combo_, &QComboBox::currentTextChanged, this, [this]() { OnLinkChanged(); });
  connect(command_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this]() { OnCommandChanged(); });
  connect(data_edit_, &QPlainTextEdit::textChanged, this, [this]() { OnDataChanged(); });
  connect(sub_id_combo_, &QComboBox::currentTextChanged, this, [this]() { UpdateSizeLabel(); });
  connect(fill_button_, &QPushButton::clicked, this, [this]() { OnFillZero(); });
  connect(send_once_button_, &QPushButton::clicked, this, [this]() { OnSendOnce(); });
  connect(send_periodic_button_, &QPushButton::clicked, this, [this]() { OnSendPeriodic(); });
  connect(cancel_button_, &QPushButton::clicked, this, [this]() { OnCancelPeriodic(); });
  connect(bridge_, &RosBridge::sendResult, this, &SendPanel::OnSendResult);
  connect(bridge_, &RosBridge::linkStatusReceived, this, &SendPanel::OnLinkStatus);

  // 每秒刷新一次链路状态，节点退出后能及时标红
  status_timer_ = new QTimer(this);
  status_timer_->setInterval(1000);
  connect(status_timer_, &QTimer::timeout, this, &SendPanel::RefreshStatusLabel);
  status_timer_->start();

  OnLinkChanged();
}

void SendPanel::OnLinkChanged() {
  const QString link = link_combo_->currentData().toString();
  if (link.contains("radar")) {
    sender_spin_->setValue(config_.roles.radar_id);
  } else if (link.contains("sentry")) {
    sender_spin_->setValue(config_.roles.sentry_id);
  } else {
    sender_spin_->setValue(0);
  }
  RebuildCommands();
  RefreshStatusLabel();
}

void SendPanel::RebuildCommands() {
  command_combo_->blockSignals(true);
  command_combo_->clear();
  const std::string link = link_combo_->currentData().toString().toStdString();
  for (const auto& item : config_.limits) {
    const rm27::ProtocolLimit& limit = item.second;
    if (std::find(limit.allowed_links.begin(), limit.allowed_links.end(), link) ==
        limit.allowed_links.end())
    {
      continue;
    }
    const rm27::CommandDef* def = rm27::FindCommand(item.first);
    QString text = HexU16(item.first);
    if (def != nullptr) {
      text += QString(" %1").arg(QString::fromUtf8(def->description));
    }
    command_combo_->addItem(text, item.first);
  }
  command_combo_->blockSignals(false);
  OnCommandChanged();
}

double SendPanel::SelectedMaxRate() const {
  const auto it = config_.limits.find(selected_cmd_);
  return it == config_.limits.end() ? 0.0 : static_cast<double>(it->second.max_rate_hz);
}

void SendPanel::OnCommandChanged() {
  if (command_combo_->currentIndex() < 0) {
    selected_cmd_ = 0;
    return;
  }
  selected_cmd_ = static_cast<uint16_t>(command_combo_->currentData().toUInt());
  const bool is_interaction = selected_cmd_ == 0x0301;
  sub_id_combo_->setEnabled(is_interaction);

  if (is_interaction) {
    data_edit_->setPlaceholderText("0x0301 内容（不含 6 字节子头），如 \"01 00 00 00 ...\"");
  } else if (selected_cmd_ == 0x0308) {
    data_edit_->setPlaceholderText("0x0308 字符内容（最多 30 字节），不含 4 字节头");
  } else {
    data_edit_->setPlaceholderText("data 段的十六进制字节，如 \"AA BB CC\"");
  }

  const double max_rate = SelectedMaxRate();
  rate_spin_->setMaximum(max_rate > 0.0 ? max_rate : 50.0);
  rate_spin_->setValue(max_rate > 0.0 ? std::min(max_rate, 10.0) : 1.0);
  rate_spin_->setEnabled(max_rate > 0.0);
  send_periodic_button_->setEnabled(max_rate > 0.0);

  UpdateSizeLabel();
}

void SendPanel::OnDataChanged() { UpdateSizeLabel(); }

bool SendPanel::SelectedSubId(uint16_t* sub_id, QString* error) const {
  const QString current = sub_id_combo_->currentText().trimmed();
  QString token = current.section(' ', 0, 0);
  if (token.startsWith("0x", Qt::CaseInsensitive)) {
    token = token.mid(2);
  }
  bool ok = false;
  const uint value = token.toUInt(&ok, 16);
  if (token.isEmpty() || !ok || value > 0xFFFF) {
    *error = QString("子 ID \"%1\" 不是合法的 4 位十六进制").arg(current);
    return false;
  }
  *sub_id = static_cast<uint16_t>(value);
  return true;
}

void SendPanel::UpdateSizeLabel() {
  std::vector<uint8_t> payload;
  QString error;
  const bool parsed = ParseHex(data_edit_->toPlainText(), &payload, &error);

  size_t data_len = payload.size();
  QString note;
  if (selected_cmd_ == 0x0301) {
    data_len += 6;
    uint16_t sub_id = 0;
    QString sub_error;
    size_t min_len = 0;
    size_t max_len = 112;
    if (SelectedSubId(&sub_id, &sub_error) &&
        rm27::InteractionContentLen(sub_id, &min_len, &max_len))
    {
      QString range = QString::number(min_len);
      if (min_len != max_len) {
        range += QString("~%1").arg(max_len);
      }
      note = QString("0x0301 子 ID %1，内容要求 %2 字节，当前负载 %3")
               .arg(HexU16(sub_id), range, QString::number(payload.size()));
    } else {
      note = QString("0x0301 = 6 字节头 + 负载 %1/112").arg(payload.size());
    }
  } else if (selected_cmd_ == 0x0308) {
    data_len += 4;
    note = QString("0x0308 = 4 字节头 + 内容 %1/30").arg(payload.size());
  } else if (const rm27::CommandDef* def = rm27::FindCommand(selected_cmd_)) {
    if (def->min_data_len == def->max_data_len) {
      note = QString("协议要求 %1 字节").arg(def->min_data_len);
    } else {
      note = QString("协议范围 %1~%2 字节").arg(def->min_data_len).arg(def->max_data_len);
    }
  }

  if (!parsed) {
    size_label_->setStyleSheet("color: #c0392b;");
    size_label_->setText("数据格式错误：" + error);
    return;
  }

  const size_t limit = rm27::MaxDataLen(selected_cmd_);
  const bool over = data_len > limit;
  size_label_->setStyleSheet(over ? "color: #c0392b;" : "");
  size_label_->setText(
    QString("%1；data %2/%3 字节；整帧 %4/127 字节")
      .arg(note)
      .arg(data_len)
      .arg(limit)
      .arg(rm27::kFrameOverhead + data_len));
}

std::vector<uint8_t> SendPanel::BuildData(QString* error) {
  std::vector<uint8_t> payload;
  if (!ParseHex(data_edit_->toPlainText(), &payload, error)) {
    return {};
  }

  const uint16_t sender = static_cast<uint16_t>(sender_spin_->value());
  const uint16_t receiver = static_cast<uint16_t>(receiver_combo_->currentData().toUInt());

  std::vector<uint8_t> data;
  if (selected_cmd_ == 0x0301) {
    uint16_t sub_id = 0;
    if (!SelectedSubId(&sub_id, error)) {
      return {};
    }
    rm27::InteractionHeader header;
    header.data_cmd_id = sub_id;
    header.sender_id = sender;
    header.receiver_id = receiver;
    std::string pack_error;
    if (!rm27::PackInteractionSubId(
          sub_id, header, payload.data(), payload.size(), &data, &pack_error))
    {
      *error = QString::fromStdString(pack_error);
      return {};
    }
  } else if (selected_cmd_ == 0x0308) {
    if (payload.size() > 30) {
      *error = "0x0308 内容最多 30 字节";
      return {};
    }
    data.resize(4 + payload.size());
    data[0] = static_cast<uint8_t>(sender & 0xFFU);
    data[1] = static_cast<uint8_t>((sender >> 8U) & 0xFFU);
    data[2] = static_cast<uint8_t>(receiver & 0xFFU);
    data[3] = static_cast<uint8_t>((receiver >> 8U) & 0xFFU);
    std::copy(payload.begin(), payload.end(), data.begin() + 4);
  } else {
    data = payload;
  }

  if (const rm27::CommandDef* def = rm27::FindCommand(selected_cmd_)) {
    if (data.size() < def->min_data_len || data.size() > def->max_data_len) {
      *error = QString("data 长度 %1 不在协议范围 %2~%3 字节内")
                 .arg(data.size())
                 .arg(def->min_data_len)
                 .arg(def->max_data_len);
      return {};
    }
  }
  return data;
}

void SendPanel::OnFillZero() {
  size_t length = 0;
  if (selected_cmd_ == 0x0301) {
    uint16_t sub_id = 0;
    QString error;
    size_t min_len = 0;
    size_t max_len = 0;
    if (SelectedSubId(&sub_id, &error) &&
        rm27::InteractionContentLen(sub_id, &min_len, &max_len))
    {
      length = min_len;
    }
  } else if (selected_cmd_ == 0x0308) {
    length = 30;
  } else if (const rm27::CommandDef* def = rm27::FindCommand(selected_cmd_)) {
    length = def->min_data_len;
  }
  data_edit_->setPlainText(HexText(std::vector<uint8_t>(length, 0)));
}

void SendPanel::PrepareRequest(bool periodic, bool cancel) {
  const QString link = link_combo_->currentData().toString();
  rm27_referee_interfaces::srv::SendRawFrame::Request request;
  request.cmd_id = selected_cmd_;
  request.sender_id = static_cast<uint16_t>(sender_spin_->value());
  request.receiver_id = static_cast<uint16_t>(receiver_combo_->currentData().toUInt());
  request.periodic = periodic;
  request.cancel = cancel;
  request.rate_hz = periodic ? static_cast<float>(rate_spin_->value()) : 0.0F;

  if (!cancel) {
    QString error;
    const std::vector<uint8_t> data = BuildData(&error);
    if (!error.isEmpty()) {
      result_label_->setStyleSheet("color: #c0392b;");
      result_label_->setText("未发送：" + error);
      return;
    }
    request.data_len = static_cast<uint8_t>(data.size());
    for (size_t i = 0; i < data.size() && i < request.data.size(); ++i) {
      request.data[i] = data[i];
    }
  }

  QString error;
  if (!bridge_->CallSendRaw(link, request, &error)) {
    result_label_->setStyleSheet("color: #c0392b;");
    result_label_->setText(error);
    return;
  }
  result_label_->setStyleSheet("");
  result_label_->setText(
    QString("已提交到链路 %1，等待节点返回…").arg(link));
}

void SendPanel::OnSendOnce() { PrepareRequest(false, false); }
void SendPanel::OnSendPeriodic() { PrepareRequest(true, false); }
void SendPanel::OnCancelPeriodic() { PrepareRequest(false, true); }

void SendPanel::OnSendResult(const QString& link, bool accepted, const QString& message) {
  result_label_->setStyleSheet(accepted ? "color: #1e8449;" : "color: #c0392b;");
  result_label_->setText(
    QString("[%1] %2%3").arg(link, accepted ? "成功：" : "失败：", message));
}

void SendPanel::OnLinkStatus(const QString& status) {
  const QJsonDocument doc = QJsonDocument::fromJson(status.toUtf8());
  if (!doc.isObject()) {
    return;
  }
  const QJsonObject obj = doc.object();
  const QString link = obj.value("link").toString();
  if (link.isEmpty()) {
    return;
  }
  LinkRuntime& runtime = runtime_[link];
  runtime.device = obj.value("device").toString();
  runtime.connected = obj.value("connected").toBool();
  runtime.has_status = true;
  runtime.since_status.start();
  RefreshStatusLabel();
}

// 刷新当前链路的实际设备、连接状态与颜色，并同步下拉文本
void SendPanel::RefreshStatusLabel() {
  const QString link = link_combo_->currentData().toString();
  if (link.isEmpty()) {
    link_status_label_->setStyleSheet("color: #c0392b;");
    link_status_label_->setText("串口: 没有可用的串口链路");
    return;
  }

  QString device = "设备未知";
  QString state;
  QString detail;
  bool ok = false;

  const auto it = runtime_.find(link);
  if (it == runtime_.end() || !it->second.has_status) {
    state = "节点未运行";
    detail = QString("串口: 链路 %1 的通信节点未运行（等待 /referee/link_status）").arg(link);
  } else {
    const LinkRuntime& runtime = it->second;
    if (!runtime.device.isEmpty()) {
      device = runtime.device;
    }
    const bool stale =
      runtime.since_status.isValid() && runtime.since_status.elapsed() > 3000;
    if (stale) {
      state = "节点未上报";
      detail = QString("串口: %1（链路 %2）超过 3 秒未上报，节点可能已退出")
                 .arg(device, link);
    } else if (runtime.connected) {
      state = "已连接";
      ok = true;
      detail = QString("串口: %1（链路 %2）已连接，可以发送").arg(device, link);
    } else {
      state = "未连接";
      detail = QString("串口: %1（链路 %2）未连接，请检查 socat 是否已创建或设备名是否正确")
                 .arg(device, link);
    }
  }

  const int index = link_combo_->findData(link);
  if (index >= 0) {
    link_combo_->setItemText(
      index, QString("%1（%2，%3）").arg(link, device, state));
  }
  link_status_label_->setStyleSheet(ok ? "color: #1e8449;" : "color: #c0392b;");
  link_status_label_->setText(detail);
}
