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
                   int dx, int dy, int moved, int travel_pixels) {
  int w = image.width(), h = image.height();
  int travel = std::abs(dx ? dx : dy);
  if(!travel || from.width() != w || from.height() != h || to.width() != w || to.height() != h)
    throw std::invalid_argument{"invalid cockpit slide"};
  // Move by the distance between the authored panel origins. Sweep the
  // join across the entire output so the peripheral glass changes too.
  auto panel = viewport::fit(w, h, 640, 480, false);
  int extent = dx ? w : h;
  int span = dx ? panel.width * travel / 640 : panel.height * travel / 480;
  span = std::min(travel_pixels < 0 ? span : travel_pixels, extent);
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
                           int cockpit_view, int window_y, int sight_y)->scene_view {
  auto [w, h] = size;
  reset(size);
  image.clear();
  mode = cockpit_view;
  scroll = window_y;
  rendered = true;
  auto const base = viewport::fit(w, h, 640, 480, false);
  auto panel = base;
  auto &lens = view.projection;
  double const scale = std::min(w / 640., h / 480.);
  lens.focal_pixels = std::max(1, int(std::lround((1 << lens.perspective_shift) * scale * settings.zoom)));
  surround = mode < 4 && settings.zoom < 1;
  if(surround) {
    // Anchor the panorama at the forward gunsight, even on the Razor,
    // whose sight is below the middle of the screen. Glances move only
    // far enough to bring the selected page into view.
    panel.width = std::max(1, int(std::lround(640 * scale * settings.zoom)));
    panel.height = std::max(1, int(std::lround(480 * scale * settings.zoom)));
    panel.x = (w - panel.width) / 2;
    int const anchor = int(std::lround(sight_y * scale));
    panel.y += std::clamp(anchor - int(std::lround(sight_y * panel.height / 480.)), 0, base.height - panel.height);
    if(mode == 2) panel.x += std::min(w - panel.width - panel.x, panel.width);
    if(mode == 3) panel.x -= std::min(panel.x, panel.width);
    if(mode == 1) {
      int down = int(std::lround(view.canvas_origin[1] * 2 * panel.height / 480.));
      panel.y += std::min(h - panel.height - panel.y, down);
    }
    lens.centre = {panel.x + int(std::lround(lens.centre[0] * panel.width / 640.)),
                   panel.y + int(std::lround((lens.centre[1] - scroll) * panel.height / 480.))};
  } else {
    lens.centre = {panel.x + int(std::lround(lens.centre[0] * scale)),
                   panel.y + int(std::lround((lens.centre[1] - scroll) * scale))};
    // Keep looking through the same side window or the Razor's lower
    // glass when a narrow lens magnifies the view.
    if(settings.zoom > 1 && mode < 4) {
      for(int axis = 0; axis < 2; ++axis)
        lens.centre[axis] -= int(std::lround(2 * view.canvas_origin[axis] * scale * (settings.zoom - 1)));
    }
  }
  if(columns.size() != size_t(w) || area.x != panel.x || area.width != panel.width) {
    columns.resize(w);
    for(int x = 0; x < w; ++x) columns[x] = int(std::floor(double(x - panel.x) * 640 / panel.width));
  }
  if(rows.size() != size_t(h) || area.y != panel.y || area.height != panel.height) {
    rows.resize(h);
    for(int y = 0; y < h; ++y) rows[y] = int(std::floor(double(y - panel.y) * 480 / panel.height));
  }
  area = panel;
  view.bounds = image.clip();
  view.lod_multiplier = settings.lod;
  view.cutoff_multiplier = settings.cutoff;
  view.fog_multiplier = settings.fog;
  view.regions = nullptr;
  return view;
}

void mission_canvas::backdrop(framebuffer &native, cockpit_renderer const &cockpit) const {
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

void mission_canvas::composite(framebuffer const &native, cockpit_renderer const &cockpit,
                               framebuffer const *forward, framebuffer const *lower) {
  if(pulled_back()) {
    composite_surround(native, cockpit, forward, lower);
    return;
  }
  if(!rendered) area = viewport::fit(image.width(), image.height(), 640, 480, false);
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

// HB0, HB1 and the two orientations of HB2 form a single cross-shaped
// panorama. The native view already includes shake, the adjacent pages do not.
void mission_canvas::composite_surround(framebuffer const &native, cockpit_renderer const &cockpit,
                                        framebuffer const *forward, framebuffer const *lower) {
  auto const &views = cockpit.layout().views;
  int const ox = 2 * views[mode].origin[0], oy = 2 * views[mode].origin[1];
  int const sight = 2 * views[0].centre[1];
  auto const ink = native.coverage();
  auto const panel = native.pixels();
  auto pixels = image.pixels();
  int const width = image.width();
  for(int y = 0; y < image.height(); ++y) {
    auto row = pixels.subspan(size_t(y) * width, width);
    int const py = rows[y], sy = py + scroll;
    int const line = sy + oy;
    double const roof_scale = line < 0 ? double(sight) / (sight - line) : 1;
    for(int x = 0; x < width; ++x) {
      int const px = columns[x];
      if(px >= 0 && px < 640 && py >= 0 && py < 480 && sy >= 0 && sy < 480) {
        int i = sy * 640 + px;
        if(ink.empty() || ink[i] || !cockpit.regions(mode).all[i]) row[x] = panel[py * 640 + px];
        continue;
      }

      int sx = std::clamp(px + ox, -640, 1279);
      if(line < 0) {
        // Trace each ray back to the top of the canopy to continue its struts.
        sx = 320 + int(std::floor((sx - 320) * roof_scale));
      }
      int const page = line >= 480 ? 1 : sx < 0 ? 3 : sx >= 640 ? 2 : 0;
      sx = std::clamp(sx - 2 * views[page].origin[0], 0, 639);
      int const local_y = line - 2 * views[page].origin[1];
      int const offset = std::clamp(local_y, 0, 479) * 640;
      int const i = offset + sx;
      auto const *adjacent = page == 0 ? forward : page == 1 ? lower : nullptr;
      if(page != mode && adjacent && local_y >= 0 && local_y < 480 && px + ox >= 0 && px + ox < 640 &&
         (!cockpit.regions(page).all[i] || (!adjacent->coverage().empty() && adjacent->coverage()[i]))) {
        row[x] = adjacent->pixels()[i];
      } else if(!cockpit.regions(page).all[i] || local_y >= 480) {
        row[x] = cockpit.canopy(page).pixels[offset + (page == 3 ? 639 - sx : sx)];
      }
    }
  }
}

} // namespace earthsiege2
