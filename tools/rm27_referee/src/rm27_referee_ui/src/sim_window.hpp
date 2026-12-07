#ifndef RM27_REFEREE_UI__SIM_WINDOW_HPP_
#define RM27_REFEREE_UI__SIM_WINDOW_HPP_

#include <QString>
#include <QWidget>

#include <array>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTableWidgetItem;

class SimBridge;

// 模拟器端控制界面：编辑话题频率/开关、己方与对方四槽数据、宏与波密钥，
// 组装 JSON 后调用 /radar_sim/apply_config。
class SimWindow : public QWidget {
  Q_OBJECT

 public:
  explicit SimWindow(SimBridge* bridge, const QString& config_dir, QWidget* parent = nullptr);

 private slots:
  void OnApplyConfig();
  void OnApplyEffect();
  void OnStatus(const QString& status);
  void OnApplyResult(bool accepted, const QString& message);

 private:
  static constexpr int kTopicCount = 10;
  static constexpr int kSlotCount = 4;
  static constexpr int kBuffCount = 5;

  void BuildUi();
  void LoadScenario(const QString& path);
  void LoadDefaults();
  QString BuildConfigJson(QString* error) const;

  SimBridge* bridge_{nullptr};
  QString config_dir_;

  QLabel* scenario_label_{nullptr};
  QCheckBox* running_check_{nullptr};
  QPushButton* apply_button_{nullptr};
  QLabel* status_label_{nullptr};
  QLabel* result_label_{nullptr};

  // 话题开关表
  std::array<QDoubleSpinBox*, kTopicCount> topic_rate_{};
  std::array<QCheckBox*, kTopicCount> topic_enabled_{};
  std::array<QTableWidgetItem*, kTopicCount> topic_count_{};

  // 对方四槽
  std::array<QSpinBox*, kSlotCount> opp_hp_{};
  std::array<QSpinBox*, kSlotCount> opp_ammo_{};
  std::array<QComboBox*, kSlotCount> opp_state_{};
  std::array<std::array<QSpinBox*, kBuffCount>, kSlotCount> opp_buff_{};
  std::array<QDoubleSpinBox*, kSlotCount> opp_x_{};
  std::array<QDoubleSpinBox*, kSlotCount> opp_y_{};

  // 己方四槽
  std::array<QSpinBox*, kSlotCount> ally_hp_{};
  std::array<QSpinBox*, kSlotCount> ally_max_hp_{};
  std::array<QDoubleSpinBox*, kSlotCount> ally_x_{};
  std::array<QDoubleSpinBox*, kSlotCount> ally_y_{};

  // 宏与波密钥
  QSpinBox* remaining_coin_{nullptr};
  QSpinBox* total_coin_{nullptr};
  QLineEdit* buff_status_{nullptr};
  QLineEdit* crossing_status_{nullptr};
  QSpinBox* fortify_center_x_{nullptr};
  QSpinBox* fortify_center_y_{nullptr};
  QSpinBox* fortify_radius_{nullptr};
  QLineEdit* wave_key_{nullptr};

  // 效果预设
  QComboBox* preset_combo_{nullptr};
  QComboBox* slot_combo_{nullptr};
  QPushButton* effect_button_{nullptr};
};

#endif  // RM27_REFEREE_UI__SIM_WINDOW_HPP_
