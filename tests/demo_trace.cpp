// The live demo path with snapshots at the original Sim_MainTick boundaries.
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "platform/mission_window.h"
#include "simulation/demo_playback.h"
#include "simulation/view_camera.h"
#include "support/mission_snapshot.h"
namespace fixture = earthsiege2::fixture;
using earthsiege2::binary_reader;
using earthsiege2::crc32;
using earthsiege2::demo_playback;
using earthsiege2::device_input;
using earthsiege2::game_options;
using earthsiege2::load_options;
using earthsiege2::mission_probe;
using earthsiege2::mission_runtime;
using earthsiege2::mission_scene;
using earthsiege2::play_mission;
using earthsiege2::prepare_demo;
using earthsiege2::read_file;
using earthsiege2::read_replay;
using earthsiege2::replay_tape;
using earthsiege2::resource_store;
using earthsiege2::window;
namespace {
using observer = std::function<void(fixture::mission_snapshot const &)>;
void run(resource_store const &resources, replay_tape const &tape,
         game_options const &options, unsigned ticks,
         std::filesystem::path const &prefs, observer const &observe, bool lunar = false, bool redux = false,
         bool wide_fov = false) {
  auto start = prepare_demo(tape, options);
  demo_playback demo{tape};
  // These reference traces were captured with no joystick in Win95.
  demo.controller = {};
  mission_probe probe;
  probe.tick = [&](mission_scene const &scene, mission_runtime &world,
                   device_input const &input, bool ended, int alert){
    auto fields = fixture::capture_mission(scene, world);
    fields["alert"] = {alert};
    fields["finished"] = {int(ended)};
    fields["records"] = {int(demo.position())};
    auto bytes = input.snapshot();
    fields["input"] = std::vector<int32_t>(bytes.begin(), bytes.begin() + 34);
    fields["input"].insert(fields["input"].end(), bytes.begin() + 46,
                           bytes.end());
    observe(fields);
  };
  bool message_seen = false;
  if(lunar) {
    // DEMO3 toggles the pod with key 7 at record 179. The ticker scrolls
    // in from the right. Count the red glyphs inside the border only.
    probe.frame = [&](uint64_t tick, auto const &frame, auto const &palette){
      if(tick < 185 || tick > 205) return;
      int ink = 0;
      int const margin = (frame.width() - 640) / 2;
      // At 90 degrees the Razor panel occupies 400 x 300 pixels, with
      // the sight still at y=292. Sample inside the scaled border.
      for(int y = wide_fov ? 236 : 201; y < (wide_fov ? 246 : 218); ++y) {
        for(int x = margin + (wide_fov ? 249 : 206); x < margin + (wide_fov ? 392 : 435); ++x) {
          auto colour = palette.colours[frame.pixels()[y * frame.width() + x]];
          if((colour & 0xffffff) == 0xc00000) ++ink;
        }
      }
      if(ink > (wide_fov ? 30 : 80)) message_seen = true;
    };
  }
  std::optional<earthsiege2::display_settings> settings;
  if(redux) settings.emplace().resolution = earthsiege2::render_size{854, 480};
  if(wide_fov) settings->zoom = earthsiege2::display_settings::fov_zoom("90");
  window display{1, earthsiege2::headless_mode(), settings};
  play_mission(display, resources, start.script, start.squad.members,
               start.flags, ticks, {}, nullptr, start.options, prefs, {}, false,
               0, &demo, &probe);
  if(lunar && !message_seen) throw std::runtime_error{"missing DEMO3 jamming notice"};
}
// Exercise the normal player without a physical joystick. The original Win95
// runs with a recognised stick take a different route through both battles.
void verify_recorded_controller(resource_store const &resources) {
  window display{1, earthsiege2::headless_mode()};
  for(int number : {1, 2}) {
    auto path = resources.loose_file("tapes/demo" + std::to_string(number) + ".tap");
    auto tape = read_replay(read_file(path));
    auto start = prepare_demo(tape, earthsiege2::default_options());
    demo_playback demo{tape};
    mission_probe probe;
    auto const last = number == 1 ? 513u : 131u;
    unsigned checks{0};
    probe.tick = [&](mission_scene const &, mission_runtime &world, device_input const &input, bool, int){
      auto check = [&](bool ok, char const *what){
        if(!ok) throw std::runtime_error{what};
        ++checks;
      };
      auto &combat = world.combat();
      auto target = combat.unit(world.player()).target;
      if(number == 2) {
        if(world.tick_count() == 131) check(target == 32, "DEMO2 failed to select its first target");
        return;
      }
      switch(world.tick_count()) {
      case 342: check(input.buttons[1] && target == -1, "DEMO1 target button"); break;
      case 343: check(target == 44, "DEMO1 failed to target the Ramses"); break;
      case 448: check(!combat.unit(44).destroyed, "DEMO1 premature kill"); break;
      case 449: check(combat.unit(44).destroyed, "DEMO1 Ramses survived"); break;
      case 512: check(!combat.unit(45).waiting && combat.unit(38).waiting, "DEMO1 drop timing"); break;
      case 513:
        check(!combat.unit(38).waiting && !combat.unit(39).waiting && !combat.unit(40).waiting,
              "DEMO1 ridge group missing");
        break;
      }
    };
    display.post_event({.type = earthsiege2::event_type::key_down, .key = GLFW_KEY_LEFT_ALT});
    display.post_event({.type = earthsiege2::event_type::key_down, .key = GLFW_KEY_TAB, .modifiers = GLFW_MOD_ALT});
    display.post_event({.type = earthsiege2::event_type::focus, .focused = false});
    display.post_event({.type = earthsiege2::event_type::focus, .focused = true});
    play_mission(display, resources, start.script, start.squad.members, start.flags, last, {}, nullptr,
                 start.options, {}, {}, false, 0, &demo, &probe);
    if(checks != (number == 1 ? 6u : 1u)) throw std::runtime_error{"interrupted demo"};
  }
}
void verify(resource_store const &resources,
            std::filesystem::path const &path, bool redux, bool wide_fov) {
  auto data = read_file(path);
  binary_reader file{data, "original demo playback"};
  auto magic = file.take(8);
  if(std::string_view{reinterpret_cast<char const *>(magic.data()),
                       magic.size()} != "ES2DEM02") {
    file.fail("magic");
  }
  auto string{[&]{
    auto b = file.take(file.integer<uint16_t>());
    return std::string{b.begin(), b.end()};
  }};
  auto blob{[&]{return file.take(file.integer<uint32_t>());}};
  auto count = file.integer<uint16_t>();
  size_t snapshots{0};
  size_t values{0};
  size_t departures{0};
  for(unsigned ci{0}; ci < count; ++ci) {
    auto name = string();
    auto tape_name = string();
    auto tape_data = read_file(resources.loose_file(tape_name));
    if(crc32(tape_data) != file.integer<uint32_t>()) {
      file.fail(name + " tape differs");
    }
    if(crc32(read_file(resources.loose_file("data/keyjoy.cfg"))) !=
        file.integer<uint32_t>()) {
      file.fail(name + " live keyjoy differs");
    }
    auto prefs = blob();
    game_options options{};
    if(prefs.size() != options.size()) {
      file.fail(name + " preference length");
    }
    std::ranges::copy(prefs, options.begin());
    auto rows = file.integer<uint32_t>();
    auto key_count = file.integer<uint16_t>();
    std::vector<std::string> keys;
    for(unsigned i{0}; i < key_count; ++i) {
      keys.push_back(string());
    }
    std::map<std::pair<uint32_t, std::string>, std::vector<int32_t>> permitted;
    auto departure_count = file.integer<uint16_t>();
    for(unsigned i{0}; i < departure_count; ++i) {
      auto tick = file.integer<uint32_t>();
      auto key = file.integer<uint16_t>();
      auto length = file.integer<uint16_t>();
      if(key >= keys.size()) {
        file.fail(name + " departure field index");
      }
      auto &value{permitted[{tick, keys[key]}]};
      for(unsigned j{0}; j < length; ++j) {
        value.push_back(file.integer<int32_t>());
      }
    }
    fixture::mission_snapshot expected;
    uint32_t checked{0};
    run(resources, read_replay(tape_data), options, rows - 1, {},
        [&](auto const &actual){
          if(checked >= rows) {
            file.fail(name + " extra snapshot");
          }
          auto changes = file.integer<uint16_t>();
          for(unsigned i{0}; i < changes; ++i) {
            auto key = file.integer<uint16_t>(),
                 length = file.integer<uint16_t>();
            if(key >= keys.size()) {
              file.fail(name + " field index");
            }
            if(length == 65535) {
              expected.erase(keys[key]);
              continue;
            }
            auto &v{expected[keys[key]]};
            v.clear();
            for(unsigned j{0}; j < length; ++j) {
              v.push_back(file.integer<int32_t>());
            }
          }
          for(auto const &[key, value] : expected) {
            auto found = actual.find(key);
            auto departure = permitted.find({checked, key});
            if(found == actual.end()) {
              file.fail(name + " missing " + key);
            }
            if(departure != permitted.end()) {
              if(found->second == value || found->second != departure->second) {
                file.fail(name + " invalid documented departure " + key);
              }
              permitted.erase(departure);
              ++departures;
            } else if(found->second != value) {
              file.fail(name + " tick " + std::to_string(checked) + " " + key);
            }
            values += value.size();
          }
          ++checked;
          ++snapshots;
        }, tape_name == "tapes/demo3.tap", redux, wide_fov);
    if(checked != rows) {
      file.fail(name + " missing snapshots");
    }
    if(!permitted.empty()) {
      file.fail(name + " unused documented departures");
    }
  }
  file.require_end();
  std::cout << snapshots << " original demo snapshots and " << values
            << " values checked; " << departures
            << " documented departures from original undefined state\n";
}
void verify_williams(resource_store const &resources) {
  auto tape = read_replay(read_file(resources.loose_file("tapes/demo2.tap")));
  auto start = prepare_demo(tape, earthsiege2::default_options());
  demo_playback demo{tape};
  window display{1, earthsiege2::headless_mode()};
  mission_probe probe;
  probe.joystick = []{
    return std::vector<earthsiege2::host_joystick>{
        {0, std::vector<float>(4), std::vector<uint8_t>(8), std::vector<uint8_t>(1)}};
  };
  unsigned checked{0};
  auto check = [&](bool ok, char const *what){
    if(!ok) throw std::runtime_error{what};
    ++checked;
  };
  probe.tick = [&](mission_scene const &, mission_runtime &world, device_input const &input,
                   bool ended, int alert){
    auto tick = world.tick_count();
    if(tick == 1437) {
      // One focus read and 53 dialog polls between the two simulation ticks.
      check(alert == 9 && !ended && demo.position() == 1491, "DEMO2 Continue");
    } else if(tick > 1437 && tick < 1534) {
      check(input.axes == tape.frames.at(tick + 53).axes, "DEMO2 camera steering after Continue");
    }
  };
  // The Win95 trace samples the camera just before the following input poll.
  probe.camera = [&](uint64_t tick, earthsiege2::view_camera const &view){
    switch(tick) {
    case 1437: check(view.angles[0] == -3072 && view.distance == 6500, "DEMO2 Williams"); break;
    case 1445: check(view.angles[0] == 832, "DEMO2 camera pitch"); break;
    case 1475: check(view.distance == 17908 && view.speed == 512, "DEMO2 camera zoom"); break;
    case 1493: check(view.orbit[2] == 9920 && view.distance == 19300, "DEMO2 first camera turn"); break;
    case 1533:
      check(view.orbit[2] == -9856 && view.angles[2] == 27254 && view.position[0] == 300160 &&
                view.position[1] == 693724 && view.position[2] == 14921, "DEMO2 final camera position");
      break;
    }
  };
  auto result = play_mission(display, resources, start.script, start.squad.members, start.flags, 1534,
                             {}, nullptr, start.options, {}, {}, false, 0, &demo, &probe);
  if(checked != 102 || !result.ended || result.status != 9 || result.demo_records != 1901) {
    throw std::runtime_error{"DEMO2 ended outside the recorded sequence"};
  }
}
} // anonymous namespace
int main(int argc, char **argv) try {
  bool const wide_fov = argc == 4 && std::string_view{argv[3]} == "--redux-fov";
  bool const redux = wide_fov || (argc == 4 && std::string_view{argv[3]} == "--redux");
  if(argc != 3 && argc != 6 && !redux) {
    throw std::runtime_error{"expected resources and fixture, or resources, "
                             "tape, live preferences, ticks, output"};
  }
  resource_store resources{argv[1]};
  if(argc == 3 && std::string_view{argv[2]} == "--recorded-controller") {
    verify_recorded_controller(resources);
    verify_williams(resources);
    return EXIT_SUCCESS;
  }
  if(argc == 3 || redux) {
    verify(resources, argv[2], redux, wide_fov);
    return EXIT_SUCCESS;
  }
  auto tape = read_replay(read_file(argv[2]));
  std::ofstream output{argv[5]};
  if(!output) {
    throw std::runtime_error{"cannot create demo trace"};
  }
  run(resources, tape, load_options(argv[3]), std::stoul(argv[4]), argv[3],
      [&](auto const &fields){
        output << '{';
        bool first{true};
        for(auto const &[key, values] : fields) {
          if(!first) {
            output << ',';
          }
          first = false;
          output << '"' << key << "\":[";
          for(size_t i{0}; i < values.size(); ++i) {
            if(i) {
              output << ',';
            }
            output << values[i];
          }
          output << ']';
        }
        output << "}\n";
      });
} catch(std::exception const &e) {
  std::cerr << e.what() << '\n';
  return EXIT_FAILURE;
}
