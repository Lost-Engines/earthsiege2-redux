#include <algorithm>
#include <array>
#include <cmath>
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
    require(near.fog_distance == (14 << 14) && far.fog_distance == near.fog_distance, "draw range moved the fog");
    require(after.size() > before.size() * 20, "frustum wrapped beyond 64 cells");
    require(std::ranges::any_of(after, [](auto const &cell){return cell[1] > 140;}), "missing distant ground");
  }

  // Razor, looking down at 90 degrees. The lower left glass sees
  // (145, 82) through the edge of the side frustum at this heading.
  far.update(256, 256, 13, 16384, {1202117, 655526, 16461}, {0, 0, -5436},
             {9, 256, 256, {480, 74}, 360}, {0, 0, 959, 539}, 2, 10);
  auto cells = terrain_cell_order(far.polygon, {146, 80}, false);
  require(std::ranges::count(cells, vec2<int32_t>{145, 82}) == 1, "missing ground beside Razor");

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

void terrain_fog() {
  // A level camera facing straight along a row of flat cells.
  std::vector<terrain_cell> cells(64 * 64);
  terrain_surface ground{64, 64, 13, 256, 0, cells};
  std::array materials{terrain_material{}};
  terrain_view view;
  view.position = {32 << 13, 4 << 13, 1000};
  view.projection = {9, 256, 256, {320, 240}, 512};
  view.bounds = {0, 0, 639, 479};
  view.cutoff_multiplier = 3;
  terrain_region region;
  auto draw = [&](double fog){
    view.fog_multiplier = fog;
    region.update(ground.columns, ground.rows, ground.cell_shift, ground.highest, view.position, view.angles,
                  view.projection, view.bounds, view.detail, view.cutoff_multiplier, view.fog_multiplier);
    return terrain_commands(ground, view, region, materials, 32, 12);
  };
  auto band = [](auto const &commands, int depth){
    auto cell = std::ranges::find(commands, vec2<int32_t>{32, 4 + depth}, &terrain_command::cell);
    require(cell != commands.end(), "missing terrain beyond fog");
    return cell->fog_bias / (32 * 256);
  };
  auto normal = draw(2);
  require(band(normal, 14) == 0 && band(normal, 21) == 5 && band(normal, 28) == 11 && band(normal, 35) == 11,
          "terrain fog gradient");
  auto distant = draw(10);
  require(band(distant, 21) == 0 && normal.size() == distant.size(), "independent fog and draw distances");
  for(size_t i = 0; i < normal.size(); ++i) distant[i].fog_bias = normal[i].fog_bias;
  require(normal == distant, "fog changed the ground geometry or draw order");
  draw(1.25);
  require(region.fog_distance == (17 << 13) + (1 << 12), "fractional fog distance");
}

