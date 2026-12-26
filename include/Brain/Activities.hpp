#pragma once
#include <cstdint>

#include "Brain/Mood.hpp"

namespace PalSaber::Activities {
enum Flag : uint8_t { None = 0, Play = 1, SeeksYou = 2, Rest = 4, Deep = 8 };
struct Row {
  char const* id;
  Activity effect;
  uint8_t flags;
};
Row const& For(char const* id);
float UtilityScale(char const* id, Mood const& m, Personality const& p);
}
