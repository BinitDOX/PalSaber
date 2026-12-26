#pragma once
#include <string>

#include "UnityEngine/AudioSource.hpp"

namespace PalSaber::SongVoice {
struct Now {
  bool on = false;
  float heard = 0;
  float score = -4;
  float voice = -4;
  float high = 0.5f;
  float mouth = 0;
  float bright = 0;
};
extern float const kSure;
void Listen(UnityEngine::AudioSource* source, int song);
Now Current();
}
