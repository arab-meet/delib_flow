// Copyright 2026 Arabian Robotics
#include "tiago_behavior_tree/add_table_to_planning_scene.hpp"
#include "behaviortree_cpp/bt_factory.h"

BT_REGISTER_NODES(factory)
{
  factory.registerNodeType<tiago_behavior_tree::AddTableToPlanningScene>("AddTableToPlanningScene");
}
