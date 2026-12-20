#pragma once
#include "window.h"
namespace earthsiege2 {
// A desktop switch can deliver the modifier press before the window loses
// focus. The tape keeps running while the desktop handles the shortcut.
inline auto cancels_demo(window_event const &event)->bool {
  if(event.type == event_type::close) return true;
  if(event.type != event_type::key_down || event.repeat || event.key == GLFW_KEY_UNKNOWN) return false;
  if(event.key >= GLFW_KEY_LEFT_SHIFT && event.key <= GLFW_KEY_RIGHT_SUPER) return false;
  return !(event.modifiers & (GLFW_MOD_ALT | GLFW_MOD_SUPER | GLFW_MOD_CONTROL | GLFW_MOD_SHIFT));
}
} // namespace earthsiege2
