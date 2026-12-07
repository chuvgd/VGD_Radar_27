#ifndef RM27_REFEREE_UI__ROS_BRIDGE_HPP_
#define RM27_REFEREE_UI__ROS_BRIDGE_HPP_

#include <QObject>
#include <QString>
#include <QTimer>

#include <map>
#include <memory>

#include "rclcpp/rclcpp.hpp"
#include "rm27_referee_interfaces/msg/referee_frame.hpp"
#include "rm27_referee_interfaces/srv/apply_forward_rules.hpp"
#include "rm27_referee_interfaces/srv/send_raw_frame.hpp"
#include "std_msgs/msg/string.hpp"

#include "frame_view.hpp"

// 将 ROS 订阅/服务回调转成 Qt 信号；使用 QTimer 在 GUI 线程内 spin_some，避免多线程
class RosBridge : public QObject {
  Q_OBJECT

 public:
  explicit RosBridge(QObject* parent = nullptr);
  ~RosBridge() override;

  // 调用 /referee/<link>/send_raw_frame；结果通过 sendResult 信号异步返回
  bool CallSendRaw(
    const QString& link,
    const rm27_referee_interfaces::srv::SendRawFrame::Request& request,
    QString* error);

  // 服务是否已就绪（节点已启动且完成发现）
  bool ServiceReady(const QString& link);

  // 调用 /referee/<link>/apply_forward_rules；结果通过 forwardRulesResult 信号异步返回
  bool CallApplyForwardRules(const QString& link, const QString& rules_json, QString* error);

 signals:
  void frameReceived(FrameView frame);
  void linkStatusReceived(QString status);
  void sendResult(QString link, bool accepted, QString message);
  void forwardRulesResult(QString link, bool accepted, QString message);

 private:
  using SendRawClient = rclcpp::Client<rm27_referee_interfaces::srv::SendRawFrame>;
  using ApplyRulesClient = rclcpp::Client<rm27_referee_interfaces::srv::ApplyForwardRules>;

  void Poll();
  SendRawClient::SharedPtr ClientFor(const std::string& link);
  ApplyRulesClient::SharedPtr RulesClientFor(const std::string& link);

  rclcpp::Node::SharedPtr node_;
  rclcpp::Subscription<rm27_referee_interfaces::msg::RefereeFrame>::SharedPtr frame_sub_;
  rclcpp::Subscription<std_msgs::msg::String>::SharedPtr status_sub_;
  std::map<std::string, SendRawClient::SharedPtr> send_clients_;
  std::map<std::string, ApplyRulesClient::SharedPtr> rules_clients_;
  QTimer* timer_{nullptr};
};

#endif  // RM27_REFEREE_UI__ROS_BRIDGE_HPP_
