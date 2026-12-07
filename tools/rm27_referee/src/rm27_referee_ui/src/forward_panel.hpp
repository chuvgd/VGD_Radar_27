#ifndef RM27_REFEREE_UI__FORWARD_PANEL_HPP_
#define RM27_REFEREE_UI__FORWARD_PANEL_HPP_

#include <QElapsedTimer>
#include <QString>
#include <QWidget>

#include <cstdint>
#include <map>
#include <string>

#include "rm27_protocol/config.hpp"

class QComboBox;
class QLabel;
class QPushButton;
class QTableWidget;
class QTimer;

class RosBridge;

// 订阅转发面板：编辑转发规则并通过服务下发给当前链路的通信节点，
// 同时展示节点上报的每规则统计与链路串口指标。
class ForwardPanel : public QWidget {
  Q_OBJECT

 public:
  ForwardPanel(
    const rm27::ToolConfig& config, const std::string& config_dir,
    RosBridge* bridge, QWidget* parent = nullptr);

 private slots:
  void OnLinkChanged();
  void OnAddRule();
  void OnRemoveRule();
  void OnApplyRules();
  void OnLinkStatus(const QString& status);
  void OnForwardRulesResult(const QString& link, bool accepted, const QString& message);

 private:
  // 每条链路最近一次由节点上报的运行状态
  struct LinkRuntime {
    QString device;                    // 节点实际打开的串口设备
    bool connected{false};             // 串口是否已打开
    bool has_status{false};            // 是否收到过该链路的状态
    QString summary;                   // 已格式化的指标文本
    QElapsedTimer since_status;        // 距离上次状态的时长
  };

  void LoadRules(const QString& link);
  void AppendRule(
    const QString& name, const QString& source, uint16_t cmd_id, uint16_t sub_id,
    int receiver_slot, double rate_hz, bool enabled);
  QString BuildRulesJson(QString* error) const;
  QString CurrentLink() const;

  void UpdateLinkItem(const QString& link);
  void RefreshLinkItems();
  void UpdateMetrics();

  rm27::ToolConfig config_;
  std::string config_dir_;
  RosBridge* bridge_{nullptr};
  std::map<QString, LinkRuntime> runtime_;
  QTimer* refresh_timer_{nullptr};

  QComboBox* link_combo_{nullptr};
  QTableWidget* rules_table_{nullptr};
  QTableWidget* stats_table_{nullptr};
  QLabel* metrics_label_{nullptr};
  QLabel* result_label_{nullptr};
  QPushButton* add_button_{nullptr};
  QPushButton* remove_button_{nullptr};
  QPushButton* apply_button_{nullptr};
};

#endif  // RM27_REFEREE_UI__FORWARD_PANEL_HPP_
