from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node
from ament_index_python.packages import get_package_share_directory

import os


def generate_launch_description():
    default_config = os.path.join(
        get_package_share_directory('rm27_referee_node'), 'config')

    return LaunchDescription([
        DeclareLaunchArgument(
            'config_dir', default_value=default_config,
            description='links/roles/protocol_limits/topic_map/comm_rules 所在目录'),
        DeclareLaunchArgument(
            'link', default_value='radar_serial',
            description='links.yaml 中要监听的串口链路名'),
        Node(
            package='rm27_referee_node',
            executable='rm27_comm_node',
            name='rm27_comm_node',
            output='screen',
            parameters=[{
                'config_dir': LaunchConfiguration('config_dir'),
                'link': LaunchConfiguration('link'),
            }],
        ),
    ])
