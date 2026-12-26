#pragma once
#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace PalSaber::Characters {
enum class Style { Neutral, Feminine, Masculine };
enum class Manner { Playful, Dry };
struct Point {
  float x = 0, y = 0, z = 0;
};

struct Profile {
  char const* model = "";
  char const* also = "";
  char const* name = "";
  Style style = Style::Neutral;
  Manner manner = Manner::Playful;
  int birthday = 0;
  int favouriteThrow = 1;
  char const* songs = "";
  char const* face = "";
  char const* head = "";
  bool hasLips = false;
  Point lips;
  Point eyes{0, 0.04f, 0.04f};
  bool hasTips = false;
  Point thumbTip, fingerTip;
  char const* colour = "#59F2E6";
  char const* personality = "easygoing";
};

inline constexpr char const* kDefault = "mikudotv3";

inline constexpr Profile kProfiles[] = {
    {.model = "mikudotv3", .also = "miku", .name = "Miku", .style = Style::Feminine, .manner = Manner::Playful, .birthday = 831,
     .favouriteThrow = 0, .songs = "vocaloid", .face = "miku", .head = "miku", .hasLips = true, .lips = {0, -0.0185f, 0.0835f},
     .hasTips = true, .thumbTip = {0.59f, -0.58f, 0.56f}, .fingerTip = {0.89f, -0.45f, 0}, .personality = "easygoing"},
    {.model = "kirito", .also = "kirito", .name = "Kirito", .style = Style::Masculine, .manner = Manner::Dry, .birthday = 1007,
     .favouriteThrow = 2, .songs = "sao", .face = "kirito", .head = "kirito", .hasLips = true, .lips = {0, -0.0095f, 0.0915f},
     .colour = "#8FB4FF", .personality = "easygoing"},
};

inline Profile For(std::string model) {
  std::transform(model.begin(), model.end(), model.begin(), [](unsigned char c) { return (char)std::tolower(c); });
  for (auto const& p : kProfiles)
    if (model == p.model) return p;
  for (auto const& p : kProfiles)
    if (*p.also && model.find(p.also) != std::string::npos) {
      Profile d, o = p;
      o.model = o.name = "", o.face = d.face, o.head = d.head, o.hasLips = o.hasTips = false, o.eyes = d.eyes;
      return o;
    }
  return {};
}
inline Profile Named(std::string_view name) {
  for (auto const& p : kProfiles)
    if (name == p.name) return p;
  return {};
}
inline std::string DisplayName(std::string const& model) {
  for (auto const& p : kProfiles)
    if (model == p.model) return p.name;
  return model;
}
inline std::string ModelOf(std::string const& shown) {
  for (auto const& p : kProfiles)
    if (shown == p.name) return p.model;
  return shown;
}
}
