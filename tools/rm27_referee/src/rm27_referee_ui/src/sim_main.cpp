#include <QApplication>

#include <cstdlib>
#include <exception>
#include <string>

#include "ament_index_cpp/get_package_share_directory.hpp"
#include "rclcpp/rclcpp.hpp"

#include "sim_bridge.hpp"
#include "sim_window.hpp"

namespace {

// 与 comm_ui 一致：优先用环境变量指定配置目录，否则用安装后的共享目录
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

  QApplication app(argc, argv);

  const std::string config_dir = ResolveConfigDir();

  SimBridge bridge;
  SimWindow window(&bridge, QString::fromStdString(config_dir));
  window.show();

  const int code = app.exec();
  rclcpp::shutdown();
  return code;
}
