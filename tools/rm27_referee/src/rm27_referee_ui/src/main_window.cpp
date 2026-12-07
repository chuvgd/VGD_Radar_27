#include "main_window.hpp"

#include <QDateTime>
#include <QDockWidget>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QStatusBar>
#include <QStringList>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QWidget>

#include "frame_decode.hpp"
#include "forward_panel.hpp"
#include "ros_bridge.hpp"
#include "send_panel.hpp"

namespace {
constexpr int kMaxRows = 500;
const char* kSlotLabels[4] = {"1号重装", "3号步兵", "4号步兵", "7号哨兵"};
}

MainWindow::MainWindow(RosBridge* bridge, const rm27::ToolConfig& config, QWidget* parent)
: QMainWindow(parent), bridge_(bridge) {
  setWindowTitle("RM27 裁判系统监控与发送");
  resize(1360, 820);

  auto* central = new QWidget(this);
  auto* layout = new QVBoxLayout(central);

  // 顶部：链路信息 + 己方血量 + 清空按钮
  auto* top = new QHBoxLayout();
  link_label_ = new QLabel("链路: 等待 /referee/link_status ...", this);
  hp_label_ = new QLabel("己方 HP: 等待 /radio_hp ...", this);
  clear_button_ = new QPushButton("清空列表", this);
  top->addWidget(link_label_);
  top->addStretch(1);
  top->addWidget(hp_label_);
  top->addStretch(1);
  top->addWidget(clear_button_);
  layout->addLayout(top);

  // 左侧帧列表
  table_ = new QTableWidget(this);
  table_->setColumnCount(8);
  table_->setHorizontalHeaderLabels(
    {"时间", "方向", "链路", "命令", "seq", "长度", "CRC", "收发 ID"});
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::SingleSelection);
  table_->verticalHeader()->setVisible(false);
  table_->horizontalHeader()->setStretchLastSection(true);
  table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
  table_->setAlternatingRowColors(true);

  // 右侧解码详情
  detail_ = new QPlainTextEdit(this);
  detail_->setReadOnly(true);
  detail_->setPlaceholderText("在上方列表中选择一帧查看解码结果");
  QFont mono("Monospace");
  mono.setStyleHint(QFont::TypeWriter);
  detail_->setFont(mono);

  auto* splitter = new QSplitter(Qt::Horizontal, this);
  splitter->addWidget(table_);
  splitter->addWidget(detail_);
  splitter->setStretchFactor(0, 3);
  splitter->setStretchFactor(1, 2);
  layout->addWidget(splitter, 1);

  setCentralWidget(central);
  counter_label_ = new QLabel(this);
  statusBar()->addPermanentWidget(counter_label_);
  UpdateCounters();

  // 底部发送面板：可选链路/命令/接收方，编辑 data 后经服务发送
  auto* dock = new QDockWidget("发送面板（测试/调试）", this);
  dock->setObjectName("send_panel_dock");
  send_panel_ = new SendPanel(config, bridge_, dock);
  dock->setWidget(send_panel_);
  addDockWidget(Qt::BottomDockWidgetArea, dock);

  // 右侧订阅转发面板：链路规则编辑 + 转发统计 + 串口指标
  auto* forward_dock = new QDockWidget("订阅转发", this);
  forward_dock->setObjectName("forward_panel_dock");
  forward_panel_ = new ForwardPanel(config, config.config_dir, bridge_, forward_dock);
  forward_dock->setWidget(forward_panel_);
  forward_dock->setMinimumWidth(620);
  addDockWidget(Qt::RightDockWidgetArea, forward_dock);
  resizeDocks({forward_dock}, {760}, Qt::Horizontal);

  connect(clear_button_, &QPushButton::clicked, this, &MainWindow::OnClear);
  connect(table_, &QTableWidget::itemSelectionChanged, this, &MainWindow::OnSelectionChanged);
  connect(bridge_, &RosBridge::frameReceived, this, &MainWindow::OnFrame);
  connect(bridge_, &RosBridge::linkStatusReceived, this, &MainWindow::OnLinkStatus);
}

