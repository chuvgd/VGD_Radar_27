#include "ros_bridge.hpp"

#include <QCoreApplication>

#include <chrono>

RosBridge::RosBridge(QObject* parent) : QObject(parent) {
  node_ = rclcpp::Node::make_shared("rm27_referee_ui");

  frame_sub_ = node_->create_subscription<rm27_referee_interfaces::msg::RefereeFrame>(
    "/referee/frame", 100,
    [this](const rm27_referee_interfaces::msg::RefereeFrame::SharedPtr msg) {
      FrameView view;
      view.stamp = static_cast<double>(msg->stamp.sec) +
                   static_cast<double>(msg->stamp.nanosec) * 1e-9;
      view.direction = msg->direction;
      view.link = msg->link;
      view.cmd_id = msg->cmd_id;
      view.sender_id = msg->sender_id;
      view.receiver_id = msg->receiver_id;
      view.seq = msg->seq;
      view.data_len = msg->data_len;
      const int len = msg->data_len > msg->data.size() ? static_cast<int>(msg->data.size())
                                                       : static_cast<int>(msg->data_len);
      view.data = QByteArray(reinterpret_cast<const char*>(msg->data.data()), len);
      view.crc_ok = msg->crc_ok;
      emit frameReceived(view);
    });

  status_sub_ = node_->create_subscription<std_msgs::msg::String>(
    "/referee/link_status", 10,
    [this](const std_msgs::msg::String::SharedPtr msg) {
      emit linkStatusReceived(QString::fromStdString(msg->data));
    });

  timer_ = new QTimer(this);
  timer_->setInterval(10);  // 100 Hz 轮询，足够覆盖 30 Hz 的交互数据
  connect(timer_, &QTimer::timeout, this, &RosBridge::Poll);
  timer_->start();
}

RosBridge::~RosBridge() {
  if (timer_ != nullptr) {
    timer_->stop();
  }
  send_clients_.clear();
  rules_clients_.clear();
  frame_sub_.reset();
  status_sub_.reset();
  node_.reset();
}

RosBridge::SendRawClient::SharedPtr RosBridge::ClientFor(const std::string& link) {
  auto it = send_clients_.find(link);
  if (it != send_clients_.end()) {
    return it->second;
  }
  auto client = node_->create_client<rm27_referee_interfaces::srv::SendRawFrame>(
    "/referee/" + link + "/send_raw_frame");
  send_clients_[link] = client;
  return client;
}

bool RosBridge::ServiceReady(const QString& link) {
  auto client = ClientFor(link.toStdString());
  return client != nullptr && client->service_is_ready();
}

RosBridge::ApplyRulesClient::SharedPtr RosBridge::RulesClientFor(const std::string& link) {
  auto it = rules_clients_.find(link);
  if (it != rules_clients_.end()) {
    return it->second;
  }
  auto client = node_->create_client<rm27_referee_interfaces::srv::ApplyForwardRules>(
    "/referee/" + link + "/apply_forward_rules");
  rules_clients_[link] = client;
  return client;
}

bool RosBridge::CallApplyForwardRules(
  const QString& link, const QString& rules_json, QString* error) {
  auto client = RulesClientFor(link.toStdString());
  if (client == nullptr) {
    if (error != nullptr) {
      *error = "无法创建转发规则服务客户端";
    }
    return false;
  }
  if (!client->service_is_ready() &&
      !client->wait_for_service(std::chrono::milliseconds(100)))
  {
    if (error != nullptr) {
      *error = QString("链路 %1 的通信节点未运行（%2）")
                 .arg(link, QString::fromStdString(client->get_service_name()));
    }
    return false;
  }

  auto request =
    std::make_shared<rm27_referee_interfaces::srv::ApplyForwardRules::Request>();
  request->rules_json = rules_json.toStdString();

  const std::string link_std = link.toStdString();
  client->async_send_request(
    request,
    [this, link_std](
      rclcpp::Client<rm27_referee_interfaces::srv::ApplyForwardRules>::SharedFuture future) {
      try {
        const auto response = future.get();
        emit forwardRulesResult(
          QString::fromStdString(link_std), response->accepted,
          QString::fromStdString(response->message));
      } catch (const std::exception& e) {
        emit forwardRulesResult(
          QString::fromStdString(link_std), false,
          QString("服务调用失败: %1").arg(e.what()));
      }
    });
  return true;
}

bool RosBridge::CallSendRaw(
  const QString& link,
  const rm27_referee_interfaces::srv::SendRawFrame::Request& request,
  QString* error) {
  auto client = ClientFor(link.toStdString());
  if (client == nullptr) {
    if (error != nullptr) {
      *error = "无法创建服务客户端";
    }
    return false;
  }
  if (!client->service_is_ready() &&
      !client->wait_for_service(std::chrono::milliseconds(100)))
  {
    if (error != nullptr) {
      *error = QString("链路 %1 的发送节点未运行（%2）")
                 .arg(link, QString::fromStdString(client->get_service_name()));
    }
    return false;
  }

  const std::string link_std = link.toStdString();
  client->async_send_request(
    std::make_shared<rm27_referee_interfaces::srv::SendRawFrame::Request>(request),
    [this, link_std](
      rclcpp::Client<rm27_referee_interfaces::srv::SendRawFrame>::SharedFuture future) {
      try {
        const auto response = future.get();
        emit sendResult(
          QString::fromStdString(link_std), response->accepted,
          QString::fromStdString(response->message));
      } catch (const std::exception& e) {
        emit sendResult(
          QString::fromStdString(link_std), false,
          QString("服务调用失败: %1").arg(e.what()));
      }
    });
  return true;
}

void RosBridge::Poll() {
  // rclcpp 收到 SIGINT/SIGTERM 后会 shutdown，此时结束 Qt 事件循环
  if (!rclcpp::ok()) {
    QCoreApplication::quit();
    return;
  }
  if (node_) {
    rclcpp::spin_some(node_);
  }
}
