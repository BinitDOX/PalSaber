#pragma once
#include "Utils/ReadFile.hpp"
#include "Core/Paths.hpp"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

namespace PalSaber::Interop::TriickSaber {
struct Style {
  float spinRate = 2000.0f / 360;
  float throwSpeed = 3;
  float back = 0.2f;
  float way = 1;
};

inline Style StyleFrom(std::string const& json, bool right) {
  std::string const hand = right ? "Right " : "Left ";
  auto at = [&](std::string const& key) -> char const* {
    size_t i = json.find("\"" + hand + key + "\"");
    if (i != std::string::npos) i = json.find(':', i);
    if (i != std::string::npos) i = json.find_first_not_of(" \t\r\n", i + 1);
    return i == std::string::npos ? nullptr : json.c_str() + i;
  };
  auto number = [&](std::string const& key, float otherwise) {
    char const* p = at(key);
    char* end = nullptr;
    float v = p ? std::strtof(p, &end) : otherwise;
    return p && end == p ? otherwise : v;
  };
  Style s;
  s.spinRate = std::clamp(number("Spin Speed", s.spinRate * 360), 700.0f, 4000.0f) / 360;
  s.throwSpeed = std::clamp(number("Throw Velocity Multiplier", s.throwSpeed), 1.0f, 6.0f);
  s.back = std::clamp(number("Saber Return Duration (sec)", s.back), 0.1f, 0.4f);
  if (char const* p = at("Spin Clockwise"); p && *p == 'f') s.way = -1;
  return s;
}
inline Style ReadStyle(bool right) {
  std::string text;
  return ReadUpTo(Paths::OtherConfig("TriickSaber"), 1u << 20, text) == Read::Ok ? StyleFrom(text, right) : Style{};
}
}