void MainWindow::OnFrame(FrameView frame) {
  const int row = 0;
  table_->insertRow(row);

  auto* time_item = new QTableWidgetItem(
    QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(frame.stamp * 1000.0))
      .toString("HH:mm:ss.zzz"));
  time_item->setData(Qt::UserRole, QVariant::fromValue(frame));
  table_->setItem(row, 0, time_item);

  table_->setItem(row, 1, new QTableWidgetItem(frame.direction == 0 ? "RX" : "TX"));
  table_->setItem(row, 2, new QTableWidgetItem(ui::LinkText(frame.link)));
  table_->setItem(row, 3, new QTableWidgetItem(ui::CommandText(frame.cmd_id)));
  table_->setItem(row, 4, new QTableWidgetItem(QString::number(frame.seq)));
  table_->setItem(row, 5, new QTableWidgetItem(QString::number(frame.data_len)));
  table_->setItem(row, 6, new QTableWidgetItem(frame.crc_ok ? "OK" : "FAIL"));
  table_->setItem(row, 7, new QTableWidgetItem(
    QString("%1 -> %2").arg(frame.sender_id).arg(frame.receiver_id)));

  while (table_->rowCount() > kMaxRows) {
    table_->removeRow(table_->rowCount() - 1);
  }

  // 没有手动选中时，自动展示最新一帧
  ++frame_count_;
  UpdateCounters();
  if (table_->currentRow() < 0) {
    table_->selectRow(0);
  }
}

void MainWindow::OnSelectionChanged() {
  const int row = table_->currentRow();
  if (row < 0) {
    return;
  }
  QTableWidgetItem* item = table_->item(row, 0);
  if (item == nullptr) {
    return;
  }
  detail_->setPlainText(ui::DescribeFrame(item->data(Qt::UserRole).value<FrameView>()));
}

void MainWindow::OnClear() {
  table_->setRowCount(0);
  detail_->clear();
  frame_count_ = 0;
  UpdateCounters();
}

void MainWindow::OnLinkStatus(const QString& status) {
  const QJsonDocument doc = QJsonDocument::fromJson(status.toUtf8());
  if (!doc.isObject()) {
    link_label_->setText(status);
    return;
  }
  const QJsonObject obj = doc.object();
  const QString link = obj.value("link").toString();
  if (link.isEmpty()) {
    link_label_->setText(status);
    return;
  }
  const QString device = obj.value("device").toString();
  const int baud = obj.value("baud_rate").toInt();
  const bool connected = obj.value("connected").toBool();

  // 多个通信节点各自上报，按链路分别记录后汇总显示，避免来回跳
  link_texts_[link] = QString("%1 %2 @ %3 [%4]")
    .arg(link, device)
    .arg(baud)
    .arg(connected ? "已连接" : "未连接");
  QStringList parts;
  for (auto it = link_texts_.constBegin(); it != link_texts_.constEnd(); ++it) {
    parts << it.value();
  }
  link_label_->setText("链路: " + parts.join("    |    "));

  LinkCounters& counters = link_counters_[link];
  counters.frames = static_cast<quint64>(obj.value("frames").toDouble());
  counters.crc_errors = static_cast<quint64>(obj.value("crc_errors").toDouble());
  counters.length_errors = static_cast<quint64>(obj.value("length_errors").toDouble());
  counters.rate_hz = obj.value("frames_per_sec").toDouble();

  frame_count_ = 0;
  crc_errors_ = 0;
  length_errors_ = 0;
  rate_hz_ = 0.0;
  for (auto it = link_counters_.constBegin(); it != link_counters_.constEnd(); ++it) {
    frame_count_ += it.value().frames;
    crc_errors_ += it.value().crc_errors;
    length_errors_ += it.value().length_errors;
    rate_hz_ += it.value().rate_hz;
  }
  UpdateCounters();

  // 己方血量来自 /radio_hp（由节点按 sources.yaml 的槽位下标转发）
  const QJsonArray hp = obj.value("ally_hp").toArray();
  QStringList hp_parts;
  for (int slot = 0; slot < hp.size() && slot < 4; ++slot) {
    const int value = hp[slot].toInt();
    hp_parts << QString("%1 %2").arg(kSlotLabels[slot]).arg(
      value < 0 ? "-" : QString::number(value));
  }
  hp_label_->setText(hp_parts.isEmpty() ? "己方 HP: 未收到 /radio_hp"
                                        : "己方 HP: " + hp_parts.join(" / "));
}

void MainWindow::UpdateCounters() {
  counter_label_->setText(
    QString("帧: %1   CRC 错误: %2   长度错误: %3   速率: %4 Hz")
      .arg(frame_count_)
      .arg(crc_errors_)
      .arg(length_errors_)
      .arg(rate_hz_, 0, 'f', 1));
}
