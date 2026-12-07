cmake_minimum_required(VERSION 3.10)
project(TDT_Camera CXX)

# 海康 MVS SDK 封装库（自包含，不依赖 ament 变量，被父 CMakeLists add_subdirectory 引入）
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(TDT_Camera STATIC src/TDT_Camera.cpp)

# 节点以 #include "TDT_CameraApi.h" 引用，头文件路径必须暴露
target_include_directories(TDT_Camera PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

# MVS SDK：头文件与 libMvCameraControl.so（运行期还需同目录 libFormatConversion.so，
# 由 run.sh 的 LD_LIBRARY_PATH=/opt/MVS/lib/64 覆盖）
target_include_directories(TDT_Camera PRIVATE /opt/MVS/include)
find_library(MVSDK_LIB MvCameraControl PATHS /opt/MVS/lib/64 NO_DEFAULT_PATH)
if(NOT MVSDK_LIB)
  message(FATAL_ERROR "MVS SDK 未找到: /opt/MVS/lib/64 下没有 libMvCameraControl.so")
endif()
target_link_libraries(TDT_Camera PUBLIC ${MVSDK_LIB})
