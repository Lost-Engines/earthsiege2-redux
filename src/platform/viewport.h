#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace earthsiege2 {

/// One transform for presentation, mouse input and cursor warps, including HiDPI.
struct viewport {
  int x{0};
  int y{0};
  int width{1};
  int height{1};

  int canvas_width{640};
  int canvas_height{480};

  static auto fit(int const width, int const height, int const cw = 640, int const ch = 480, bool integer = true)->viewport {
    double const available{std::min(width / static_cast<double>(cw), height / static_cast<double>(ch))};
    double const scale{integer && available >= 1 ? std::floor(available) : available};
    int const w{std::max(1, int(integer ? cw * scale : std::round(cw * scale)))};
    int const h{std::max(1, int(integer ? ch * scale : std::round(ch * scale)))};
    return {(width - w) / 2, (height - h) / 2, w, h, cw, ch};
  }

  // Input is always in original cockpit coordinates. A fixed render target
  // may itself be letterboxed inside the physical framebuffer.
  auto controls() const->viewport {
    auto inner = fit(width, height, 640, 480, false);
    inner.x += x;
    inner.y += y;
    return inner;
  }

  auto logical(double const px, double const py, int const window_width, int const window_height,
               int const buffer_width, int const buffer_height) const->std::array<int, 2> {
    if(window_width <= 0 || window_height <= 0) return {-1, -1};
    return {static_cast<int>(std::floor((px * buffer_width / window_width - x) * canvas_width / width)),
            static_cast<int>(std::floor((py * buffer_height / window_height - y) * canvas_height / height))};
  }

  // Map through both the presentation rectangle and a cockpit panel
  // inside the render target. Keep subpixel precision until the final step.
  auto panel_position(viewport const &panel, double px, double py, int window_width, int window_height,
                      int buffer_width, int buffer_height) const->std::array<int, 2> {
    if(window_width <= 0 || window_height <= 0) return {-1, -1};
    double const u = (px * buffer_width / window_width - x) * canvas_width / width;
    double const v = (py * buffer_height / window_height - y) * canvas_height / height;
    return {int(std::floor((u - panel.x) * panel.canvas_width / panel.width)),
            int(std::floor((v - panel.y) * panel.canvas_height / panel.height))};
  }

  auto relative(double const dx, double const dy, int const window_width, int const window_height,
                int const buffer_width, int const buffer_height) const->std::array<double, 2> {
    if(window_width <= 0 || window_height <= 0) return {};
    return {dx * buffer_width / window_width * canvas_width / width,
            dy * buffer_height / window_height * canvas_height / height};
  }

  auto cursor(int const px, int const py, int const window_width, int const window_height,
              int const buffer_width, int const buffer_height) const->std::array<double, 2> {
    return {(x + (px + 0.5) * width / canvas_width) * window_width / std::max(1.0, static_cast<double>(buffer_width)),
            (y + (py + 0.5) * height / canvas_height) * window_height / std::max(1.0, static_cast<double>(buffer_height))};
  }
};

} // namespace earthsiege2
