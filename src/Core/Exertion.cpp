#include "Core/Exertion.hpp"

#include "Brain/BreakWish.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "Core/Song.hpp"
#include "GlobalNamespace/VRController.hpp"
#include "Npc/PlayerHands.hpp"
#include "UnityEngine/Camera.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Guard.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::Exertion {
namespace {
Meter meter;
Ended ended;
float endedAt = -1;
bool concernWaiting = false;
float concern = 0;
int songWas = -1;
bool inSongWas = false, counting = false;
int handGen[2] = {-1, -1};
float restedTotal = 0, lastRest = -1;
SafePtrUnity<UnityEngine::Transform> cam;
float camSearch = 0;

float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }
Vec ToVec(UnityEngine::Vector3 v) { return {v.x, v.y, v.z}; }

bool Head(Vec& out, float dt) {
  camSearch -= dt;
  if (!cam || camSearch <= 0) {
    camSearch = 0.5f;
    auto main = UnityEngine::Camera::get_main();
    UnityEngine::Transform* t = nullptr;
    if (main) t = main->get_transform();
    cam = t;
  }
  if (!cam) return false;
  out = ToVec(cam->get_position());
  return true;
}

void Ended_(SongResult const& r) {
  if (r.seconds < 30) {
    return;
  }
  ended.id++;
  ended.r = r;
  ended.levelAfter = meter.Level();
  endedAt = Now();
  float fast = BreakWish::Fast(BreakWish::SongIntensity(r.seconds, r.intensity));
  float c = std::max(fast, std::clamp((meter.Level() - 0.6f) / 0.8f, 0.0f, 1.0f));
  if (c > 0.05f) concernWaiting = true, concern = c;
}
}

void Tick(float dt) {
  Guard("Exertion", [&] {
    Vec head;
    if (!Head(head, dt)) return;
    PlayerHands::Update();
    Vec hand[2];
    bool ok[2];
    for (int h = 0; h < 2; h++) {
      auto c = PlayerHands::Get(h);
      int gen = PlayerHands::Generation(h);
      ok[h] = c != nullptr && gen == handGen[h];
      handGen[h] = c ? gen : -1;
      if (c) hand[h] = ToVec(c->get_transform()->get_position());
    }
    auto s = Song::Current();
    bool inSong = s.active && !s.paused && !s.replay;
    int which = Song::Which();
    if (s.active && !s.replay && (which != songWas || !counting)) {
      if (counting) Ended_(meter.SongEnd());
      meter.SongStart();
      counting = true;
    }
    songWas = which;
    if (counting && !s.active) {
      counting = false;
      Ended_(meter.SongEnd());
    }
    meter.Frame(dt, head, hand[0], hand[1], ok[0], ok[1], inSong);
    if (meter.Resting() && dt > 0 && dt < 0.25f) restedTotal += dt;
    if (meter.Resting()) lastRest = Now();
    if (inSong != inSongWas && !inSong && !s.active) ((void)0);
    inSongWas = inSong;
  });
}

Meter const& Get() { return meter; }
Ended const& LastSong() { return ended; }
float SinceSongEnd() { return endedAt < 0 ? 1e9f : Now() - endedAt; }
bool TakeConcern(float& scale) {
  if (!concernWaiting) return false;
  concernWaiting = false;
  scale = concern;
  return true;
}
bool Resting() { return meter.Resting(); }
bool Seated() { return meter.Seated(); }
float RestSeconds() { return meter.RestSeconds(); }
float RestedTotal() { return restedTotal; }
float SinceRest() { return lastRest < 0 ? 1e9f : meter.Resting() ? 0 : Now() - lastRest; }

std::string Summary() {
  char buf[160];
  snprintf(buf, sizeof buf, "player: fatigue %.2f, %d songs, %s%s, head %.2f / %.2f m", meter.Level(), meter.Songs(),
           meter.Seated() ? "seated" : meter.Still() ? "still" : "up", meter.Resting() ? " (resting)" : "", meter.HeadHeight(),
           meter.StandingHeight());
  return buf;
}

}