void field_of_view(resource_store const &resources) {
  display_settings wide, narrow;
  wide.zoom = display_settings::fov_zoom("90");
  narrow.zoom = display_settings::fov_zoom("45");
  require(std::abs(wide.zoom - 0.625) < 1e-12, "90 degree reference lens");
  require(display_settings::fov_zoom("10") > narrow.zoom && display_settings::fov_zoom("170") < wide.zoom,
          "field of view limits");
  for(auto bad : {"", "nan", "inf", "0", "9.99", "170.01", "90deg", "90.0.0"}) {
    try {display_settings::fov_zoom(bad);} catch(std::invalid_argument const &) {continue;}
    throw std::runtime_error{"accepted invalid field of view"};
  }
  mission_canvas canvas;
  scene_view view;
  for(int chassis = 0; chassis < 9; ++chassis) {
    cockpit_renderer cockpit{resources, chassis};
    int const sight = cockpit.projection().centre[1];
    auto project = [&](display_settings const &settings, int mode, render_size size, int shake = 0){
      view.projection = cockpit.projection(mode);
      view.projection.centre[1] += shake;
      view.canvas_origin = cockpit.layout().views[mode].origin;
      return canvas.begin(view, size, settings, mode, shake, sight).projection;
    };
    auto lens = project(wide, 0, {640, 480}, 3);
    require(lens.centre == vec2<int32_t>{320, sight} && lens.focal_pixels == 320, "zoom moved the sight");
    auto panel = canvas.controls();
    require(panel.x == 120 && panel.width == 400 && panel.height == 300, "scaled cockpit panel");
    require(project_point({512, 512, 0}, lens, projection_source::model)[0] == 640,
            "45 degree ray must land on right edge");
    lens = project(wide, 0, {854, 480});
    require(lens.centre[0] == 427 && lens.focal_pixels == 320, "wide window cropped the view");

    // Click through a 2x display, a letterboxed render target and the reduced panel.
    viewport const outer = viewport::fit(1708, 1200, 854, 480, false);
    auto const panel_point = canvas.controls();
    double x = (outer.x + 2 * (panel_point.x + 200)) / 2.;
    double y = (outer.y + 2 * (panel_point.y + 315)) / 2.;
    auto point = outer.panel_position(panel_point, x, y, 854, 600, 1708, 1200);
    require(point == std::array{320, 504} && cockpit.page_at(0, point) == 1 && point == std::array{320, 30},
            "click missed exposed map");
    framebuffer main, map;
    cockpit.backdrop(main);
    canvas.backdrop(main, cockpit);
    map.begin_overlay();
    map.pixel(point[0], point[1], 201);
    canvas.composite(main, cockpit, nullptr, &map);
    require(canvas.surface().pixels()[(panel_point.y + 315) * 854 + panel_point.x + 200] == 201,
            "displayed map pixel differs from click");
    point = {-320, 200};
    require(cockpit.page_at(2, point) == 0 && point == std::array{320, 200}, "side view dashboard");
    point = {320, -280};
    require(cockpit.page_at(1, point) == 0 && point == std::array{320, 194}, "map view dashboard");
    point = {-10, 585};
    require(cockpit.page_at(0, point) < 0, "outside map");

    lens = project(narrow, 0, {640, 480});
    require(lens.focal_pixels == 773 && lens.centre[1] == sight && canvas.controls().width == 640,
            "narrow lens moved the controls");
    hud_target_input input;
    input.selected = input.armed = true;
    input.world_delta = input.view_point = {128, 2048, 0};
    input.player_delta = {0, 2048};
    input.radius = 128;
    framebuffer hud;
    hud.begin_overlay();
    cockpit.target(hud, input, 0, 0, narrow.zoom);
    auto aim = project_point(input.view_point, lens, projection_source::model);
    bool ink = false;
    for(int y = aim[1] - 6; y <= aim[1] + 6; ++y)
      for(int x = aim[0] - 6; x <= aim[0] + 6; ++x)
        ink |= hud.coverage()[y * 640 + x];
    require(ink, "HUD mark missed the magnified target");
    auto right = project(narrow, 2, {640, 480});
    auto down = project(narrow, 1, {640, 480});
    require(std::abs(project_point({640, 512, 0}, right, projection_source::model)[0] - 320) <= 1 &&
            std::abs(project_point({0, 512, -474}, down, projection_source::model)[1] - sight) <= 1,
            "zoom lost off-axis view");
    // A glance stops as soon as the entire requested panel is visible.
    for(int mode = 0; mode < 4; ++mode) {
      lens = project(wide, mode, {1280, 480});
      require(lens.centre[0] == 640, "side panel is already in view");
      if(mode == 1) require(canvas.controls().y == 180, "pan to the bottom of the map");
      for(auto size : {render_size{321, 817}, render_size{1, 1}}) {
        project(wide, mode, size);
        auto p = canvas.controls();
        require(p.x >= 0 && p.y >= 0 && p.x + p.width <= size.width && p.y + p.height <= size.height,
                "cockpit outside render target");
        canvas.backdrop(main, cockpit);
        canvas.composite(main, cockpit);
      }
    }
    lens = project({}, 0, {640, 480});
    require(lens.focal_pixels == 512 && !canvas.pulled_back(), "default lens");
  }
  view.projection = {9, 256, 256, {320, 180}};
  auto external = canvas.begin(view, {640, 480}, wide);
  require(!canvas.pulled_back() && external.projection.focal_pixels == 320 &&
          canvas.controls().width == 640, "external view shrank the caption");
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
  require(wide.cutoff_multiplier == 10 && wide.lod_multiplier == 10 && wide.fog_multiplier == 2, "Redux defaults");
  display_settings settings;
  settings.fog = 1.25;
  auto tuned = canvas.begin(view, {1920, 1080}, settings);
  require(tuned.fog_multiplier == 1.25 && tuned.cutoff_multiplier == 10 && tuned.lod_multiplier == 10,
          "custom fog range");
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
  terrain_fog();
  view_changes();
  resource_store resources{argv[1]};
  field_of_view(resources);
  projection_and_panels(resources);
  std::cout << "Redux distances, projection and all nine cockpit layouts passed\n";
} catch(std::exception const &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
