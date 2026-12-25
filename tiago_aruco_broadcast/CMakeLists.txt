cmake_minimum_required(VERSION 3.8)
project(tiago_aruco_broadcast)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# find dependencies
find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(tf2 REQUIRED)
find_package(tf2_ros REQUIRED)
find_package(geometry_msgs REQUIRED)
find_package(ros2_aruco_interfaces REQUIRED)
find_package(sensor_msgs REQUIRED)


include_directories(include)
add_executable(aruco_broadcast src/aruco_broadcast.cpp)
ament_target_dependencies(
    aruco_broadcast
    ros2_aruco_interfaces
    geometry_msgs
    rclcpp
    sensor_msgs
    tf2
    tf2_ros
)

install(TARGETS
    aruco_broadcast
    DESTINATION lib/${PROJECT_NAME})

install(DIRECTORY config launch
  DESTINATION share/${PROJECT_NAME}/
)

if(BUILD_TESTING)
  find_package(ament_lint_auto REQUIRED)
  # the following line skips the linter which checks for copyrights
  # comment the line when a copyright and license is added to all source files
  set(ament_cmake_copyright_FOUND TRUE)
  # the following line skips cpplint (only works in a git repo)
  # comment the line when this package is in a git repo and when
  # a copyright and license is added to all source files
  set(ament_cmake_cpplint_FOUND TRUE)
  ament_lint_auto_find_test_dependencies()

  find_package(ament_cmake_gtest REQUIRED)
  ament_add_gtest(test_depth_range test/test_depth_range.cpp)
  target_compile_features(test_depth_range PRIVATE cxx_std_17)
  ament_target_dependencies(test_depth_range geometry_msgs sensor_msgs)
endif()

ament_package()
