// Copyright 2026 Arabian Robotics
// Runs trees/pick_object_example.xml with stand-ins for the robot, to test its order and retries.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "behaviortree_cpp/bt_factory.h"

namespace
{
constexpr double kHeld = 0.060;    // finger gaps measured in simulation with the 5 cm box
constexpr double kEmpty = 0.040;
constexpr int kAttempts = 10;

class PickObjectTree : public ::testing::Test
{
protected:
  void SetUp() override
  {
    using BT::InputPort;
    using BT::OutputPort;
    stub("GetTrajectoryFromYAML",
      {InputPort<std::string>("package_name"), InputPort<std::string>("config_file")});
    stub("NavigateToPose", {InputPort<std::string>("goal")});
    stub("SetTargetUsingTransform",
      {InputPort<double>("offset_z"), OutputPort<std::string>("target_pose")});
    stub("AddTableToPlanningScene",
      {InputPort<std::string>("object_pose"), InputPort<double>("object_height"),
        InputPort<double>("size_x"), InputPort<double>("size_y"), InputPort<double>("offset_x"),
        InputPort<double>("margin")});
    stub("Wait", {InputPort<double>("wait_duration")});
    stub("ComputeTopDownGrasp",
      {InputPort<std::string>("object_pose"), InputPort<double>("grasp_offset"),
        InputPort<double>("pregrasp_offset"), OutputPort<std::string>("pregrasp"),
        OutputPort<std::string>("grasp")});
    stub("ComputePlanToTargetIK",
      {InputPort<std::string>("target_ik"), OutputPort<std::string>("trajectory")});
    stub("FollowJointTrajectory",
      {InputPort<std::string>("action_name"), InputPort<std::string>("trajectory")});

    // Applies the limits written in the tree to the next finger gap; the last gap repeats
    factory_.registerSimpleAction(
      "CheckGraspFromFingers",
      [this](BT::TreeNode & node) {
        steps_.push_back("check");
        const double gap = gaps_[std::min(checks_++, gaps_.size() - 1)];
        const bool held = gap >= node.getInput<double>("min_gap").value() &&
        gap <= node.getInput<double>("max_gap").value();
        return held ? BT::NodeStatus::SUCCESS : BT::NodeStatus::FAILURE;
      },
      {InputPort<double>("min_gap"), InputPort<double>("max_gap")});
  }

  // Record the step, and fail it as many times as failures_ says for its name in the tree
  void stub(const std::string & id, const BT::PortsList & ports)
  {
    factory_.registerSimpleAction(
      id,
      [this, id](BT::TreeNode & node) {
        std::string step = id;
        const auto & inputs = std::as_const(node).config().input_ports;
        if (id == "FollowJointTrajectory") {
          step = inputs.at("trajectory");    // for example {traj.torso_up}
        }
        steps_.push_back(step);
        auto left = failures_.find(node.name());
        if (left != failures_.end() && left->second > 0) {
          --left->second;
          return BT::NodeStatus::FAILURE;
        }
        return BT::NodeStatus::SUCCESS;
      }, ports);
  }

  BT::NodeStatus run()
  {
    factory_.registerBehaviorTreeFromFile(PICK_OBJECT_TREE);
    auto tree = factory_.createTree("MainTree");
    return tree.tickWhileRunning(std::chrono::milliseconds(1));
  }

  int count(const std::string & step) const
  {
    return static_cast<int>(std::count(steps_.begin(), steps_.end(), step));
  }

  // Steps from the nth opening of the gripper to the next one
  std::vector<std::string> attempt(int n) const
  {
    std::vector<std::string> result;
    int opened = 0;
    for (const auto & step : steps_) {
      opened += step == "{traj.grip_open}";
      if (opened == n) {
        result.push_back(step);
      }
    }
    return result;
  }

  BT::BehaviorTreeFactory factory_;
  std::vector<std::string> steps_;
  std::map<std::string, int> failures_;
  std::vector<double> gaps_{kHeld};
  size_t checks_{0};
};

const std::vector<std::string> kReset{"{traj.arm_ready_to_grab}", "{traj.torso_ready_to_grab}"};
const std::vector<std::string> kLiftMoveCheck{
  "{traj.grip_close}", "{traj.torso_up}", "{traj.arm_ready_to_grab}", "check"};
}  // namespace

