#ifndef RM27_REFEREE_UI__SIM_BRIDGE_HPP_
#define RM27_REFEREE_UI__SIM_BRIDGE_HPP_

#include <QObject>
#include <QString>
#include <QTimer>

#include <memory>

#include "rclcpp/rclcpp.hpp"
#include "rm27_referee_interfaces/srv/apply_sim_config.hpp"
#include "std_msgs/msg/string.hpp"

// 模拟器端 ROS 桥：订阅 /radar_sim/status，调用 /radar_sim/apply_config。
// 与 RosBridge 一致，使用 QTimer 在 GUI 线程内 spin_some。
class SimBridge : public QObject {
  Q_OBJECT

 public:
  explicit SimBridge(QObject* parent = nullptr);
  ~SimBridge() override;

  // 调用 /radar_sim/apply_config；结果通过 applyConfigResult 信号异步返回
  bool CallApplyConfig(const QString& config_json, QString* error);

 signals:
  void simStatusReceived(QString status);
  void applyConfigResult(bool accepted, QString message);

 private:
  using ApplyConfigClient = rclcpp::Client<rm27_referee_interfaces::srv::ApplySimConfig>;

  void Poll();

  rclcpp::Node::SharedPtr node_;
  rclcpp::Subscription<std_msgs::msg::String>::SharedPtr status_sub_;
  ApplyConfigClient::SharedPtr client_;
  QTimer* timer_{nullptr};
};

#endif  // RM27_REFEREE_UI__SIM_BRIDGE_HPP_
