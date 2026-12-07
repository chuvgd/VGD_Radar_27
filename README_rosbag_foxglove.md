# Rosbag 回放与 Foxglove 可视化指南

本文档记录本项目（VGD_Radar_27，ROS 2 Jazzy）回放 rosbag、并用 Foxglove 查看图像 / 点云 / 地图的完整方法。

适用 bag：`rosbag/适应性训练第一把/merged_bag_0.db3`（2024-08-04 录制，约 7 分 16 秒，4.7 GB）

---

## 0. 前置准备

每次新开终端都要先 source 环境：

```bash
source /opt/ros/jazzy/setup.bash
cd /home/wys/LIDAR_PROJECT/VGD_Radar_27
source install/setup.bash
```

Foxglove 两种用法：

| 客户端                          | 说明                                                             |
| ------------------------------- | ---------------------------------------------------------------- |
| Foxglove 桌面版                 | `Open connection` 连实时数据；`Open local file` 开 mcap 文件 |
| 网页版 https://app.foxglove.dev | 只能 `Open connection` 连实时数据，不能开本地 db3              |

> **重要**：`Open local file` **不要**选 `.db3`。db3 只存类型名字、不存消息定义，自定义消息（`vision_interface/msg/*`）会报
> "ROS 2 的 .db3 文件不包含消息定义"。
> 看 db3 有两条正确路径：**① 实时 WebSocket 连接（推荐）**；② 先转成 `.mcap` 再开文件（见第 5 节）。

---

## 1. 方式一（推荐）：项目 launch + Foxglove WebSocket

### 1.1 启动

```bash
cd /home/wys/LIDAR_PROJECT/VGD_Radar_27
source /opt/ros/jazzy/setup.bash
source install/setup.bash
ros2 launch tdt_vision run_rosbag.launch.py
```

这个 launch 一次启动 5 个东西（见 `src/tdt_vision/launch/run_rosbag.launch.py`）：

| 节点                     | 作用                                                     |
| ------------------------ | -------------------------------------------------------- |
| `rosbag_player_node`   | 读 `.db3` 并循环发布（**不需要** metadata.yaml） |
| `radar_detect_node`    | 检测（yolo → 装甲板 → 数字分类）                       |
| `radar_resolve_node`   | 解算                                                     |
| `foxglove_bridge_node` | WebSocket 服务，默认端口 **8765**                  |
| `map_server`           | 发布地图 `/map`（见第 4 节）                           |

**不需要**再单独执行 `ros2 launch foxglove_bridge foxglove_bridge_launch.xml`，launch 已内置。

### 1.2 确认 bridge 在监听

```bash
ss -lntp | grep 8765
# 或
ros2 param get /foxglove_bridge_node port
```

### 1.3 关于 TF：什么时候才需要手动补静态 TF

bag 里**没有 `/tf`**。如果你只做"纯回放 + Foxglove"，没有任何节点提供 `rm_frame ↔ livox_frame` 的变换，3D 面板的 Fixed frame 下拉会是空的，这时才需要手动补一份（新开终端，保持运行）：

```bash
source /opt/ros/jazzy/setup.bash
ros2 run tf2_ros static_transform_publisher --frame-id rm_frame --child-frame-id livox_frame
```

- `rm_frame`：地图坐标系（`nav2_map_server` 的 `frame_id`，见 `map_server_launch.py`）
- `livox_frame`：点云坐标系（bag 内 `/livox/lidar` 的 `header.frame_id`）
- 省略位姿参数即为原点重合；如果点云位置明显偏移，再按实际标定补 `--x --y --z --yaw`

**如果同时启动了 `ros2 launch dynamic_cloud lidar.launch.py`，就不需要再发静态 TF**：
该 launch 里的 `localization` 会用 GICP 配准并发布真实的 `rm_frame → livox_frame`（见第 4 节末小节）。
此时再发一份全 0 的静态 TF，等于给同一对坐标系提供了两个来源，反而可能让点云停在错误位姿上。

