cmake_minimum_required(VERSION 3.8)
project(rm27_referee_node CXX)

if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(std_msgs REQUIRED)
find_package(ament_index_cpp REQUIRED)
find_package(rm27_protocol REQUIRED)
find_package(rm27_referee_interfaces REQUIRED)
find_package(vision_interface REQUIRED)
find_package(radio_interface REQUIRED)
find_package(yaml-cpp REQUIRED)

add_executable(rm27_comm_node src/rm27_comm_node.cpp)
ament_target_dependencies(rm27_comm_node
  rclcpp
  std_msgs
  ament_index_cpp
  rm27_protocol
  rm27_referee_interfaces
  vision_interface
  radio_interface
)
target_link_libraries(rm27_comm_node ${YAML_CPP_LIBRARIES})
target_compile_options(rm27_comm_node PRIVATE -Wall -Wextra)

install(TARGETS rm27_comm_node DESTINATION lib/${PROJECT_NAME})

# 配置文件随包安装，节点用 config_dir 参数指向该目录
install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/../../config/
  DESTINATION share/${PROJECT_NAME}/config
)
install(DIRECTORY launch DESTINATION share/${PROJECT_NAME})

ament_package()
