// Copyright 2026 Arabian Robotics
#ifndef TIAGO_BEHAVIOR_TREE__ADD_TABLE_TO_PLANNING_SCENE_HPP_
#define TIAGO_BEHAVIOR_TREE__ADD_TABLE_TO_PLANNING_SCENE_HPP_

#include <chrono>
#include <memory>
#include <optional>
#include <string>

#include "behaviortree_cpp/action_node.h"
#include "geometry_msgs/msg/pose_stamped.hpp"
#include "moveit_msgs/srv/apply_planning_scene.hpp"
#include "rclcpp/rclcpp.hpp"
#include "shape_msgs/msg/solid_primitive.hpp"

namespace tiago_behavior_tree
{

/**
 * @brief Tells MoveIt about the table under an object, so planned arm paths avoid it.
 *
 * The object pose is the centre of the object's top face, where its marker is. The table is
 * a level slab in the same frame, and replaces the one from an earlier call.
 */
class AddTableToPlanningScene : public BT::StatefulActionNode
{
  using ApplyPlanningScene = moveit_msgs::srv::ApplyPlanningScene;
  using Clock = std::chrono::steady_clock;

public:
  AddTableToPlanningScene(const std::string & name, const BT::NodeConfig & conf)
  : BT::StatefulActionNode(name, conf)
  {
  }

  static BT::PortsList providedPorts()
  {
    return {
      BT::InputPort<geometry_msgs::msg::PoseStamped>("object_pose", "Top centre of the object"),
      BT::InputPort<double>("object_height", "Height of the object (m)"),
      BT::InputPort<double>("size_x", "Table size along x of the pose's frame (m)"),
      BT::InputPort<double>("size_y", "Table size along y of the pose's frame (m)"),
      BT::InputPort<double>("offset_x", 0.0, "Table centre minus object centre, along x (m)"),
      BT::InputPort<double>("margin", 0.01, "Extra height, to allow for marker error (m)"),
      BT::InputPort<double>("timeout", 2.0, "Seconds to wait for MoveIt")
    };
  }

  BT::NodeStatus onStart() override
  {
    if (!config().blackboard->get("node", node_)) {
      return BT::NodeStatus::FAILURE;
    }
    if (!client_) {
      client_ = node_->create_client<ApplyPlanningScene>("apply_planning_scene");
    }
    future_.reset();
    start_time_ = Clock::now();
    return onRunning();
  }

  BT::NodeStatus onRunning() override
  {
    if (!future_ && client_->service_is_ready()) {
      future_.emplace(client_->async_send_request(makeRequest()));
    }
    if (future_ && future_->wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
      const bool applied = future_->get()->success;
      future_.reset();
      if (!applied) {
        RCLCPP_ERROR(node_->get_logger(), "[%s] MoveIt refused the table", name().c_str());
      }
      return applied ? BT::NodeStatus::SUCCESS : BT::NodeStatus::FAILURE;
    }
    if (Clock::now() - start_time_ >
      std::chrono::duration<double>(getInput<double>("timeout").value()))
    {
      RCLCPP_ERROR(node_->get_logger(), "[%s] No answer from MoveIt", name().c_str());
      onHalted();
      return BT::NodeStatus::FAILURE;
    }
    return BT::NodeStatus::RUNNING;
  }

  void onHalted() override
  {
    if (future_) {
      client_->remove_pending_request(*future_);
      future_.reset();
    }
  }

private:
  ApplyPlanningScene::Request::SharedPtr makeRequest()
  {
    constexpr double kThickness = 0.03;
    const auto object = getInput<geometry_msgs::msg::PoseStamped>("object_pose").value();
    const double top = object.pose.position.z - getInput<double>("object_height").value() +
      getInput<double>("margin").value();

    shape_msgs::msg::SolidPrimitive slab;
    slab.type = shape_msgs::msg::SolidPrimitive::BOX;
    slab.dimensions = {
      getInput<double>("size_x").value(), getInput<double>("size_y").value(), kThickness};

    geometry_msgs::msg::Pose centre;
    centre.position.x = object.pose.position.x + getInput<double>("offset_x").value();
    centre.position.y = object.pose.position.y;
    centre.position.z = top - kThickness / 2;
    centre.orientation.w = 1.0;

    moveit_msgs::msg::CollisionObject table;
    table.header.frame_id = object.header.frame_id;
    table.id = "table";
    table.operation = moveit_msgs::msg::CollisionObject::ADD;
    table.primitives.push_back(slab);
    table.primitive_poses.push_back(centre);

    auto request = std::make_shared<ApplyPlanningScene::Request>();
    request->scene.is_diff = true;
    request->scene.robot_state.is_diff = true;
    request->scene.world.collision_objects.push_back(table);
    return request;
  }

  rclcpp::Node::SharedPtr node_;
  rclcpp::Client<ApplyPlanningScene>::SharedPtr client_;
  std::optional<rclcpp::Client<ApplyPlanningScene>::FutureAndRequestId> future_;
  Clock::time_point start_time_;
};

}  // namespace tiago_behavior_tree

#endif  // TIAGO_BEHAVIOR_TREE__ADD_TABLE_TO_PLANNING_SCENE_HPP_
