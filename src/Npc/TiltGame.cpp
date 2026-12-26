#include "Npc/TiltGame.hpp"

#include <algorithm>
#include <cmath>

#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
using namespace M;

namespace {
constexpr float kTilt = 14.0f;
constexpr float kUpright = 7.0f;
constexpr float kHold = 0.2f;
constexpr float kHoldFirst = 0.35f;
constexpr float kFacing = 30.0f;
constexpr float kTurning = 50.0f;
constexpr float kLean = 0.15f;
constexpr float kHerTilt = 17.0f;
constexpr float kPace = 0.75f;
constexpr float kPatience = 4.5f;

float Angle(V3 a, V3 b) { return std::acos(clamp(dot(norm(a), norm(b)), -1.0f, 1.0f)) * RAD; }
}

int TiltGame::Tilted(Input const& in, float dt) {
  V3 fwd = rot(in.head, v3(0, 0, 1)), right = rot(in.head, v3(1, 0, 0)), up = rot(in.head, v3(0, 1, 0));
  float now = std::atan2(right.y, up.y) * RAD;
  if (!seen) {
    seen = true;
    yours = now, look = fwd, turning = 0, held = 0, uprightPos = in.position;
    sinceUpright = std::abs(now) < kUpright ? 0 : 99;
    return 0;
  }
  yours += (now - yours) * damp(14, dt);
  turning += (Angle(look, fwd) / std::max(dt, 1e-3f) - turning) * damp(10, dt);
  look = fwd;
  if (std::abs(yours) < kUpright) {
    if (state == State::Idle && peak > 0 && held > 0.08f && peak >= kTilt && clock - logAt > 2) {
      logAt = clock;
    } else if (peak > 9 && peak < kTilt && clock - logAt > 2) {
      logAt = clock;
    }
    sinceUpright = 0, peak = 0, held = 0;
    uprightPos = in.position;
    if (state == State::Idle) side = 0;
    return 0;
  }
  sinceUpright += dt;
  peak = std::max(peak, std::abs(yours));
  int s = yours > 0 ? 1 : -1;
  if (std::abs(yours) < kTilt || s == side) {
    if (s == side) held = 0;
    return 0;
  }
  V3 flatRight = norm(flat(right));
  float lean = std::abs(dot(sub(in.position, uprightPos), flatRight));
  float off = Angle(fwd, sub(in.herHead, in.position));
  char const* why = off > kFacing                                    ? "not facing companion"
                    : turning > kTurning                              ? "head turning"
                    : lean > kLean                                    ? "body leaning"
                    : std::abs(fwd.y) > 0.75f                        ? "looking up or down"
                    : state == State::Idle && sinceUpright > 1.5f ? "head tilted from the start"
                                                                  : nullptr;
  if (why) {
    if (held >= 0 && clock - logAt > 2) {
      logAt = clock;
    }
    held = 0;
    return 0;
  }
  held += dt;
  if (held < (state == State::Idle ? kHoldFirst : kHold)) return 0;
  side = s;
  held = 0;
  return s;
}

void TiltGame::End(float quietFor) {
  state = State::Idle;
  roll = 0, rounds = 0, answer = 0, lostFor = 0;
  quiet = quietFor;
}

void TiltGame::Stop() {
  if (Active()) End(10);
  seen = false;
}

TiltGame::Event TiltGame::Update(Input const& in, float dt) {
  if (dt <= 0) return Event::None;
  clock += dt;
  quiet -= dt;
  int tilt = Tilted(in, dt);
  lostFor = in.allowed ? 0 : lostFor + dt;
  if (Active() && lostFor > 0.6f) {
    End(10);
    return Event::Over;
  }

  if (state == State::Idle) {
    if (!in.allowed) return Event::None;
    if (forced || (quiet <= 0 && in.invite > 0 && Rng::Chance(in.invite * dt))) {
      forced = false;
      state = State::Invited;
      roll = (Rng::Chance(0.5f) ? 1.0f : -1.0f) * kHerTilt;
      goal = Rng::RangeInt(3, 4);
      rounds = 0, side = 0, youAt = movedAt = clock;
      return Event::Invite;
    }
    if (!tilt) return Event::None;
    if (quiet > 0) {
      return Event::None;
    }
    state = State::Playing;
    goal = Rng::RangeInt(3, 4);
    rounds = 0, movedAt = -99;
  }

  if (tilt && state != State::Laughing && rounds < goal) {
    state = State::Playing;
    rounds++;
    answer = tilt;
    wait = Rng::Range(0.15f, 0.4f);
    youAt = clock;
  }
  if (answer) {
    wait -= dt;
    if (wait > 0 || clock - movedAt < kPace) return Event::None;
    bool same = roll * (float)answer > 0;
    roll = (float)answer * (same ? kHerTilt + 6 : kHerTilt);
    answer = 0;
    movedAt = clock;
    return Event::Follow;
  }
  if (state == State::Playing && rounds >= goal && clock - movedAt > 0.8f) {
    state = State::Laughing;
    roll = 0;
    movedAt = clock;
    return Event::Giggle;
  }
  if (state == State::Laughing && clock - movedAt > 1.8f) {
    End(Rng::Range(25, 45));
    return Event::None;
  }
  if (state != State::Laughing && clock - youAt > kPatience) {
    End(rounds ? 12.0f : 60.0f);
    return Event::Over;
  }
  return Event::None;
}
}