验证当前有没有 TF：

```bash
ros2 run tf2_ros tf2_echo rm_frame livox_frame
# 有输出（translation/rotation）说明 TF 已存在；一直打印 "frame does not exist" 说明还没有
```

### 1.4 Foxglove 连接

1. 打开 Foxglove → **Open connection** → **Foxglove WebSocket**
2. URL 填：`ws://localhost:8765`
3. 连接成功左侧会列出话题

### 1.5 面板配置

| 内容     | 操作                                                                                                                       |
| -------- | -------------------------------------------------------------------------------------------------------------------------- |
| 相机画面 | **Add panel → Image** → Topic 选 `/camera1/image`                                                                |
| 点云     | **Add panel → 3D** → 设置里 **Fixed frame = `rm_frame`** → **Topics → +** → 勾选 `/livox/lidar` |
| 地图     | 同一个 3D 面板里继续勾选 **`/map`**                                                                                |
| 检测结果 | **Add panel → Raw Messages** → `/detect_result`                                                                  |
| 数值曲线 | **Add panel → Plot** → 展开 `/detect_result` 选字段                                                              |

点云参数参考（bag 实测）：`/livox/lidar` 约 24000 点/帧、10 Hz、`frame_id=livox_frame`。

### 1.6 launch 方式的完整话题表

| 话题                    | 类型                              | 来源                                                    |
| ----------------------- | --------------------------------- | ------------------------------------------------------- |
| `/camera1/image`      | `sensor_msgs/Image`             | rosbag_player 解码 JPEG 后发布（**best effort**） |
| `/livox/lidar`        | `sensor_msgs/PointCloud2`       | rosbag_player 直接转发                                  |
| `/match_info`         | `vision_interface/MatchInfo`    | rosbag_player                                           |
| `/sentry2RadarData`   | `vision_interface/Sentry2Radar` | rosbag_player                                           |
| `/detect_result`      | `vision_interface/DetectResult` | radar_detect_node                                       |
| `/map`                | `nav_msgs/OccupancyGrid`        | nav2_map_server（**transient local**）            |
| `/tf`, `/tf_static` | `tf2_msgs/*`                    | 静态 TF 发布器                                          |

---

## 2. 方式二：标准 `ros2 bag play`

适用于不想跑检测链路、只做纯回放的场景。

### 2.1 查看 bag 信息

```bash
ros2 bag info "/home/wys/LIDAR_PROJECT/VGD_Radar_27/rosbag/适应性训练第一把"
```

### 2.2 回放

```bash
# 全量回放（1 倍速，7 分 16 秒）
ros2 bag play "/home/wys/LIDAR_PROJECT/VGD_Radar_27/rosbag/适应性训练第一把"

# 只回放图像 + 点云（推荐，避开旧结构消息导致的报错）
ros2 bag play "/home/wys/LIDAR_PROJECT/VGD_Radar_27/rosbag/适应性训练第一把" \
  --topics /compressed_image /livox/lidar

# 0.5 倍速（便于观察/调试）
ros2 bag play "/home/wys/LIDAR_PROJECT/VGD_Radar_27/rosbag/适应性训练第一把" \
  --topics /compressed_image /livox/lidar --rate 0.5

# 循环播放
ros2 bag play "/home/wys/LIDAR_PROJECT/VGD_Radar_27/rosbag/适应性训练第一把" \
  --topics /compressed_image /livox/lidar --loop

# 从第 60 秒开始播
ros2 bag play "/home/wys/LIDAR_PROJECT/VGD_Radar_27/rosbag/适应性训练第一把" --start-offset 60
```

播放时键盘快捷键：`空格` 暂停/继续，`→` 单步，`↑/↓` 调速 ±10%。

> `ros2 bag play` **不会在终端打印任何图像/点云**，它只是把消息重新发布出去，终端静默是正常的。

### 2.3 配套启动 Foxglove bridge

