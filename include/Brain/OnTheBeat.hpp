#pragma once
#include <algorithm>
#include <cmath>

#include "Brain/Intention.hpp"
#include "Core/Song.hpp"
#include "Core/Tempo.hpp"

namespace PalSaber {
struct OnTheBeat {
  float pos = 0;
  void Tick(Actor& a, float dt) {
    auto const& w = a.Now();
    float speed = 1;
    if (w.musicPlaying && w.bpm > 20) {
      float bpm = w.bpm * (w.context == GameContext::Song ? std::max(0.5f, Song::Current().songSpeed) : 1.0f);
      float f = Tempo::Octave(bpm, 80, 160);
      float off = w.beat * f - pos / 0.5f;
      off -= std::round(off);
      speed = bpm * f / 120 * (1 + std::clamp(off * 0.8f, -0.25f, 0.25f));
    }
    a.AnimSpeed(speed);
    pos += dt * speed;
  }
};
}
