#include "sim_bridge.hpp"

#include <QCoreApplication>

#include <chrono>

SimBridge::SimBridge(QObject* parent) : QObject(parent) {
  node_ = rclcpp::Node::make_shared("rm27_sim_ui");

  status_sub_ = node_->create_subscription<std_msgs::msg::String>(
    "/radar_sim/status", 10,
    [this](const std_msgs::msg::String::SharedPtr msg) {
      emit simStatusReceived(QString::fromStdString(msg->data));
    });

  client_ = node_->create_client<rm27_referee_interfaces::srv::ApplySimConfig>(
    "/radar_sim/apply_config");

  timer_ = new QTimer(this);
  timer_->setInterval(10);  // 100 Hz 轮询，与 RosBridge 一致
  connect(timer_, &QTimer::timeout, this, &SimBridge::Poll);
  timer_->start();
}

SimBridge::~SimBridge() {
  if (timer_ != nullptr) {
    timer_->stop();
  }
  status_sub_.reset();
  client_.reset();
  node_.reset();
}

bool SimBridge::CallApplyConfig(const QString& config_json, QString* error) {
  if (client_ == nullptr) {
    if (error != nullptr) {
      *error = "无法创建模拟器配置服务客户端";
    }
    return false;
  }
  if (!client_->service_is_ready() &&
      !client_->wait_for_service(std::chrono::milliseconds(100)))
  {
    if (error != nullptr) {
      *error = QString("模拟器节点未运行（%1）")
                 .arg(QString::fromStdString(client_->get_service_name()));
    }
    return false;
  }

  auto request = std::make_shared<rm27_referee_interfaces::srv::ApplySimConfig::Request>();
  request->config_json = config_json.toStdString();

  client_->async_send_request(
    request,
    [this](rclcpp::Client<rm27_referee_interfaces::srv::ApplySimConfig>::SharedFuture future) {
      try {
        const auto response = future.get();
        emit applyConfigResult(
          response->accepted, QString::fromStdString(response->message));
      } catch (const std::exception& e) {
        emit applyConfigResult(false, QString("服务调用失败: %1").arg(e.what()));
      }
    });
  return true;
}

void SimBridge::Poll() {
  // rclcpp 收到 SIGINT/SIGTERM 后会 shutdown，此时结束 Qt 事件循环
  if (!rclcpp::ok()) {
    QCoreApplication::quit();
    return;
  }
  if (node_) {
    rclcpp::spin_some(node_);
  }
}