如果只回放、没有启动 `lidar.launch.py`（即没有任何 TF），按 1.3 节手动发静态 TF；若已在跑雷达链路，则跳过：

```bash
# 终端 A：回放
ros2 bag play "/home/wys/LIDAR_PROJECT/VGD_Radar_27/rosbag/适应性训练第一把" \
  --topics /compressed_image /livox/lidar

# 终端 B：静态 TF
ros2 run tf2_ros static_transform_publisher --frame-id rm_frame --child-frame-id livox_frame

# 终端 C：bridge
ros2 launch foxglove_bridge foxglove_bridge_launch.xml
```

Foxglove 连接 `ws://localhost:8765` 后：

| 内容 | 配置                                                                               |
| ---- | ---------------------------------------------------------------------------------- |
| 图像 | Image 面板 → `/compressed_image`（Foxglove **原生支持** CompressedImage） |
| 点云 | 3D 面板 → Fixed frame `rm_frame` → 勾选 `/livox/lidar`                       |

### 2.4 用 rviz2 看（备选）

rviz2 的 Image 面板**不支持 CompressedImage**，需要转一道：

```bash
ros2 run image_transport republish compressed in:=/compressed_image raw out:=/camera/image
```

rviz2 里：Image 面板选 `/camera/image`；PointCloud2 面板选 `/livox/lidar`，**Fixed Frame 填 `livox_frame`**（不填会报 `No transform`）。

---

## 3. 两种方式对比

|                 | 方式一：项目 launch                              | 方式二：`ros2 bag play`                       |
| --------------- | ------------------------------------------------ | ----------------------------------------------- |
| 图像话题        | `/camera1/image`（已解码，QoS 为 best effort） | `/compressed_image`（压缩，需客户端自己支持） |
| 启动复杂度      | 一条命令                                         | 需 3 个终端（play + tf + bridge）               |
| 是否跑检测/解算 | 是                                               | 否                                              |
| 是否发布地图    | 是                                               | 否                                              |
| 适用场景        | 看完整系统                                       | 只看原始数据                                    |

> **不要同时开两种方式**：会重复发布同名话题（`/livox/lidar`），导致数据错乱。

---

## 4. 地图 UI 怎么看（可以看）

`ros2 launch tdt_vision run_rosbag.launch.py` 会通过 `map_server_launch.py` 启动 **nav2_map_server**，自动 configure + activate，然后持续发布：

| 项       | 值                                                |
| -------- | ------------------------------------------------- |
| 话题     | `/map`                                          |
| 类型     | `nav_msgs/OccupancyGrid`                        |
| 坐标系   | `rm_frame`                                      |
| 地图文件 | `src/tdt_vision/maps/map.yaml` + `RM2026.png` |
| 分辨率   | 0.015376167 m/像素                                |
| 尺寸     | 1672 × 941 像素 ≈ **25.71 m × 14.47 m**  |
| 原点     | `[0.0, 0.0, 0.0]`                               |

### 在 Foxglove 3D 面板中显示

1. 3D 面板 → 设置 → **Fixed frame 选 `rm_frame`**
2. **Topics → + → 勾选 `/map`**
3. 视角操作：按住鼠标拖动旋转，滚轮缩放；找不到地图时点面板的 **Fit view**

地图渲染为平铺的栅格平面，可与 `/livox/lidar` 点云叠加在同一 3D 面板中（前提是第 1.3 节的静态 TF 已发布）。

### 在 rviz2 中显示

```bash
rviz2
# Add → By topic → /map → Map
# Fixed Frame 选 rm_frame
```

### 如果地图不显示

`/map` 是 **transient local（latched）** 话题，订阅方必须声明同样 durability 才能收到最后一条：

- Foxglove：左侧 Topics 点开 `/map`，把 **QoS → Durability** 设为 **Transient local**
- rviz2：Map 显示项的 Topic 默认配置即可

### 本地小地图窗口 debug_map（带编号红蓝点的那个）

