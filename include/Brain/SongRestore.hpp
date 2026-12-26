#pragma once
#include <string>

#include "Core/LevelPicker.hpp"

namespace PalSaber::SongRestore {
void Arm(LevelPicker::Pick const& yours, LevelPicker::Pick const& hers, int yourTop);
void Update(float dt);
enum class Outcome { None, Pending, Yes, No };
Outcome Current();
std::string const& Why();
void LogWhenDone();
}
