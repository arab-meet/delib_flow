// Copyright 2026 Arabian Robotics
#include <gtest/gtest.h>

#include <cstring>
#include <limits>

#include "tiago_aruco_broadcast/depth_range.hpp"

using tiago_aruco_broadcast::withDepthRange;

class DepthRange : public ::testing::Test
{
protected:
  void SetUp() override
  {
    camera_.k = {500.0, 0.0, 320.0, 0.0, 500.0, 240.0, 0.0, 0.0, 1.0};
    image_.encoding = "32FC1";
    image_.width = 640;
    image_.height = 480;
    image_.step = image_.width * sizeof(float);
    image_.data.resize(image_.step * image_.height);
    fill(0, 0, 640, 480, 2.0f);
  }

  void fill(int left, int top, int right, int bottom, float depth)
  {
    for (int v = top; v < bottom; ++v) {
      for (int u = left; u < right; ++u) {
        std::memcpy(&image_.data[v * image_.step + u * sizeof(float)], &depth, sizeof(float));
      }
    }
  }

  geometry_msgs::msg::Point marker(double x, double y, double z)
  {
    geometry_msgs::msg::Point point;
    point.x = x;
    point.y = y;
    point.z = z;
    return point;
  }

  sensor_msgs::msg::CameraInfo camera_;
  sensor_msgs::msg::Image image_;
};

TEST_F(DepthRange, KeepsTheDirectionAndCorrectsTheDistance)
{
  // Seen at pixel (420, 190), judged 2 % too far
  fill(410, 180, 430, 200, 0.65f);
  const auto point = withDepthRange(marker(0.2 * 0.663, -0.1 * 0.663, 0.663), camera_, image_);
  ASSERT_TRUE(point);
  EXPECT_NEAR(point->x, 0.2 * 0.65, 1e-6);
  EXPECT_NEAR(point->y, -0.1 * 0.65, 1e-6);
  EXPECT_NEAR(point->z, 0.65, 1e-6);
}

TEST_F(DepthRange, IgnoresAFewBadPixels)
{
  fill(310, 230, 330, 250, 0.65f);
  fill(318, 238, 320, 240, std::numeric_limits<float>::infinity());
  fill(321, 241, 322, 242, 9.0f);
  const auto point = withDepthRange(marker(0.0, 0.0, 0.66), camera_, image_);
  ASSERT_TRUE(point);
  EXPECT_NEAR(point->z, 0.65, 1e-6);
}

TEST_F(DepthRange, GivesNothingWithoutUsableDepth)
{
  EXPECT_FALSE(withDepthRange(marker(2.0, 0.0, 0.66), camera_, image_));     // outside the image
  EXPECT_FALSE(withDepthRange(marker(0.0, 0.0, 0.0), camera_, image_));
  fill(310, 230, 330, 250, std::numeric_limits<float>::quiet_NaN());
  EXPECT_FALSE(withDepthRange(marker(0.0, 0.0, 0.66), camera_, image_));
  image_.encoding = "16UC1";
  EXPECT_FALSE(withDepthRange(marker(0.0, 0.0, 0.66), camera_, image_));
}
