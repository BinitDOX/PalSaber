#pragma once
#include <string>

namespace PalSaber::BodyMoments {
enum class Kind { Sneeze, Hiccups };
bool Due(Kind k, double clock);
void Started(Kind k, double clock);
std::string Force(Kind k);
}
