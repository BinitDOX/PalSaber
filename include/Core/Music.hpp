#pragma once
#include "Core/Song.hpp"

namespace PalSaber::Music {
struct Now {
  bool preview = false;
  float bpm = 0;
  float beat = 0;
};
Now Current();
Song::Title const& Name();
int Which();
UnityEngine::AudioSource* Source();
void InstallHooks();
}
