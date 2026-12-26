#pragma once
#include <string>

#include "Utils/Math.hpp"

namespace PalSaber::SongStats {
struct Yours {
  std::string levelId, name;
  int plays = 0, highScore = 0;
  int rank = -1;
  bool fullCombo = false;
};
bool Selected(Yours& out);
bool PageSpot(M::V3& world);
}
