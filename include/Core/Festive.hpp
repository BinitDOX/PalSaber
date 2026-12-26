#pragma once
#include <string>
#include <vector>

#include "Npc/Body.hpp"

namespace PalSaber::Festive {
struct Day {
  int day, month;
};
struct Festival {
  char const* id;
  Day from, to;
  std::vector<WornItem> items;
  std::vector<std::string> decorations;
};
Festival const* Theme();
bool Decorated(char const* decoration, bool setting);
Festival const* Current();
bool Within(Day d, Day from, Day to);
}
