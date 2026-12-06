#!/usr/bin/env zsh

SCRIPT_PATH=$(dirname "$(realpath "$0")")
cd "$SCRIPT_PATH" || exit 1

CONDA_ENV_NAME=${CONDA_ENV_NAME:-}  # 修改部分：系统 APT 方案默认不激活 conda
CONDA_ROOT=${CONDA_ROOT:-"$HOME/miniconda3"}
PYTHON_BIN=${PYTHON_BIN:-/usr/bin/python3}  # 修改部分：系统 APT 方案使用系统 Python

# 修改部分：避免 Qt5 的 GTK3 平台主题读取 GNOME 46 已移除的 antialiasing 键导致 GLib 崩溃
unset QT_QPA_PLATFORMTHEME
export QT_STYLE_OVERRIDE=Fusion

# 修改部分：Wayland 下 Qt5 可能出现空白窗口，强制 X11 + 软件 OpenGL
if [[ -n "${WAYLAND_DISPLAY:-}" ]]; then
    export QT_QPA_PLATFORM=${QT_QPA_PLATFORM:-xcb}
    export QT_OPENGL=${QT_OPENGL:-software}
    export LIBGL_ALWAYS_SOFTWARE=${LIBGL_ALWAYS_SOFTWARE:-1}
fi

GFSK_PROGRAM="$PYTHON_BIN ./GFSK2_RX_BLUE.py"
RADIO_PROGRAM="ros2 run radio_recive radio_recive_node"

GFSK_PATTERN="GFSK2_RX_BLUE.py"
RADIO_PATTERN="radio_recive_node"

cleanup() {
    echo 'Script terminated by user'
    pkill -f "$GFSK_PATTERN" 2>/dev/null || true
    pkill -f "$RADIO_PATTERN" 2>/dev/null || true
    exec zsh
}

trap cleanup SIGINT

if [[ -n "$CONDA_ENV_NAME" && -f "$CONDA_ROOT/etc/profile.d/conda.sh" ]]
then
    source "$CONDA_ROOT/etc/profile.d/conda.sh"
    conda activate "$CONDA_ENV_NAME" || exit 1
fi

# 修改部分：系统 APT 方案下自动加载 ROS 2 Jazzy
if [[ -z "$ROS_DISTRO" && -f /opt/ros/jazzy/setup.zsh ]]; then
    source /opt/ros/jazzy/setup.zsh
fi

if [[ ! -f ./install/setup.zsh ]]; then
    echo 'ROS 2 workspace is not built. Follow README.md first.' >&2
    exit 1
fi
source ./install/setup.zsh || exit 1
echo "to be launched"

while true
do
    if pgrep -f "$GFSK_PATTERN" > /dev/null
    then
        echo "$GFSK_PROGRAM is running~"
    else
        echo "$GFSK_PROGRAM is not running, starting..."  # 修改部分：原提示会误报 launch failed
        eval $GFSK_PROGRAM &
    fi

    if pgrep -f "$RADIO_PATTERN" > /dev/null
    then
        echo "$RADIO_PROGRAM is running~"
    else
        echo "$RADIO_PROGRAM is not running, starting..."  # 修改部分：原提示会误报 launch failed
        eval $RADIO_PROGRAM &
    fi

    sleep 1
done
