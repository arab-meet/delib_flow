// Copyright 2026 Arabian Robotics
#ifndef TIAGO_ARUCO_BROADCAST__DEPTH_RANGE_HPP_
#define TIAGO_ARUCO_BROADCAST__DEPTH_RANGE_HPP_

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <vector>

#include "geometry_msgs/msg/point.hpp"
#include "sensor_msgs/msg/camera_info.hpp"
#include "sensor_msgs/msg/image.hpp"

namespace tiago_aruco_broadcast
{

/// Median depth (m) of the 5x5 pixels around (u, v), or nothing if most of them have no depth.
inline std::optional<double> depthAt(const sensor_msgs::msg::Image & image, double u, double v)
{
  if (image.encoding != "32FC1" || image.is_bigendian) {
    return std::nullopt;
  }
  constexpr int kHalf = 2;
  std::vector<float> depths;
  for (int row = std::lround(v) - kHalf; row <= std::lround(v) + kHalf; ++row) {
    for (int col = std::lround(u) - kHalf; col <= std::lround(u) + kHalf; ++col) {
      if (row < 0 || col < 0 || row >= static_cast<int>(image.height) ||
        col >= static_cast<int>(image.width))
      {
        continue;
      }
      const size_t at = row * image.step + col * sizeof(float);
      if (at + sizeof(float) > image.data.size()) {
        continue;
      }
      float depth;
      std::memcpy(&depth, &image.data[at], sizeof(float));
      if (std::isfinite(depth) && depth > 0.0f) {
        depths.push_back(depth);
      }
    }
  }
  if (depths.size() < 13) {
    return std::nullopt;
  }
  std::nth_element(depths.begin(), depths.begin() + depths.size() / 2, depths.end());
  return depths[depths.size() / 2];
}

/**
 * @brief Keeps the direction of a marker and takes its distance from the depth image.
 *
 * A small marker covers few pixels, so its own distance is off by a centimetre or more, while its
 * direction is good to a fraction of a millimetre. Returns nothing if there is no usable depth.
 */
inline std::optional<geometry_msgs::msg::Point> withDepthRange(
  const geometry_msgs::msg::Point & marker, const sensor_msgs::msg::CameraInfo & camera,
  const sensor_msgs::msg::Image & depth_image)
{
  if (marker.z <= 0.0) {
    return std::nullopt;
  }
  const double x = marker.x / marker.z;
  const double y = marker.y / marker.z;
  const auto depth = depthAt(
    depth_image, camera.k[0] * x + camera.k[2], camera.k[4] * y + camera.k[5]);
  if (!depth) {
    return std::nullopt;
  }
  geometry_msgs::msg::Point result;
  result.x = x * *depth;
  result.y = y * *depth;
  result.z = *depth;
  return result;
}

}  // namespace tiago_aruco_broadcast

#endif  // TIAGO_ARUCO_BROADCAST__DEPTH_RANGE_HPP_
