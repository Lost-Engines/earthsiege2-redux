#pragma once
#include "render/cockpit_renderer.h"
#include "render/display_settings.h"
#include "render/scene_renderer.h"

namespace earthsiege2 {

// Composite only the pixels written by the original 640x480 panel code.
void overlay_panel(framebuffer &image, framebuffer const &layer);
// The two views share some of the canopy in wide and tall windows.
void slide_cockpit(framebuffer &image, framebuffer const &from, framebuffer const &to,
                   int dx, int dy, int moved);

// The instrument code and mouse hot spots still use a 640 by 480 canvas.
// Only the 3D renderer writes directly to the requested display resolution.
class mission_canvas {
  framebuffer image;
  std::vector<int> columns, rows;
  int scroll{0};
  int mode{0};
  bool rendered{false};

public:
  auto begin(scene_view view, render_size size, display_settings const &settings,
             int cockpit_view = 4, int window_y = 0)->scene_view;
  auto surface()->framebuffer & {return image;}
  void reset(render_size size);
  // The native instruments read the glass underneath them.
  void backdrop(framebuffer &native, cockpit_renderer const &cockpit) const;
  void composite(framebuffer const &native, cockpit_renderer const &cockpit);
};

} // namespace earthsiege2
