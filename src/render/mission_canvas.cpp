#include "mission_canvas.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include "platform/viewport.h"

namespace earthsiege2 {

void overlay_panel(framebuffer &image, framebuffer const &layer) {
  auto ink = layer.coverage();
  if(ink.empty()) return;
  auto panel = viewport::fit(image.width(), image.height(), layer.width(), layer.height(), false);
  auto src = layer.pixels();
  auto dst = image.pixels();
  for(int y = 0; y < panel.height; ++y) {
    int row = y * layer.height() / panel.height * layer.width();
    int offset = (panel.y + y) * image.width() + panel.x;
    for(int x = 0; x < panel.width; ++x) {
      int i = row + x * layer.width() / panel.width;
      if(ink[i]) dst[offset + x] = src[i];
    }
  }
}

void slide_cockpit(framebuffer &image, framebuffer const &from, framebuffer const &to,
                   int dx, int dy, int moved) {
  int w = image.width(), h = image.height();
  int travel = std::abs(dx ? dx : dy);
  if(!travel || from.width() != w || from.height() != h || to.width() != w || to.height() != h)
    throw std::invalid_argument{"invalid cockpit slide"};
  // Move by the distance between the authored panel origins. Sweep the
  // join across the entire output so the peripheral glass changes too.
  auto panel = viewport::fit(w, h, 640, 480, false);
  int extent = dx ? w : h;
  int span = dx ? panel.width * travel / 640 : panel.height * travel / 480;
  span = std::min(span, extent);
  int progress = std::clamp(moved, 0, travel);
  bool reverse = dx < 0 || dy < 0;
  if(reverse) progress = travel - progress;
  int split = extent - extent * progress / travel;
  int shift = span * progress / travel;
  int stride = dx ? 1 : w;
  auto left = (reverse ? to : from).pixels().subspan(shift * stride);
  auto right = (reverse ? from : to).pixels().subspan((split + shift - span) * stride);
  auto target = image.pixels();
  if(dy) {
    std::copy_n(left.begin(), split * w, target.begin());
    std::copy_n(right.begin(), (h - split) * w, target.begin() + split * w);
  } else {
    for(int y = 0; y < h; ++y) {
      std::copy_n(left.begin() + y * w, split, target.begin() + y * w);
      std::copy_n(right.begin() + y * w, w - split, target.begin() + y * w + split);
    }
  }
}

void mission_canvas::reset(render_size size) {
  rendered = false;
  if(image.width() != size.width || image.height() != size.height)
    image = framebuffer(size.width, size.height);
}

auto mission_canvas::begin(scene_view view, render_size size, display_settings const &settings,
                           int cockpit_view, int window_y)->scene_view {
  auto [w, h] = size;
  reset(size);
  image.clear();
  mode = cockpit_view;
  scroll = window_y;
  rendered = true;
  auto panel = viewport::fit(w, h, 640, 480, false);
  if(columns.size() != size_t(w) || rows.size() != size_t(h)) {
    columns.resize(w);
    rows.resize(h);
    for(int x = 0; x < w; ++x) columns[x] = int(std::floor(double(x - panel.x) * 640 / panel.width));
    for(int y = 0; y < h; ++y) rows[y] = int(std::floor(double(y - panel.y) * 480 / panel.height));
  }
  auto &lens = view.projection;
  double const scale = std::min(w / 640., h / 480.);
  lens.focal_pixels = std::max(1, int(std::lround((1 << lens.perspective_shift) * scale)));
  lens.centre = {panel.x + int(std::lround(lens.centre[0] * scale)),
                 panel.y + int(std::lround((lens.centre[1] - scroll) * scale))};
  view.bounds = image.clip();
  view.lod_multiplier = settings.lod;
  view.cutoff_multiplier = settings.cutoff;
  view.regions = nullptr;
  return view;
}

void mission_canvas::backdrop(framebuffer &native, cockpit_renderer const &cockpit) const {
  auto area = viewport::fit(image.width(), image.height(), 640, 480, false);
  auto pixels = native.pixels();
  auto world = image.pixels();
  int const width = image.width(), height = image.height();
  for(int y = 0; y < 480; ++y) {
    int sy = area.y + (y - scroll) * area.height / 480;
    if(sy < 0 || sy >= height) continue;
    for(int x = 0; x < 640; ++x) {
      int i = 640 * y + x;
      if(mode == 4 || cockpit.regions(mode).all[i]) {
        pixels[i] = world[sy * width + area.x + x * area.width / 640];
      }
    }
  }
  native.begin_overlay();
}

void mission_canvas::composite(framebuffer const &native, cockpit_renderer const &cockpit) {
  auto area = viewport::fit(image.width(), image.height(), 640, 480, false);
  auto pixels = image.pixels();
  auto ink = native.coverage();
  auto panel = native.pixels();
  int const width = image.width(), height = image.height();
  // A heads-down panel can have no visible world at all.
  if(!rendered || ink.empty()) {
    // Carry the outer trim of the heads-down console to the window edges.
    for(int y = 0; y < height; ++y) {
      auto row = pixels.subspan(size_t(y) * width, width);
      int offset = std::clamp((y - area.y) * 480 / area.height, 0, 479) * 640;
      std::fill_n(row.begin(), area.x, panel[offset]);
      for(int x = 0; x < area.width; ++x)
        row[area.x + x] = panel[offset + x * 640 / area.width];
      std::fill(row.begin() + area.x + area.width, row.end(), panel[offset + 639]);
    }
    return;
  }
  int const origin = mode < 4 ? 2 * cockpit.layout().views[mode].origin[0] : 0;
  for(int y = 0; y < height; ++y) {
    auto row = pixels.subspan(size_t(y) * width, width);
    int py = rows[y], sy = py + scroll;
    if(py < 0 || py >= 480) {
      if(mode == 4) {
        if(py >= 480) std::ranges::fill(row, panel[479 * 640]);
      } else if(mode != 0 || py < 0) {
        // Extend the top canopy frame, leaving glass open to the sky.
        for(int x = 0; x < width; ++x) {
          int i = (py < 0 ? 0 : 479 * 640) + std::clamp(columns[x], 0, 639);
          if(!cockpit.regions(mode).all[i]) row[x] = panel[i];
        }
      } else {
        // HB1 begins six rows above the bottom of HB0.
        int line = std::clamp(py - 2 * cockpit.layout().views[1].origin[1], 0, 479);
        for(int x = 0; x < width; ++x) {
          int i = line * 640 + std::clamp(columns[x], 0, 639);
          if(!cockpit.regions(1).all[i]) row[x] = cockpit.canopy(1).pixels[i];
        }
      }
      continue;
    }
    for(int x = 0; x < width; ++x) {
      int px = columns[x];
      if(px >= 0 && px < 640) {
        int i = py * 640 + px;
        if(sy < 0 || sy >= 480 || ink[sy * 640 + px] ||
           (mode != 4 && !cockpit.regions(mode).all[sy * 640 + px]))
          row[x] = panel[i];
      } else if(mode == 4) {
        if(py >= 390) row[x] = panel[py * 640];
      } else {
        // The VUE origins place the left and right HB2 panoramas exactly
        // one panel either side of HB0. HD3 supplies the mirrored glass mask.
        int sx = std::clamp(px + origin, -640, 1279);
        int side = sx < 0 ? 3 : sx >= 640 ? 2 : 0;
        sx -= 2 * cockpit.layout().views[side].origin[0];
        int line = std::clamp(sy, 0, 479);
        if(mode == 1 || !cockpit.regions(side).all[line * 640 + sx]) {
          auto const &art = cockpit.canopy(mode == 1 ? 1 : side);
          row[x] = art.pixels[line * 640 + (mode == 1 ? std::clamp(px, 0, 639) : side == 3 ? 639 - sx : sx)];
        }
      }
    }
  }
}

} // namespace earthsiege2
