cmake_minimum_required(VERSION 3.8)
project(rm27_referee_ui CXX)

if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(std_msgs REQUIRED)
find_package(ament_index_cpp REQUIRED)
find_package(Qt5 REQUIRED COMPONENTS Widgets)
find_package(rm27_protocol REQUIRED)
find_package(rm27_referee_interfaces REQUIRED)
find_package(yaml-cpp REQUIRED)
# nlohmann/json 为系统头文件；找到 target 时链接，找不到也不影响编译
find_package(nlohmann_json QUIET)

# 多机通信端 UI：帧列表/解码详情/链路状态/手动发送 + 订阅转发
add_executable(comm_ui
  src/main.cpp
  src/main_window.cpp
  src/ros_bridge.cpp
  src/frame_decode.cpp
  src/send_panel.cpp
  src/forward_panel.cpp
)
ament_target_dependencies(comm_ui
  rclcpp
  std_msgs
  ament_index_cpp
  rm27_protocol
  rm27_referee_interfaces
)
target_link_libraries(comm_ui Qt5::Widgets yaml-cpp)
if(nlohmann_json_FOUND)
  target_link_libraries(comm_ui nlohmann_json::nlohmann_json)
endif()
target_compile_options(comm_ui PRIVATE -Wall -Wextra)

# 模拟器端 UI：话题/四槽数据/宏与波密钥编辑 + 应用配置
add_executable(sim_ui
  src/sim_main.cpp
  src/sim_window.cpp
  src/sim_bridge.cpp
)
ament_target_dependencies(sim_ui
  rclcpp
  std_msgs
  ament_index_cpp
  rm27_protocol
  rm27_referee_interfaces
)
target_link_libraries(sim_ui Qt5::Widgets yaml-cpp)
if(nlohmann_json_FOUND)
  target_link_libraries(sim_ui nlohmann_json::nlohmann_json)
endif()
target_compile_options(sim_ui PRIVATE -Wall -Wextra)

install(TARGETS comm_ui sim_ui DESTINATION lib/${PROJECT_NAME})

if(BUILD_TESTING)
  find_package(ament_cmake_gtest REQUIRED)

  ament_add_gtest(test_frame_decode
    test/test_frame_decode.cpp
    src/frame_decode.cpp
  )
  target_include_directories(test_frame_decode PRIVATE
    src
    ${rm27_protocol_INCLUDE_DIRS}
  )
  target_link_libraries(test_frame_decode Qt5::Core ${rm27_protocol_LIBRARIES})
endif()

ament_package()
