// Copyright 2026 Arabian Robotics
#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <thread>

#include "behaviortree_cpp/bt_factory.h"
#include "moveit_msgs/srv/apply_planning_scene.hpp"
#include "rclcpp/rclcpp.hpp"

#include "tiago_behavior_tree/add_table_to_planning_scene.hpp"

using moveit_msgs::srv::ApplyPlanningScene;

class AddTableToPlanningSceneTest : public ::testing::Test
{
protected:
  static void SetUpTestSuite() {rclcpp::init(0, nullptr);}
  static void TearDownTestSuite() {rclcpp::shutdown();}

  void SetUp() override
  {
    node_ = std::make_shared<rclcpp::Node>("test_add_table");
    factory_.registerNodeType<tiago_behavior_tree::AddTableToPlanningScene>(
      "AddTableToPlanningScene");
    auto blackboard = BT::Blackboard::create();
    blackboard->set("node", node_);
    geometry_msgs::msg::PoseStamped top;
    top.header.frame_id = "base_link";
    top.pose.position.x = 0.75;
    top.pose.position.y = 0.1;
    top.pose.position.z = 0.5665;
    blackboard->set("object", top);
    tree_ = factory_.createTreeFromText(
      R"(<root BTCPP_format="4"><BehaviorTree ID="MainTree">
           <AddTableToPlanningScene object_pose="{object}" object_height="0.05" size_x="0.8"
             size_y="1.5" offset_x="0.25" margin="0.01" timeout="0.5"/>
         </BehaviorTree></root>)",
      blackboard);
  }

  void serve(bool success)
  {
    service_ = node_->create_service<ApplyPlanningScene>(
      "apply_planning_scene",
      [this, success](
        const ApplyPlanningScene::Request::SharedPtr request,
        ApplyPlanningScene::Response::SharedPtr response) {
        scene_ = request->scene;
        response->success = success;
      });
  }

  BT::NodeStatus run()
  {
    auto status = tree_.tickOnce();
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (status == BT::NodeStatus::RUNNING && std::chrono::steady_clock::now() < end) {
      rclcpp::spin_some(node_);
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      status = tree_.tickOnce();
    }
    return status;
  }

  rclcpp::Node::SharedPtr node_;
  rclcpp::Service<ApplyPlanningScene>::SharedPtr service_;
  moveit_msgs::msg::PlanningScene scene_;
  BT::BehaviorTreeFactory factory_;
  BT::Tree tree_;
};

TEST_F(AddTableToPlanningSceneTest, PutsTheTableTopUnderTheObject)
{
  serve(true);
  ASSERT_EQ(run(), BT::NodeStatus::SUCCESS);
  EXPECT_TRUE(scene_.is_diff);
  ASSERT_EQ(scene_.world.collision_objects.size(), 1u);
  const auto & table = scene_.world.collision_objects[0];
  EXPECT_EQ(table.id, "table");
  EXPECT_EQ(table.header.frame_id, "base_link");
  EXPECT_EQ(table.operation, moveit_msgs::msg::CollisionObject::ADD);
  ASSERT_EQ(table.primitives.size(), 1u);
  ASSERT_EQ(table.primitive_poses.size(), 1u);
  const auto & size = table.primitives[0].dimensions;
  EXPECT_DOUBLE_EQ(size[0], 0.8);
  EXPECT_DOUBLE_EQ(size[1], 1.5);
  const auto & centre = table.primitive_poses[0];
  EXPECT_NEAR(centre.position.x, 1.0, 1e-9);
  EXPECT_NEAR(centre.position.y, 0.1, 1e-9);
  // Top of the slab: bottom of the object plus the margin
  EXPECT_NEAR(centre.position.z + size[2] / 2, 0.5665 - 0.05 + 0.01, 1e-9);
  EXPECT_DOUBLE_EQ(centre.orientation.w, 1.0);
}

TEST_F(AddTableToPlanningSceneTest, FailsWhenMoveItRefuses)
{
  serve(false);
  EXPECT_EQ(run(), BT::NodeStatus::FAILURE);
}

TEST_F(AddTableToPlanningSceneTest, FailsWithoutMoveIt)
{
  EXPECT_EQ(run(), BT::NodeStatus::FAILURE);
}
