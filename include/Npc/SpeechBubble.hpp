#pragma once
#include <string>

#include "UnityEngine/GameObject.hpp"
#include "Utils/Math.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"

namespace PalSaber {
class SpeechBubble {
 public:
  void Show(std::string const& words);
  bool Wanted() const { return life > 0; }
  bool Top(float& y) const { return active && alpha > 0.01f ? (y = top, true) : false; }
  void Update(bool may, M::V3 herHead, float floorY, bool low, M::V3 eyes, M::V3 look, bool inMap, float dt);
  void Destroy();

 private:
  void Make();
  void Fit();
  void PlaceTail(float x, bool force);
  SafePtrUnity<UnityEngine::GameObject> screen;
  SafePtrUnity<UnityEngine::Component> label, group, bg, inner, accent, tail, tailEdge;
  std::string words, shown, colour;
  float top = 0;
  float tailAt = 0, age = 0, life = 0, hold = 0, alpha = 0, w = 30, h = 12, screensAt = -1;
  bool fresh = false, voiced = false, wasBusy = false, active = false;
};
}
