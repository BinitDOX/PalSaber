#pragma once
#include "Npc/ScoopGesture.hpp"
#include <string>
#include <vector>

#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Math.hpp"

namespace PalSaber {
class PatDetector {
 public:
  void Update(float dt);
  void CalibrateHeadTop(UnityEngine::GameObject* model, UnityEngine::Transform* head);
  float HeadDistance(M::V3 p, M::V3 headPivot) const;
  float HeadTopUp() const { return headTopUp; }
  void SetHead(std::string const& model, bool hat);
  float HeadGap(M::V3 grip, M::V3 along, M::V3 headAt, M::Q headRot, float headScale) const;
  void SetAtHead(int hand, bool at) {
    if (at) atHead[hand] = 0.8f;
  }
  bool Waving(int hand) const { return waves[hand].reversals > 0 || waveCooldown > 3; }
  bool AtHead(int hand) const { return atHead[hand] > 0; }
  void NoWave() { waveCooldown = 0; }
  void Forget(int hand, bool flicksToo = true) {
    waves[hand].reversals = 0, waves[hand].lastDir = 0;
    beckons[hand].seen = false;
    if (flicksToo) scoops[hand].Reset();
  }
  std::vector<std::pair<M::V3, int>> const& Grips() const;
  mutable std::vector<std::pair<M::V3, int>> grips;
  mutable int gripsFrame = -1;
  bool Waved(M::V3 playerHead, M::V3 playerForward, M::V3 herHead, float dt);
  void SetPalmRule(bool on) { palmRule = on; }
  static float PalmTowards(M::Q controller, M::V3 hand, M::V3 herHead);
  bool Beckoned(M::V3 playerHead, M::V3 playerForward, M::V3 herHead, float dt);
  bool TakeScoopShoo() { bool s = scoopShoo; scoopShoo = false; return s; }
  bool TakeScoopFlick() { bool f = scoopFlick; scoopFlick = false; return f; }
  bool TakeScoopCome() { bool c = scoopCome; scoopCome = false; return c; }

 private:
  char const* headGrid = nullptr;
  float headScaleAt = 1;
  bool headHat = false;
  float headTopUp = 0.22f;
  bool palmRule = true;
  float atHead[2] = {0, 0};
  struct WaveTrack {
    float poseBad = 0;
    float logAt = -99;
    float lastLateral = 0, lastDir = 0;
    float turnAt = 0, peak = 0;
    float sinceTurn = 0;
    bool seen = false;
    int reversals = 0;
  };
  WaveTrack waves[2];
  float waveCooldown = 0, waveClock = 0;
  M::V3 waveFwd{0, 0, 1};
  int lastFrame = -10;
  struct BeckonTrack {
    float lastAhead = 0, lastLateral = 0, lastPitch = 0, window = 0, triggerQuiet = 0;
    bool seen = false, curled = false;
    float restAhead = 0, restPitch = 0;
    float minAhead = 0, maxPitch = 0;
    bool byFlick = false, byPull = false;
    float curlFlick = 0, curlPull = 0;
    int curls = 0, pending = 0;
    float pendingAt = -99;
    float logAt = -99;
    float fastAt = -99, curlAt = -99;
  };
  BeckonTrack beckons[2];
  ScoopGesture scoops[2];
  bool scoopShoo = false, scoopFlick = false, scoopCome = false;
  float scoopLogAt[2] = {-99, -99};
  int generation[2] = {0, 0};
  float beckonCooldown = 0, beckonClock = 0;
};
}
