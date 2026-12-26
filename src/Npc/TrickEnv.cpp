#include "Npc/TrickEnv.hpp"

#include <chrono>

#include "Core/Song.hpp"
#include "Npc/TrickFollow.hpp"

namespace PalSaber {
using namespace M;
namespace {
constexpr float kSeesAhead = 2.2f;
std::vector<Song::NoteInfo> notes;

bool Clear(std::vector<SaberTricks::Sample> const& path, int color, PlayerSpace const& lane, bool onlyHers) {
  if (path.empty()) return true;
  float t0 = path.front().t, t1 = path.back().t, njs = Song::Current().njs;
  if (njs <= 1) njs = SaberPlayConfig{}.njs;
  for (int c = -1; c < 2; c++) {
    if (onlyHers && c != color) continue;
    if (c < 0) Song::BombsBetween(t0 - 0.1f, t1 + 1.0f, notes);
    else Song::NotesBetween(t0 - 0.1f, t1 + 1.0f, c, notes);
    for (auto const& n : notes) {
      if (c == color ? n.time < t0 - 0.04f : n.time < t0 - 0.06f) continue;
      if (c == color && n.time < t1 + 0.1f) return false;
      V3 at = Song::NoteCutPosition(n);
      for (auto const& p : path) {
        if (n.time < p.t - 0.1f) continue;
        V3 there = add(lane.origin, rot(lane.rotation, add(at, v3(0, 0, (n.time - p.t) * njs))));
        if (len(p.n) > 0.5f) {
          V3 q = sub(there, p.p);
          float across = dot(q, p.n), inPlane = len(sub(q, mul(p.n, across)));
          if (std::sqrt(across * across + std::pow(std::max(0.0f, inPlane - p.r), 2.0f)) < 0.3f) return false;
        } else if (len(sub(there, p.p)) < p.r + 0.3f) {
          return false;
        }
      }
    }
  }
  return true;
}
TrickFollow yours;
float Now() { return std::chrono::duration<float>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
}

float YourTricksPerMinute() { return yours.PerMinute(Now()); }
void YouDidATrick() { yours.Did(Now()); }

SaberTricks::Env TrickEnv(SaberPlayer const& player, int color, float t, PlayerSpace lane, bool onlyHers) {
  SaberTricks::Env env;
  env.busy = [&player](float x) { return player.Busy(x); };
  env.poseAt = [&player](float x) {
    SaberPose p = player.PoseAt(x);
    return SaberTricks::Pose{p.position, p.rotation};
  };
  bool more = Song::TimeToNextNote(t) < 1e5f;
  env.nextCut = [&player, t, more](float x) {
    float best = 1e9f;
    for (auto const& n : player.Notes())
      if (n.outcome == SaberNoteOutcome::Cut && n.cutTime > x && n.cutTime < best) best = n.cutTime;
    return best > 1e8f && more ? std::max(x, t) + kSeesAhead : best;
  };
  env.cutNote = [&player](float x) {
    float last = -1e9f;
    for (auto const& n : player.Notes())
      if (n.cutTime <= x && n.noteTime < x + 0.5f) last = std::max(last, n.noteTime);
    return last;
  };
  env.clear = [color, lane, onlyHers](std::vector<SaberTricks::Sample> const& path) { return Clear(path, color, lane, onlyHers); };
  env.lanesFwd = rot(lane.rotation, v3(0, 0, 1));
  return env;
}

bool TrickRoom(int color, float t, float within) {
  using T = SaberTricks;
  float const need = T::kLeastLong + T::kBeforeCut + T::kAfterReal + 0.1f;
  std::vector<Song::NoteInfo> ahead;
  Song::NotesBetween(t, t + within + need, color, ahead);
  float from = t;
  for (auto const& n : ahead) {
    if (n.time - from >= need) return true;
    from = std::max(from, n.time);
  }
  return from <= t + within;
}
}
