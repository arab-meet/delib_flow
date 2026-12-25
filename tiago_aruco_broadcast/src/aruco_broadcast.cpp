#include "rclcpp/rclcpp.hpp"
#include <functional>
#include <memory>
#include <chrono>
#include <string>
#include <unordered_map>
#include <cmath>

#include "tf2/LinearMath/Quaternion.h"
#include "tf2_ros/transform_broadcaster.h"
#include "geometry_msgs/msg/transform_stamped.hpp"
#include "ros2_aruco_interfaces/msg/aruco_markers.hpp"
#include "sensor_msgs/msg/camera_info.hpp"
#include "sensor_msgs/msg/image.hpp"

#include "tiago_aruco_broadcast/depth_range.hpp"

using namespace std::chrono_literals;
using std::placeholders::_1;

struct SmoothedPose
{
  double x, y, z;
  tf2::Quaternion orientation;
  bool initialized;
};

class ArucoBroadcast : public rclcpp::Node
{

   public:
   ArucoBroadcast() : Node("aruco_broadcast")
   {
      this->declare_parameter("ema_alpha", 0.3);
      this->declare_parameter("reinit_threshold", 0.5);
      this->declare_parameter("depth_topic", "/head_front_camera/depth_image");
      this->declare_parameter("camera_info_topic", "/head_front_camera/camera_info");

      alpha_ = this->get_parameter("ema_alpha").as_double();
      reinit_threshold_ = this->get_parameter("reinit_threshold").as_double();

      subscription_ = this->create_subscription<ros2_aruco_interfaces::msg::ArucoMarkers>
      ("/aruco_markers", 10,
       std::bind(&ArucoBroadcast::camera_callback, this, std::placeholders::_1));

      depth_subscription_ = this->create_subscription<sensor_msgs::msg::Image>(
        this->get_parameter("depth_topic").as_string(), rclcpp::SensorDataQoS(),
        [this](sensor_msgs::msg::Image::ConstSharedPtr image) {depth_image_ = image;});
      camera_info_subscription_ = this->create_subscription<sensor_msgs::msg::CameraInfo>(
        this->get_parameter("camera_info_topic").as_string(), rclcpp::SensorDataQoS(),
        [this](sensor_msgs::msg::CameraInfo::ConstSharedPtr info) {camera_info_ = info;});

      tf2_broadcaster_ = std::make_unique<tf2_ros::TransformBroadcaster>(*this);

      RCLCPP_INFO(get_logger(),
                  "Node started! EMA alpha=%.2f, reinit_threshold=%.3fm",
                  alpha_, reinit_threshold_);
   }

   private:
   void camera_callback( const ros2_aruco_interfaces::msg::ArucoMarkers &aruco )
   {
    if (aruco.poses.empty() || aruco.marker_ids.empty())
    {
      return;
    }

    if (aruco.poses.size() != aruco.marker_ids.size())
    {
      RCLCPP_WARN(get_logger(), "Mismatch between poses and marker_ids sizes");
      return;
    }

    for ( size_t i=0; i<aruco.poses.size(); ++i)
    {
      int marker_id = aruco.marker_ids[i];
      const auto position = locate(aruco.poses[i].position);
      double raw_x = position.x;
      double raw_y = position.y;
      double raw_z = position.z;

      tf2::Quaternion raw_quat(
        aruco.poses[i].orientation.x,
        aruco.poses[i].orientation.y,
        aruco.poses[i].orientation.z,
        aruco.poses[i].orientation.w);

      auto it = smoothed_poses_.find(marker_id);
      if (it == smoothed_poses_.end()) {
        // First detection for this marker — initialize directly
        smoothed_poses_[marker_id] = {raw_x, raw_y, raw_z, raw_quat, true};
      } else {
        SmoothedPose &s = it->second;

        double dx = raw_x - s.x;
        double dy = raw_y - s.y;
        double dz = raw_z - s.z;
        double dist = std::sqrt(dx * dx + dy * dy + dz * dz);

        if (dist > reinit_threshold_) {
          // Large jump (head moved) — reinitialize smoother with new detection
          RCLCPP_INFO_THROTTLE(get_logger(), *this->get_clock(), 1000,
            "Marker %d: reinitializing smoother (jump=%.3fm)",
            marker_id, dist);
          s.x = raw_x;
          s.y = raw_y;
          s.z = raw_z;
          s.orientation = raw_quat;
        } else {
          // Normal detection — apply EMA smoothing
          s.x = alpha_ * raw_x + (1.0 - alpha_) * s.x;
          s.y = alpha_ * raw_y + (1.0 - alpha_) * s.y;
          s.z = alpha_ * raw_z + (1.0 - alpha_) * s.z;
          s.orientation = s.orientation.slerp(raw_quat, alpha_);
        }
      }

      const SmoothedPose &s = smoothed_poses_[marker_id];

      geometry_msgs::msg::TransformStamped transform_stamped;
      transform_stamped.header.stamp = aruco.header.stamp;
      transform_stamped.header.frame_id = "head_front_camera_rgb_optical_frame";
      transform_stamped.child_frame_id = "Aruco_marker_" + std::to_string(marker_id);

      transform_stamped.transform.translation.x = s.x;
      transform_stamped.transform.translation.y = s.y;
      transform_stamped.transform.translation.z = s.z;

      transform_stamped.transform.rotation.x = s.orientation.x();
      transform_stamped.transform.rotation.y = s.orientation.y();
      transform_stamped.transform.rotation.z = s.orientation.z();
      transform_stamped.transform.rotation.w = s.orientation.w();

      tf2_broadcaster_->sendTransform(transform_stamped);
    }
   }

   // The marker's distance from the depth image, or its own distance if there is no depth
   geometry_msgs::msg::Point locate(const geometry_msgs::msg::Point & marker)
   {
    if (depth_image_ && camera_info_) {
      if (const auto point =
        tiago_aruco_broadcast::withDepthRange(marker, *camera_info_, *depth_image_))
      {
        return *point;
      }
    }
    RCLCPP_WARN_THROTTLE(get_logger(), *this->get_clock(), 5000,
      "No depth at the marker, using its own distance, which can be off by a centimetre or more");
    return marker;
   }

   double alpha_;
   double reinit_threshold_;
   std::unordered_map<int, SmoothedPose> smoothed_poses_;
   rclcpp::Subscription<ros2_aruco_interfaces::msg::ArucoMarkers>::SharedPtr subscription_;
   rclcpp::Subscription<sensor_msgs::msg::Image>::SharedPtr depth_subscription_;
   rclcpp::Subscription<sensor_msgs::msg::CameraInfo>::SharedPtr camera_info_subscription_;
   sensor_msgs::msg::Image::ConstSharedPtr depth_image_;
   sensor_msgs::msg::CameraInfo::ConstSharedPtr camera_info_;
   std::unique_ptr<tf2_ros::TransformBroadcaster> tf2_broadcaster_;
};


int main(int argc, char **argv)
{
    rclcpp::init(argc,argv);
    rclcpp::spin(std::make_shared<ArucoBroadcast>());
    rclcpp::shutdown();

    return 0;
}
