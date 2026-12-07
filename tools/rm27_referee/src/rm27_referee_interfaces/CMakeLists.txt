cmake_minimum_required(VERSION 3.8)
project(rm27_referee_interfaces)

find_package(ament_cmake REQUIRED)
find_package(builtin_interfaces REQUIRED)
find_package(rosidl_default_generators REQUIRED)

rosidl_generate_interfaces(${PROJECT_NAME}
  "msg/RefereeFrame.msg"
  "msg/EnemyBuffStatus.msg"
  "msg/OpponentPosition.msg"
  "msg/OpponentHp.msg"
  "msg/OpponentAmmo.msg"
  "msg/OpponentMacroStatus.msg"
  "msg/OpponentWaveKey.msg"
  "msg/RadarDecision.msg"
  "msg/RadarInfo.msg"
  "srv/SendRawFrame.srv"
  "srv/ApplySimConfig.srv"
  "srv/ApplyForwardRules.srv"
  DEPENDENCIES builtin_interfaces
)

ament_export_dependencies(rosidl_default_runtime)
ament_package()