TEST_F(PickObjectTree, MovesTheArmAfterTheLiftAndChecksLast)
{
  EXPECT_EQ(run(), BT::NodeStatus::SUCCESS);
  ASSERT_GE(steps_.size(), kLiftMoveCheck.size());
  EXPECT_EQ(
    std::vector<std::string>(steps_.end() - kLiftMoveCheck.size(), steps_.end()), kLiftMoveCheck);
  EXPECT_EQ(count("{traj.torso_ready_to_grab}"), 0);
}

TEST_F(PickObjectTree, PicksAgainWhenTheBoxIsLost)
{
  gaps_ = {kEmpty, kHeld};
  EXPECT_EQ(run(), BT::NodeStatus::SUCCESS);
  EXPECT_EQ(count("{traj.grip_open}"), 2);
  EXPECT_EQ(count("NavigateToPose"), 1);
  // The first attempt puts the arm and torso back, and the second is a complete pick
  auto expected = attempt(1);
  ASSERT_GE(expected.size(), kReset.size());
  EXPECT_EQ(std::vector<std::string>(expected.end() - kReset.size(), expected.end()), kReset);
  expected.resize(expected.size() - kReset.size());
  EXPECT_EQ(attempt(2), expected);
}

TEST_F(PickObjectTree, NeverSucceedsWithoutTheBox)
{
  gaps_ = {kEmpty};
  EXPECT_EQ(run(), BT::NodeStatus::FAILURE);
  EXPECT_EQ(count("{traj.grip_open}"), kAttempts);
  EXPECT_EQ(count("check"), kAttempts);
}

TEST_F(PickObjectTree, StartsAgainWhenTheArmMoveFails)
{
  failures_["Move arm after lift"] = 1;
  EXPECT_EQ(run(), BT::NodeStatus::SUCCESS);
  EXPECT_EQ(count("{traj.grip_open}"), 2);
  EXPECT_EQ(count("{traj.torso_ready_to_grab}"), 1);
  EXPECT_EQ(count("check"), 1);
}

TEST_F(PickObjectTree, DoesNotLiftWhenTheMarkerIsNotSeen)
{
  failures_["GetArUcoTarget"] = 3;
  EXPECT_EQ(run(), BT::NodeStatus::SUCCESS);
  EXPECT_EQ(count("{traj.grip_open}"), 4);
  EXPECT_EQ(count("{traj.torso_up}"), 1);
}

TEST_F(PickObjectTree, ClearsTheArmBeforeOpeningTheGripperAgain)
{
  // A stalled approach can leave a finger pressed against the table
  failures_["Move to pre-grasp pose"] = 1;
  EXPECT_EQ(run(), BT::NodeStatus::SUCCESS);
  const auto first = attempt(1);
  ASSERT_GE(first.size(), kReset.size());
  EXPECT_EQ(std::vector<std::string>(first.end() - kReset.size(), first.end()), kReset);
  EXPECT_EQ(count("{traj.torso_up}"), 1);
}

TEST_F(PickObjectTree, PutsTheTorsoBackEvenIfTheArmCannotClear)
{
  gaps_ = {kEmpty, kHeld};
  failures_["Clear arm"] = 1;
  EXPECT_EQ(run(), BT::NodeStatus::SUCCESS);
  EXPECT_EQ(count("{traj.torso_ready_to_grab}"), 1);
}

TEST_F(PickObjectTree, TellsThePlannerAboutTheTableBeforePlanning)
{
  EXPECT_EQ(run(), BT::NodeStatus::SUCCESS);
  const auto steps = attempt(1);
  const auto at = [&steps](const std::string & s) {
      return std::find(steps.begin(), steps.end(), s) - steps.begin();
    };
  EXPECT_LT(at("Wait"), at("SetTargetUsingTransform"));
  EXPECT_LT(at("SetTargetUsingTransform"), at("AddTableToPlanningScene"));
  EXPECT_LT(at("AddTableToPlanningScene"), at("ComputePlanToTargetIK"));
}

TEST_F(PickObjectTree, PlansAgainBeforeGivingUpTheAttempt)
{
  failures_["Plan to pre-grasp pose"] = 2;
  EXPECT_EQ(run(), BT::NodeStatus::SUCCESS);
  EXPECT_EQ(count("{traj.grip_open}"), 1);
}
