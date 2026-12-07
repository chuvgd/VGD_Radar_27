cmake_minimum_required(VERSION 3.8)
project(rm27_protocol CXX)

if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(ament_cmake REQUIRED)
find_package(yaml-cpp REQUIRED)

add_library(${PROJECT_NAME} SHARED
  src/crc.cpp
  src/frame.cpp
  src/command_def.cpp
  src/commands.cpp
  src/serial_port.cpp
  src/rate_limiter.cpp
  src/config.cpp
)

target_compile_options(${PROJECT_NAME} PRIVATE -Wall -Wextra)
target_include_directories(${PROJECT_NAME} PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)
target_link_libraries(${PROJECT_NAME} PUBLIC yaml-cpp)

install(DIRECTORY include/ DESTINATION include)
install(TARGETS ${PROJECT_NAME}
  EXPORT export_${PROJECT_NAME}
  ARCHIVE DESTINATION lib
  LIBRARY DESTINATION lib
  RUNTIME DESTINATION bin
)

ament_export_targets(export_${PROJECT_NAME} HAS_LIBRARY_TARGET)
ament_export_include_directories(include)
ament_export_libraries(${PROJECT_NAME})
ament_export_dependencies(yaml-cpp)

if(BUILD_TESTING)
  find_package(ament_cmake_gtest REQUIRED)

  ament_add_gtest(test_crc test/test_crc.cpp)
  target_link_libraries(test_crc ${PROJECT_NAME})

  ament_add_gtest(test_frame test/test_frame.cpp)
  target_link_libraries(test_frame ${PROJECT_NAME})

  ament_add_gtest(test_commands test/test_commands.cpp)
  target_link_libraries(test_commands ${PROJECT_NAME})
endif()

ament_package()
