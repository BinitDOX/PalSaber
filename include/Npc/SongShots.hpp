#pragma once
#include "Utils/Rng.hpp"

namespace PalSaber::SongShots {
enum class Kind { None, Photo, Video };
constexpr float kVideoShare = 0.4f;

inline Kind ForMap(int map, float chance, bool canFilm) {
  static int rolledFor = -1;
  static Kind kind = Kind::None;
  if (map != rolledFor) {
    rolledFor = map;
    kind = !Rng::Chance(chance) ? Kind::None : canFilm && Rng::Chance(kVideoShare) ? Kind::Video : Kind::Photo;
  }
  return kind;
}
}
