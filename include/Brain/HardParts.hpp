#pragma once
#include <string>

namespace PalSaber::HardParts {
struct Part {
  float start = 0, end = 0;
  float lead = 2;
  float strength = 1;
  bool voiced = false;
};
void Install();
bool Next(Part& out);
void Taken();
void Skip(char const* why);
bool Off();

}
