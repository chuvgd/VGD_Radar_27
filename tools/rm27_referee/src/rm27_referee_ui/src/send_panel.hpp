#ifndef RM27_REFEREE_UI__SEND_PANEL_HPP_
#define RM27_REFEREE_UI__SEND_PANEL_HPP_

#include <QElapsedTimer>
#include <QWidget>

#include <cstdint>
#include <map>
#include <vector>

#include "rm27_protocol/config.hpp"

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTimer;

class RosBridge;

// 发送面板：按配置选择链路/命令/接收方，编辑 data 后通过服务发给串口节点
class SendPanel : public QWidget {
  Q_OBJECT

 public:
  SendPanel(const rm27::ToolConfig& config, RosBridge* bridge, QWidget* parent = nullptr);

 private slots:
  void OnLinkChanged();
  void OnCommandChanged();
  void OnDataChanged();
  void OnFillZero();
  void OnSendOnce();
  void OnSendPeriodic();
  void OnCancelPeriodic();
  void OnSendResult(const QString& link, bool accepted, const QString& message);
  void OnLinkStatus(const QString& status);

 private:
  // 每条链路最近一次由节点上报的运行状态
  struct LinkRuntime {
    QString device;
    bool connected{false};
    bool has_status{false};
    QElapsedTimer since_status;
  };

  void RebuildCommands();
  void UpdateSizeLabel();
  void UpdateReceiverItems();
  void RefreshStatusLabel();
  double SelectedMaxRate() const;
  bool SelectedSubId(uint16_t* sub_id, QString* error) const;
  std::vector<uint8_t> BuildData(QString* error);
  void PrepareRequest(bool periodic, bool cancel);

  rm27::ToolConfig config_;
  RosBridge* bridge_{nullptr};
  uint16_t selected_cmd_{0};
  std::map<QString, LinkRuntime> runtime_;
  QTimer* status_timer_{nullptr};

  QComboBox* link_combo_{nullptr};
  QLabel* link_status_label_{nullptr};
  QComboBox* command_combo_{nullptr};
  QSpinBox* sender_spin_{nullptr};
  QComboBox* receiver_combo_{nullptr};
  QComboBox* sub_id_combo_{nullptr};
  QDoubleSpinBox* rate_spin_{nullptr};
  QPlainTextEdit* data_edit_{nullptr};
  QPushButton* fill_button_{nullptr};
  QPushButton* send_once_button_{nullptr};
  QPushButton* send_periodic_button_{nullptr};
  QPushButton* cancel_button_{nullptr};
  QLabel* size_label_{nullptr};
  QLabel* result_label_{nullptr};
};

#endif  // RM27_REFEREE_UI__SEND_PANEL_HPP_