项目里还有一个"赛场小地图 + 编号点"的本地窗口，代码在 `src/fusion/debug_map/debug_map.cpp`。
它不是 Qt 程序，而是 OpenCV `cv::imshow`（Ubuntu 上 highgui 后端就是 Qt，所以窗口看起来像 Qt）。

**启动（必须在项目根目录）**：

```bash
cd /home/wys/LIDAR_PROJECT/VGD_Radar_27
source /opt/ros/jazzy/setup.bash && source install/setup.bash
ros2 run debug_map debug_map
```

它做的事：把 `config/RM2026.png` 缩放到 700×375（28 m × 15 m 赛场），叠加 **蓝/红实心圆点 + 编号 1~6**。

| 依赖                           | 说明                                                                         |
| ------------------------------ | ---------------------------------------------------------------------------- |
| 相对路径 `config/RM2026.png` | **必须在项目根目录运行**，否则窗口全黑                                 |
| 订阅 `/resolve_result`       | 相机链路解算结果（run_rosbag.launch.py 里的 `radar_resolve_node` 发布）    |
| 订阅 `/kalman_detect`        | 雷达跟踪结果（由 `kalman_filter` 发布，run_rosbag **不包含**）       |
| 订阅 `/match_info`           | 用于判断己方颜色；bag 内该消息为旧结构，实际收不到                           |
| 刷新时机                       | 只在收到 `/resolve_result` 时刷新（`camera_callback` → `show_map()`） |

**验证有数据**：

```bash
ros2 topic hz /resolve_result
```

**看不到点的常见原因**：

1. `/resolve_result` 没数据 → 检查检测链路；
2. `/match_info` 收不到 → `match_info.self_color` 恒为 0 → 代码走 `28-x / 15-y` 镜像分支，点被画到场外；
   可手动喂一条验证：
   ```bash
   ros2 topic pub --once /match_info vision_interface/msg/MatchInfo "{self_color: 2}"
   ```
3. 解算坐标超出 0~28 / 0~15 范围（相机-场地单应矩阵 `config/out_matrix.yaml` 与录制时云台位姿不符）→ 点画在画布外，看不到。

### 为什么地图上"没有锁定"（没有跟踪轨迹）

`run_rosbag.launch.py` 只启动了**视觉链路**：

```
rosbag_player → radar_detect_node → radar_resolve_node → /resolve_result → debug_map
```

而"跟踪 / 锁定"属于**雷达链路**，是另一套 launch：

```
/livox/lidar → dynamic_cloud → /livox/lidar_dynamic → cluster → /livox/lidar_cluster
            → kalman_filter → /kalman_detect → debug_map
```

需要额外启动：

```bash
ros2 launch dynamic_cloud lidar.launch.py
```

该 launch 同时启动 `localization`、`dynamic_cloud`、`cluster`、`kalman_filter` 四个节点。
其中 `localization` 会自己发布 `rm_frame → livox_frame` 的 TF（所以启动它后就不需要再手动发静态 TF）。

### 启动 `lidar.launch.py` 报 `undefined symbol: libusb_set_option`（播了 bag 也没有 `/livox/lidar_cluster`）

**现象**

- `ros2 launch dynamic_cloud lidar.launch.py` 终端里报：
  ```
  Failed to load library: ... /lib/x86_64-linux-gnu/libpcl_io.so.1.14:
  undefined symbol: libusb_set_option
  ```
- `ros2 node list` 里只有 `/cluster_node`、`/kalman_filter_node`，**没有** `/localization_node`、`/dynamic_cloud_node`
- `ros2 topic hz /livox/lidar_cluster` 没有输出
- 但 `ros2 topic hz /kalman_detect` 一直有约 20 Hz —— **这是假象**：`kalman_filter` 用 50 ms 定时器无条件发布（`kalman_filter.cpp:17`、`:318`），与有没有雷达数据无关

**原因：海康 MVS SDK 自带的旧 libusb 遮蔽了系统 libusb**

