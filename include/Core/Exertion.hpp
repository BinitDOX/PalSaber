#pragma once
#include <string>

#include "Core/ExertionMeter.hpp"

namespace PalSaber::Exertion {
void Tick(float dt);
Meter const& Get();
inline float Level() { return Get().Level(); }

struct Ended {
  int id = 0;
  SongResult r;
  float levelAfter = 0;
};
Ended const& LastSong();
float SinceSongEnd();

bool TakeConcern(float& scale);

bool Resting();
bool Seated();
float RestSeconds();
float RestedTotal();
float SinceRest();

std::string Summary();
}
