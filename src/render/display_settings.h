#pragma once
#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace earthsiege2 {

struct render_size {
  int width, height;
  auto operator==(render_size const &) const->bool = default;
};

struct display_settings {
  std::optional<render_size> resolution;
  double lod{10};
  double cutoff{10};
  double zoom{1};
  double fog{2};

  // The original 4:3 view has 320 pixels on either side of a 512-pixel lens.
  static double fov_zoom(std::string_view text) {
    double degrees = 0;
    auto end = text.data() + text.size();
    auto [p, error] = std::from_chars(text.data(), end, degrees);
    if(error != std::errc{} || p != end || !std::isfinite(degrees) || degrees < 10 || degrees > 170)
      throw std::invalid_argument{"--fov expects a horizontal angle from 10 to 170 degrees"};
    return (320. / 512.) / std::tan(degrees * std::numbers::pi / 360.);
  }

  static auto size(std::string_view value)->std::optional<render_size> {
    if(value == "window" || value == "auto") return {};
    auto dimension = [](std::string_view text){
      int n = 0;
      auto end = text.data() + text.size();
      auto [p, error] = std::from_chars(text.data(), end, n);
      return error == std::errc{} && p == end && n > 0 && n <= 8192 ? n : 0;
    };
    auto split = value.find_first_of("xX");
    if(split != value.npos) {
      render_size result{dimension(value.substr(0, split)), dimension(value.substr(split + 1))};
      if(result.width && result.height) return result;
    }
    throw std::invalid_argument{"--resolution expects window or WIDTHxHEIGHT (1 to 8192 per dimension)"};
  }

  static double multiplier(std::string const &name, std::string_view text) {
    double n = 0;
    auto end = text.data() + text.size();
    auto [p, error] = std::from_chars(text.data(), end, n);
    if(error != std::errc{} || p != end || !std::isfinite(n) || n <= 0) {
      throw std::invalid_argument{name + " expects a positive finite distance multiplier"};
    }
    return n;
  }
};

} // namespace earthsiege2