`/opt/MVS/lib/64/libusb-1.0.so.0` 是 MVS 自带的旧版本（约 96 KB），没有 `libusb_set_option` 符号；
MVS 安装脚本把 `/opt/MVS/lib/64:/opt/MVS/lib/32` 写进了 `LD_LIBRARY_PATH`（`/etc/profile`、`~/.profile`、`~/.bashrc` 都可能有）。

而动态链接器的搜索顺序是：

```
DT_RPATH → LD_LIBRARY_PATH → DT_RUNPATH → /etc/ld.so.cache → /lib:/usr/lib
```

**`LD_LIBRARY_PATH` 里的任何目录都优先于系统默认路径**，所以系统 `libpcl_io.so.1.14` 会被链接到海康那份旧 libusb，`dlopen` 时报缺符号。`localization`、`dynamic_cloud` 都依赖 `pcl_io` → 加载失败；`cluster`、`kalman_filter` 不依赖 → 正常加载。

检查方法：

```bash
ldd /lib/x86_64-linux-gnu/libpcl_io.so.1.14 | grep usb
# 错误状态：libusb-1.0.so.0 => /opt/MVS/lib/64/libusb-1.0.so.0
```

> 注意：把 MVS 路径**追加**到 `LD_LIBRARY_PATH` 末尾**没有用**。`LD_LIBRARY_PATH` 整体优先于 `/lib`，位置只影响它和其它自定义目录（cuda、TensorRT）的先后。

**修复：给雷达终端单独指定系统 libusb（不影响相机）**

```bash
# 一次性：建一个只放系统 libusb 的目录
mkdir -p ~/syslib64
ln -sf /lib/x86_64-linux-gnu/libusb-1.0.so.0.4.0 ~/syslib64/libusb-1.0.so.0

# 每次启动雷达链路（必须在项目根目录）
cd /home/wys/LIDAR_PROJECT/VGD_Radar_27
source /opt/ros/jazzy/setup.bash
source install/setup.bash
LD_LIBRARY_PATH=$HOME/syslib64:$LD_LIBRARY_PATH ros2 launch dynamic_cloud lidar.launch.py
```

等价的另一种写法（不建目录）：

```bash
LD_PRELOAD=/lib/x86_64-linux-gnu/libusb-1.0.so.0 ros2 launch dynamic_cloud lidar.launch.py
```

**验证**

```bash
# 1. 库解析正确
LD_LIBRARY_PATH=$HOME/syslib64:$LD_LIBRARY_PATH ldd /lib/x86_64-linux-gnu/libpcl_io.so.1.14 | grep usb
# 正确状态：libusb-1.0.so.0 => /home/wys/syslib64/libusb-1.0.so.0

# 2. 链路有数据
ros2 topic echo /livox/lidar_dynamic --field width --once   # 非 0（实测约 2593）
ros2 topic hz /livox/lidar_cluster                          # 约 10 Hz
```

**注意事项**

- 必须在**项目根目录**启动：`config/RM2026.pcd` 是相对路径（`localization.cpp`、`dynamic_cloud.cpp`），换目录会打印 `Failed to load` / `Couldn't read file map.pcd`，动态点恒为空；
- 只保留**一个** `lidar_container`。如果 `ros2 node list` 里出现多个 `/cluster_node`、`/kalman_filter_node`，说明之前启动的没退干净，先全部 Ctrl+C 再重开；
- 跑雷达链路时**不要同时保留**第 1.3 节手动发的 `static_transform_publisher`（全 0 静态 TF），否则会盖住 localization 用 GICP 算出来的真实 TF。

### 为什么加上雷达链路后，`/map` 和 `/livox/lidar` 点云能对齐了

`/map` 的坐标系是 `rm_frame`，`/livox/lidar` 的是 `livox_frame`，Foxglove/rviz2 靠 **TF** 把点云变换到 `rm_frame` 再叠加到地图上：

