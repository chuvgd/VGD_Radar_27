#ifndef RM27_REFEREE_UI__MAIN_WINDOW_HPP_
#define RM27_REFEREE_UI__MAIN_WINDOW_HPP_

#include <QMainWindow>
#include <QMap>
#include <QString>

#include "rm27_protocol/config.hpp"

#include "frame_view.hpp"

class QLabel;
class QPlainTextEdit;
class QTableWidget;
class QPushButton;

class RosBridge;
class SendPanel;
class ForwardPanel;

class MainWindow : public QMainWindow {
  Q_OBJECT

 public:
  MainWindow(RosBridge* bridge, const rm27::ToolConfig& config, QWidget* parent = nullptr);

 private slots:
  void OnFrame(FrameView frame);
  void OnLinkStatus(const QString& status);
  void OnSelectionChanged();
  void OnClear();

 private:
  // 每条链路的计数缓存，顶部汇总显示，避免两个节点交替上报时数值跳动
  struct LinkCounters {
    quint64 frames{0};
    quint64 crc_errors{0};
    quint64 length_errors{0};
    double rate_hz{0.0};
  };

  void UpdateCounters();

  RosBridge* bridge_{nullptr};
  QTableWidget* table_{nullptr};
  QPlainTextEdit* detail_{nullptr};
  QLabel* link_label_{nullptr};
  QLabel* hp_label_{nullptr};
  QLabel* counter_label_{nullptr};
  QPushButton* clear_button_{nullptr};
  SendPanel* send_panel_{nullptr};
  ForwardPanel* forward_panel_{nullptr};

  QMap<QString, QString> link_texts_;
  QMap<QString, LinkCounters> link_counters_;
  quint64 frame_count_{0};
  quint64 crc_errors_{0};
  quint64 length_errors_{0};
  double rate_hz_{0.0};
};

#endif  // RM27_REFEREE_UI__MAIN_WINDOW_HPP_
