from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node
from launch_ros.parameter_descriptions import ParameterValue
from ament_index_python.packages import get_package_share_directory

import os


def generate_launch_description():
    # 场景配置与串口节点共用（scenarios 子目录放场景文件）
    default_config = os.path.join(
        get_package_share_directory('rm27_referee_node'), 'config')

    return LaunchDescription([
        DeclareLaunchArgument(
            'config_dir', default_value=default_config,
            description='配置目录；留空时节点自行用 rm27_referee_node 的 share/config'),
        DeclareLaunchArgument(
            'scenario', default_value='radar_full_match',
            description='场景名（不含 .yaml）或场景文件绝对路径'),
        DeclareLaunchArgument(
            'scenario_dir', default_value='',
            description='场景目录；留空默认为 <config_dir>/scenarios'),
        DeclareLaunchArgument(
            'rate_scale', default_value='1.0',
            description='所有话题频率的倍率'),
        Node(
            package='rm27_referee_sim',
            executable='radar_sim_node',
            name='radar_sim_node',
            output='screen',
            parameters=[{
                'config_dir': LaunchConfiguration('config_dir'),
                'scenario': LaunchConfiguration('scenario'),
                'scenario_dir': LaunchConfiguration('scenario_dir'),
                'rate_scale': ParameterValue(
                    LaunchConfiguration('rate_scale'), value_type=float),
            }],
        ),
    ])