- 只跑 `run_rosbag.launch.py` 时：bag 里没有 `/tf`，只能手动发**全 0 的静态 TF**，等于假设"雷达在地图原点、没有旋转" → 点云和地图对不齐；
- 启动 `lidar.launch.py` 后：`localization` 用 **GICP** 把实时点云与先验地图点云 `config/RM2026.pcd` 配准，得到 4×4 位姿并发布 `rm_frame → livox_frame` → 点云落到地图上的真实位置，就对齐了。

GICP 由 `localization.cpp` 的 `align()` 执行，`fitnessScore < 0.2` 才认为收敛（`has_aligned_`）；首次需要先积累若干帧再配准，所以刚启动时 TF 可能还没出现。

如果仍然对不齐，按顺序排查：

1. 是否还留着全 0 静态 TF（两个 TF 源冲突）；
2. GICP 是否收敛：看终端里的 `calib result : <fitnessScore>`，数值应小于 0.2；
3. `/map`（`RM2026.png` + `map.yaml`）与 `RM2026.pcd` 的坐标系、分辨率是否一致；
4. 录制时雷达的实际摆放与地图先验差异过大，GICP 可能收敛到局部最优。

---

## 5. 可选：db3 转 mcap（脱离 ROS 直接开文件）

只有当你需要「不启动 ROS，直接用 Foxglove 打开文件」时才需要这一步。

```bash
cd /home/wys/LIDAR_PROJECT/VGD_Radar_27
source /opt/ros/jazzy/setup.bash
source install/setup.bash

cat > /tmp/convert.yaml << 'EOF'
output_bags:
  - uri: /tmp/merged_bag_mcap
    storage_id: mcap
    all: true
EOF

ros2 bag convert -i "rosbag/适应性训练第一把" -o /tmp/convert.yaml
```

生成的 `*.mcap`（可能带 `.zstd` 后缀）若被压缩，先解压：

```bash
unzstd /tmp/merged_bag_mcap/*.mcap.zstd
# 得到 .mcap 文件后，Foxglove → Open local file 选择它
```

注意事项：

- mcap 内嵌消息定义，所以自定义消息不会再报"不包含消息定义"；
- 但 mcap 里**依然没有 TF**，3D 面板仍需先发第 1.3 节的静态 TF；
- `/match_info` 是旧结构（32 字节 vs 当前定义的 40 字节），会解码失败，忽略即可。

> `rosbag/适应性训练第一把_mcap/` 下已有转换产物（约 3.9 GiB 的 `.mcap.zstd`），确认 WebSocket 方案可用后可直接删除以节省空间。

---

## 6. 常见问题

**Q1：Foxglove 打开 db3 报"不包含消息定义"**
A：db3 不含 `.msg` 定义。改用 WebSocket 实时连接（第 1 节），或转 mcap（第 5 节）。

**Q2：3D 面板的 Fixed frame 下拉是空的，任何主题都加不进去**
A：整个 TF 树为空（`ros2 run tf2_ros tf2_echo rm_frame livox_frame` 一直报 `frame does not exist`）。二选一：
① 启动 `ros2 launch dynamic_cloud lidar.launch.py`，由 `localization` 发布 TF（推荐，位姿是真实的）；
② 按第 1.3 节手动发静态 TF（全 0，仅用于纯回放看位置）。

**Q3：`/camera1/image` 加上了但画面是黑的**
A：该话题使用 `SensorDataQoS`（best effort），bridge 默认 reliable 收不到。在 Foxglove 左侧 Topics 点开该话题，把 **QoS → Reliability** 改为 **Best effort**。

**Q4：点云加上了但一片空白**
A：① Fixed frame 不对；② 视角不在点云位置，点 **Fit view**；③ 确认 `ros2 topic hz /livox/lidar` 有频率输出。

**Q5：`ros2 bag play` 报 `Fast CDR exception deserializing ... MatchInfo`**
A：bag 是 2024-08 录的，`MatchInfo.msg` / `Sentry2Radar.msg` 之后改过字段，旧数据与新定义不匹配。用 `--topics /compressed_image /livox/lidar` 过滤即可，不影响图像和点云。

