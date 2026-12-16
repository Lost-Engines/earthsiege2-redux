#include <algorithm>
#include <array>
#include <iostream>
#include <stdexcept>
#include "render/mission_canvas.h"
#include "platform/viewport.h"

using namespace earthsiege2;
namespace {
void require(bool condition, char const *message) {
  if(!condition) throw std::runtime_error{message};
}

void view_changes() {
  framebuffer layer;
  layer.begin_overlay();
  layer.fill({0, 0, 639, 479}, 0);
  for(auto [w, h] : {render_size{1367, 769}, render_size{925, 1037}, render_size{1, 1}}) {
    framebuffer a(w, h), b(w, h), slide(w, h);
    a.clear(1);
    b.clear(2);
    for(auto [x, y] : {std::pair{640, 0}, {-640, 0}, {0, 474}, {0, -474}}) {
      int travel = std::abs(x + y);
      for(int step : {0, 1, travel / 2, travel - 1, travel, travel + 5}) {
        slide.clear(255);
        slide_cockpit(slide, a, b, x, y, step);
        auto pixels = slide.pixels();
        auto from = std::ranges::count(pixels, 1), to = std::ranges::count(pixels, 2);
        require(from + to == w * h, "gap in cockpit slide");
        if(step == 0) require(!to, "slide start");
        if(step >= travel) require(!from, "slide end");
        if(step == travel / 2 && w > 1)
          require(pixels.front() == (x + y > 0 ? 1 : 2) && pixels.back() != pixels.front(), "slide direction");
      }
    }
    overlay_panel(slide, layer);
    auto area = viewport::fit(w, h, 640, 480, false);
    require(std::ranges::count(slide.pixels(), 0) == area.width * area.height, "dialog painted outside panel");
    require(slide.pixels()[(h / 2) * w + w / 2] == 0, "black dialog ink");
    if(w > 1) require(slide.pixels().front() == 2, "lost peripheral view in modal");
  }
}

void distances() {
  terrain_region near, far;
  camera_projection projection{9, 256, 256, {960, 540}, 1152};
  vec3<int32_t> camera{128 << 14, 48 << 14, 2000};
  for(auto heading : {0, 8192, -8192}) {
    auto update = [&](terrain_region &region, double multiplier){
      region.update(256, 256, 14, 10000, camera, {0, 0, int16_t(heading)}, projection,
                    {0, 0, 1919, 1079}, 2, multiplier);
      require(region.visible && region.polygon.size() >= 3, "empty terrain frustum");
      return terrain_cell_order(region.polygon, {128, 48}, false);
    };
    auto before = update(near, 1);
    auto after = update(far, 10);
    require(near.radius == 14 && far.radius == 140, "draw distance");
    require(after.size() > before.size() * 20, "frustum wrapped beyond 64 cells");
    require(std::ranges::any_of(after, [](auto const &cell){return cell[1] > 140;}), "missing distant ground");
  }

  model_detail normal{9, 1024, 0, 1}, extended{9, 1024, 0, 10};
  std::array<int32_t, 2> levels{75, 18};
  vec3<int32_t> eye{0, 51000, 0};
  require(actor_detail_index(3, levels, 1000, eye, normal) == 2, "reference actor LOD");
  require(actor_detail_index(3, levels, 1000, eye, extended) == 0, "extended actor LOD");
  detail_part nested;
  nested.children.resize(3);
  nested.distances = {18, 75, 0};
  require(detail_draw_index(nested, 1000, eye, normal) == 0 &&
          detail_draw_index(nested, 1000, eye, extended) == 2, "nested LOD thresholds");
  bsp_part bsp;
  bsp.children.resize(2);
  bsp.nodes.push_back({{0, 4096, 0}, 0, 0x4000, 0x4001});
  auto order = bsp_draw_order(bsp, {0, 600000, 0}, {}, true);
  require(order == std::vector<uint16_t>{1, 0}, "distant BSP order wrapped");
}

void projection_and_panels(resource_store const &resources) {
  mission_canvas canvas;
  scene_view view;
  view.projection = {9, 256, 256, {320, 240}};
  auto wide = canvas.begin(view, {1920, 1080}, {});
  auto const &p = wide.projection;
  require(p.centre == vec2<int32_t>{960, 540} && p.focal_pixels == 1152, "widescreen focal length");
  require(project_point({1, 1024, 1}, p, projection_source::model) == vec2<int32_t>{961, 539},
          "small vertex displacements must survive until final projection");
  require(wide.cutoff_multiplier == 10 && wide.lod_multiplier == 10, "Redux defaults");
  auto controls = viewport::fit(1920, 1080, 640, 480, false);
  require(controls.x == 240 && controls.width == 1440, "centre the dashboard");
  for(int chassis = 0; chassis < 9; ++chassis) {
    cockpit_renderer cockpit{resources, chassis};
    for(int mode = 0; mode < 5; ++mode) {
      auto size = mode == 2 ? render_size{961, 1013} : render_size{1137, 521};
      canvas.begin(view, size, {}, mode);
      canvas.surface().clear(123);
      framebuffer native;
      if(mode < 4) cockpit.backdrop(native, mode);
      canvas.backdrop(native, cockpit);
      native.fill({313, 233, 327, 247}, 0);
      canvas.composite(native, cockpit);
      auto pixels = canvas.surface().pixels();
      require(pixels.size() == size_t(size.width * size.height), "resize during view change");
      require(pixels[(size.height / 2) * size.width + size.width / 2] == 0, "opaque black panel ink");
      if(!mode) {
        require(std::ranges::count(pixels, 123) > 5000, "glass must show the world");
        int glass = 0, hull = 0;
        for(int y = 0; y < size.height; ++y) {
          for(auto pixel : pixels.subspan(y * size.width, 100)) {
            if(pixel == 123) ++glass;
            else ++hull;
          }
        }
        require(hull > 0 && glass > 0, "side windows must show both glass and frame");
      }
    }
  }
}
} // namespace

int main(int argc, char **argv) try {
  require(argc == 2, "game assets required");
  require(display_settings::size("1367X769") == render_size{1367, 769}, "odd fixed size");
  require(!display_settings::size("window"), "dynamic resolution");
  for(auto bad : {"", "0x2", "20x-5", "1920", "1x1x", "999999x10"}) {
    try {display_settings::size(bad);} catch(std::invalid_argument const &) {continue;}
    throw std::runtime_error{"accepted invalid resolution"};
  }
  for(auto bad : {"", "0", "-2", "1x", "nan", "inf"}) {
    try {display_settings::multiplier("test", bad);} catch(std::invalid_argument const &) {continue;}
    throw std::runtime_error{"accepted invalid multiplier"};
  }
  distances();
  view_changes();
  projection_and_panels(resource_store{argv[1]});
  std::cout << "Redux distances, projection and all nine cockpit layouts passed\n";
} catch(std::exception const &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
