#pragma once
#include "platform/window.h"
#include "simulation/mission_scene.h"

namespace earthsiege2 {

auto preview_mission(window &display, resource_store const &resources, mission_script const &script,
                     std::span<squad_member const> squad, unsigned int frames = 0,
                     std::filesystem::path const &screenshot = {})->bool;      // false: window closed

} // namespace earthsiege2