**Q6：`ros2 bag info` 报 `Could not find metadata file`**
A：该 bag 是裸 db3。`rosbag/适应性训练第一把/metadata.yaml` 已手工生成好（Jazzy schema v9），若丢失可按第 7 节说明恢复。

**Q7：launch 后终端刷屏 `Detect!`**
A：正常，表示每帧图像都进入了检测回调。bag 会无限循环，且以最高速度回放。过滤日志：

```bash
ros2 launch tdt_vision run_rosbag.launch.py 2>&1 | grep -v "Detect!"
```

**Q8：地图上只有散点，没有跟踪轨迹 / "锁定"**
A：`run_rosbag.launch.py` 不含雷达链路（`dynamic_cloud`/`cluster`/`kalman_filter`），`/kalman_detect` 无人发布。需要额外执行 `ros2 launch dynamic_cloud lidar.launch.py`。详见第 4 节。
如果启动时报 `undefined symbol: libusb_set_option`，先按第 4 节"海康 MVS 的 libusb 冲突"一节修复。

**Q9：这个 bag 是不是画质差 / 年代太久导致用不了**
A：画质不差——实测 JPEG **4096×3000**、约 748 KB/帧、9.5 fps；点云 24000 点/帧、10 Hz，连续 436 s。
真正的限制是**它只包含视觉+雷达原始数据**：没有 `/tf`、没有云台角、`/match_info` 是旧结构（32 字节 vs 当前 40 字节）。
所以视觉链路能跑，而依赖云台角/裁判系统/融合的环节会缺数据，属于"数据不全"，不是"文件损坏"。

**Q10：`ros2 topic hz /livox/lidar_cluster` 没输出，但 `/kalman_detect` 有输出，是雷达链路正常吗？**
A：不是。`/kalman_detect` 由 `kalman_filter` 的 50 ms 定时器无条件发布，**有频率不代表有数据**。
`/livox/lidar_cluster` 没输出通常是 `localization` 和 `dynamic_cloud` 两个组件没加载成功（典型原因：海康 MVS 的旧 `libusb` 遮蔽系统库，报 `undefined symbol: libusb_set_option`）。
排查与修复见第 4 节"启动 `lidar.launch.py` 报 `undefined symbol: libusb_set_option`"。

**Q11：Foxglove 里 `/map` 和 `/livox/lidar` 点云对不齐**
A：说明摄像头/雷达没有真实 TF，点云被按"雷达在地图原点"处理。只跑 `run_rosbag.launch.py` 时只能手动发全 0 静态 TF，必然对不齐；
启动 `lidar.launch.py` 后由 `localization` 的 **GICP** 配准并发布 `rm_frame → livox_frame`，才会对齐。详见第 4 节末小节。

---

## 7. 附：`适应性训练第一把` bag 内容

`ros2 bag info` 实测：

```
Bag size:  4.7 GiB
Duration:  436.39 s
Messages:  12859
  /compressed_image  sensor_msgs/msg/CompressedImage   4130 条
  /livox/lidar       sensor_msgs/msg/PointCloud2       4364 条
  /match_info        vision_interface/msg/MatchInfo    2182 条
  /sentry2RadarData  vision_interface/msg/Sentry2Radar 2183 条
```

- 该 bag 由较老版本工具录制（sqlite schema 3 / Humble 时代），目录内缺少 `metadata.yaml`；
- 仓库内已有的 `metadata.yaml` 是手工补写的 Jazzy 版本（`version: 9`），**仅用于让 `ros2 bag info/play` 等标准工具可用**；项目自带的 `rosbag_player` 直接读 `.db3`，不依赖它；
- 手工补写的 `metadata.yaml` 建议**不要提交 git**（队友看到会困惑），如已提交请在 `.gitignore` 中排除；
- bag 内**没有任何 TF**，所以 Foxglove/rviz2 的 3D 显示必须先手动发静态 TF（第 1.3 节）。
