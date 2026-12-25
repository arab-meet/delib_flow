// Copyright 2026 Arabian Robotics
#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "behaviortree_cpp/bt_factory.h"
#include "rclcpp/rclcpp.hpp"
#include "sensor_msgs/msg/joint_state.hpp"

#include "tiago_behavior_tree/check_grasp_from_fingers.hpp"

using sensor_msgs::msg::JointState;

class CheckGraspFromFingersTest : public ::testing::Test
{
protected:
  static void SetUpTestSuite() {rclcpp::init(0, nullptr);}
  static void TearDownTestSuite() {rclcpp::shutdown();}

  void SetUp() override
  {
    node_ = std::make_shared<rclcpp::Node>("test_check_grasp");
    publisher_ = node_->create_publisher<JointState>("joint_states", rclcpp::SensorDataQoS());
    factory_.registerNodeType<tiago_behavior_tree::CheckGraspFromFingers>("CheckGraspFromFingers");
    auto blackboard = BT::Blackboard::create();
    blackboard->set("node", node_);
    tree_ = factory_.createTreeFromText(
      R"(<root BTCPP_format="4"><BehaviorTree ID="MainTree">
           <CheckGraspFromFingers min_gap="0.046" max_gap="0.072" timeout="0.5"/>
         </BehaviorTree></root>)",
      blackboard);
  }

  static JointState fingers(double left, double right)
  {
    JointState msg;
    msg.name = {"arm_1_joint", "gripper_right_finger_joint", "gripper_left_finger_joint"};
    msg.position = {1.0, right, left};
    return msg;
  }

  // Tick until the node finishes, publishing msg before every tick when there is one
  BT::NodeStatus run(const JointState * msg)
  {
    auto status = tree_.tickOnce();
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (status == BT::NodeStatus::RUNNING && std::chrono::steady_clock::now() < end) {
      if (msg) {
        publisher_->publish(*msg);
      }
      rclcpp::spin_some(node_);
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      status = tree_.tickOnce();
    }
    return status;
  }

  rclcpp::Node::SharedPtr node_;
  rclcpp::Publisher<JointState>::SharedPtr publisher_;
  BT::BehaviorTreeFactory factory_;
  BT::Tree tree_;
};

// The gaps are the ones measured in simulation with the 5 cm box
TEST_F(CheckGraspFromFingersTest, SucceedsWhenFingersStopOnTheBox)
{
  const auto msg = fingers(0.030, 0.030);
  EXPECT_EQ(run(&msg), BT::NodeStatus::SUCCESS);
}

TEST_F(CheckGraspFromFingersTest, FailsWhenFingersClosedOnNothing)
{
  const auto msg = fingers(0.020, 0.020);
  EXPECT_EQ(run(&msg), BT::NodeStatus::FAILURE);
}

TEST_F(CheckGraspFromFingersTest, FailsWhenGripperIsOpen)
{
  const auto msg = fingers(0.040, 0.040);
  EXPECT_EQ(run(&msg), BT::NodeStatus::FAILURE);
}

TEST_F(CheckGraspFromFingersTest, FailsWhenAFingerIsMissing)
{
  JointState msg;
  msg.name = {"gripper_left_finger_joint"};
  msg.position = {0.06};
  EXPECT_EQ(run(&msg), BT::NodeStatus::FAILURE);
}

TEST_F(CheckGraspFromFingersTest, FailsWithoutJointStates)
{
  EXPECT_EQ(run(nullptr), BT::NodeStatus::FAILURE);
}

TEST_F(CheckGraspFromFingersTest, DoesNotReuseAnEarlierReading)
{
  const auto held = fingers(0.030, 0.030);
  ASSERT_EQ(run(&held), BT::NodeStatus::SUCCESS);
  // Let anything still queued arrive before the second check starts
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  rclcpp::spin_some(node_);
  EXPECT_EQ(run(nullptr), BT::NodeStatus::FAILURE);
}
