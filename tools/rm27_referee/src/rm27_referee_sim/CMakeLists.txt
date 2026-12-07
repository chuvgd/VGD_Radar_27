cmake_minimum_required(VERSION 3.8)
project(rm27_referee_sim CXX)

if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(ament_index_cpp REQUIRED)
find_package(rm27_protocol REQUIRED)
find_package(rm27_referee_interfaces REQUIRED)
find_package(radio_interface REQUIRED)
find_package(vision_interface REQUIRED)
find_package(std_msgs REQUIRED)
find_package(yaml-cpp REQUIRED)

add_executable(radar_sim_node src/radar_sim_node.cpp)
ament_target_dependencies(radar_sim_node
  rclcpp
  ament_index_cpp
  rm27_protocol
  rm27_referee_interfaces
  radio_interface
  vision_interface
  std_msgs
)
target_link_libraries(radar_sim_node yaml-cpp)
target_compile_options(radar_sim_node PRIVATE -Wall -Wextra)

install(TARGETS radar_sim_node DESTINATION lib/${PROJECT_NAME})
install(DIRECTORY launch DESTINATION share/${PROJECT_NAME})

ament_package()
