#include <QApplication>
#include <QMessageBox>

#include <cstdlib>
#include <exception>
#include <string>

#include "ament_index_cpp/get_package_share_directory.hpp"
#include "rclcpp/rclcpp.hpp"
#include "rm27_protocol/config.hpp"

#include "frame_view.hpp"
#include "main_window.hpp"
#include "ros_bridge.hpp"

namespace {

// 与节点一致：优先用环境变量指定配置目录，否则用安装后的共享目录
std::string ResolveConfigDir() {
  const char* env = std::getenv("RM27_REFEREE_CONFIG_DIR");
  if (env != nullptr && env[0] != '\0') {
    return env;
  }
  try {
    return ament_index_cpp::get_package_share_directory("rm27_referee_node") + "/config";
  } catch (const std::exception&) {
    return "config";
  }
}

}  // namespace

int main(int argc, char** argv) {
  rclcpp::init(argc, argv);
  qRegisterMetaType<FrameView>("FrameView");

  QApplication app(argc, argv);

  const std::string config_dir = ResolveConfigDir();
  rm27::ToolConfig config;
  std::string error;
  if (!rm27::LoadToolConfig(config_dir, &config, &error)) {
    QMessageBox::critical(
      nullptr, "配置加载失败",
      QString::fromStdString(error + "\n配置目录: " + config_dir));
    rclcpp::shutdown();
    return 1;
  }

  RosBridge bridge;
  MainWindow window(&bridge, config);
  window.show();

  const int code = app.exec();
  rclcpp::shutdown();
  return code;
}
