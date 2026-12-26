#include "Npc/Stare.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "Brain/Personality.hpp"
#include "Npc/Voice.hpp"
#include "Utils/Rng.hpp"

namespace PalSaber {
using namespace M;

namespace {
constexpr float kLoseAfter = 0.6f;
constexpr float kRepeatWindow = 45;
constexpr float kArmsIn = 0.35f, kArmsOut = 0.45f;

float Envelope(float t, float length, float in, float out) {
  if (t <= 0 || t >= length) return 0;
  return smoothstep(clamp01(std::min(t / in, (length - t) / out)));
}
float Sign(float v) { return v < 0 ? -1.0f : 1.0f; }

template <size_t N>
char const* Pick(char const* const (&lines)[N]) { return lines[Rng::RangeInt(0, (int)N - 1)]; }
}

const char* ToString(StareReactor::Kind k) {
  switch (k) {
    case StareReactor::Kind::None: return "none";
    case StareReactor::Kind::Tilt: return "tilt";
    case StareReactor::Kind::What: return "what";
    case StareReactor::Kind::Shy: return "shy";
    case StareReactor::Kind::Playful: return "playful";
  }
  return "?";
}

StareReactor::Kind StareReactor::RollStage(Actor const& a, int which) const {
  auto const& persona = CurrentPersonality();
  Mood const& m = a.Feel();
  float shy = persona.shyness;
  float awake = 0.45f + 0.55f * m.energy;
  bool grumpy = m.valence < 0.35f;
  auto fresh = [&](Kind k) { return (k == last || since[(int)k] < kRepeatWindow) ? 0.1f : 1.0f; };

  float p, w[5] = {0, 0, 0, 0, 0};
  if (which == 1) {
    p = std::clamp(0.3f + 0.25f * m.arousal + 0.15f * m.affection, 0.1f, 0.8f) * awake;
    w[(int)Kind::Tilt] = (1.0f + 0.5f * shy + 0.3f * (1 - m.arousal)) * persona.Weight("stare-tilt") * fresh(Kind::Tilt);
    w[(int)Kind::What] = std::max(0.05f, 0.35f + 0.9f * m.mischief + 0.3f * m.arousal + (grumpy ? 0.5f : 0) - 0.4f * shy) *
                         persona.Weight("stare-what") * fresh(Kind::What);
  } else {
    p = std::clamp(0.45f + 0.2f * m.affection + 0.15f * m.arousal, 0.2f, 0.85f) * awake;
    w[(int)Kind::Shy] = (0.25f + 1.3f * shy + 0.9f * std::max(0.0f, m.affection - 0.4f)) * persona.Weight("stare-shy") *
                        fresh(Kind::Shy);
    w[(int)Kind::Playful] = (0.15f + 1.1f * m.mischief + 0.4f * m.valence * m.arousal) * persona.Weight("stare-playful") *
                            fresh(Kind::Playful);
    w[(int)Kind::What] = whatThisStare ? 0 : (0.2f + (grumpy ? 0.6f : 0)) * persona.Weight("stare-what") * fresh(Kind::What);
  }
  if (!Rng::Chance(p)) return Kind::None;
  float total = 0;
  for (float x : w) total += x;
  if (total <= 0) return Kind::None;
  float r = Rng::Range(0, total);
  for (int k = 1; k < 5; k++) {
    if (r < w[k]) return (Kind)k;
    r -= w[k];
  }
  return Kind::None;
}

void StareReactor::Start(Actor& a, Gaze& gaze, class Face& face, Body* body, Kind k, Allow allow) {
  Mood& m = a.Feel();
  auto const& persona = CurrentPersonality();
  active = k;
  t = 0;
  armsOut = handToFace = turning = peeked = false;
  blush = 0;
  leanDeg = 0;
  since[(int)k] = 0;
  last = k;
  if (k == Kind::What) whatThisStare = true;

  V3 pos = a.Position();
  V3 toPlayer = flat(sub(a.PlayerHead(), pos));
  V3 bodyFwd = gaze.BodyForward();
  float playerSide = bodyFwd.x * toPlayer.z - bodyFwd.z * toPlayer.x;
  float away = playerSide > 0 ? 1.0f : -1.0f;
  bool hands = allow.gestures && body;
  clip = nullptr;
  auto play = [&](char const* state) {
    if (!allow.clips || !a.HasAnim(state)) return false;
    a.Once(state, 0.25f);
    clip = state;
    return true;
  };

  switch (k) {
    case Kind::Tilt: {
      length = Rng::Range(1.6f, 2.6f);
      side = Rng::Chance(0.5f) ? 1.0f : -1.0f;
      a.LookAtPlayer(length + 0.3f);
      a.HeadTilt(Rng::Range(-3.0f, 3.0f), side * Rng::Range(14.0f, 20.0f), length * 0.75f);
      a.Face(m.valence > 0.55f ? Expression::Joy : Expression::Relaxed, 0.3f, length);
      if (Rng::Chance(0.35f)) a.Say("hm?");
      break;
    }
    case Kind::What: {
      bool grumpy = m.valence < 0.35f;
      length = Rng::Range(2.1f, 2.8f);
      side = Rng::Chance(0.5f) ? 1.0f : -1.0f;
      do what = (What)Rng::RangeInt(0, 2);
      while (what == lastWhat);
      if (what == What::Shrug && !(hands && play("Shrug"))) what = lastWhat == What::Palms ? What::Closer : What::Palms;
      lastWhat = what;
      armsOut = hands && what != What::Shrug;
      bool closer = what == What::Closer;
      leanDeg = !allow.lean ? 0 : closer ? 13.0f : what == What::Palms ? 7.0f : 3.0f;
      a.LookAtPlayer(length + 0.4f);
      cocked = side * (closer ? Rng::Range(17.0f, 21.0f) : Rng::Range(13.0f, 17.0f));
      if (grumpy) {
        a.Face(Expression::HalfLidded, 0.6f, length);
        a.FacePart(FaceChannel::Brows, Expression::Angry, 0.5f, length);
        a.Say("what.");
      } else {
        a.Face(closer ? Expression::Joy : Expression::Surprised, closer ? 0.3f : 0.45f, length);
        a.FacePart(FaceChannel::Brows, Expression::Surprised, 1, length * 0.9f);
        a.FaceMicro(MicroKind::BrowFlash, 1);
        static char const* const lines[] = {"hm?", "hm? what is it?", "what?"};
        static char const* const closerLines[] = {"hmm? something on my face?", "hm~? what is it?"};
        a.Say(closer ? Pick(closerLines) : Pick(lines));
      }
      Voice::Play(Voice::Sound::Hm);
      break;
    }
    case Kind::Shy: {
      length = Rng::Range(2.6f, 4.0f);
      side = away;
      V3 dir = rot(euler(0, side * Rng::Range(35.0f, 60.0f), 0), bodyFwd);
      gaze.LookAway(add(add(gaze.HeadPosition(), dir), v3(0, -0.75f, 0)), length * 0.7f);
      bool bashful = Rng::Chance(0.65f) && play("Bashful");
      a.HeadTilt(Rng::Range(10.0f, 16.0f) * (bashful ? 0.5f : 1.0f),
                 -side * Rng::Range(5.0f, 9.0f), length * 0.7f);
      a.Face(m.valence < 0.3f ? Expression::Relaxed : Expression::Shy, m.valence < 0.3f ? 0.45f : 0.8f, length);
      if (face.HasBlush()) blush = std::min(1.0f, 0.55f + 0.4f * m.affection);
      if (hands && !bashful && Rng::Chance(0.35f + 0.4f * persona.shyness)) {
        handToFace = true;
        handRight = side > 0;
        handFrom = 0.15f;
        handTo = length * Rng::Range(0.6f, 0.75f);
      }
      if (allow.turn && Rng::Chance(0.3f + 0.3f * persona.shyness)) {
        turning = true;
        turnDeg = side * Rng::Range(18.0f, 28.0f);
      }
      static char const* const shyLines[] = {"d-don't stare...", "ehehe...", "..."};
      static char const* const lines[] = {"ehehe...", "...", "w-what?"};
      a.Say(persona.shyness > 0.5f ? Pick(shyLines) : Pick(lines));
      m.On(Feel::StaredAt, persona.mood);
      break;
    }
    case Kind::Playful: {
      length = Rng::Range(2.0f, 3.0f);
      side = Rng::Chance(0.5f) ? 1.0f : -1.0f;
      a.LookAtPlayer(length + 0.3f);
      a.HeadTilt(-2, side * 12, length * 0.6f);
      if (face.Has(Expression::Wink) && Rng::Chance(0.6f)) a.Face(Expression::Wink, 1, 1.2f);
      else a.Face(Expression::Joy, 0.85f, length);
      if (hands && Rng::Chance(0.45f)) {
        handToFace = true;
        handRight = Rng::Chance(0.6f);
        handFrom = 0.3f;
        handTo = std::min(length, 1.9f);
      }
      static char const* const lines[] = {"hehe~", "staring contest?", "what~?"};
      a.Say(Pick(lines));
      m.On(Feel::StareGame, persona.mood);
      break;
    }
    case Kind::None:
      break;
  }
  if (blush > 0) face.SetBlush(blush, 0.6f);
}

void StareReactor::Finish(Actor* a, Gaze* gaze, class Face& face, bool rested) {
  if (active == Kind::None) return;
  if (active == Kind::What && !rested) face.SetChannel(FaceChannel::Brows, Expression::Neutral, 0, 0.01f);
  active = Kind::None;
  clip = nullptr;
  armsOut = handToFace = turning = false;
  if (blush > 0) face.SetBlush(0, rested ? 1.5f : 0.6f);
  blush = 0;
  if (stage == 1) stage2At = std::max(stage2At, stare + Rng::Range(2.0f, 4.0f));
  if (a && gaze) {
    a->HeadTilt(0, 0, 0);
    a->Face(Expression::Neutral);
    gaze->LookAtPlayer(0);
  }
}

void StareReactor::Cancel(class Face& face) {
  Finish(nullptr, nullptr, face, false);
  stare = 0;
  stage = 0;
  lost = 99;
  forced = Kind::None;
  sessionReacted = whatThisStare = false;
  turnApplied = 0;
}

void StareReactor::UpdateArms(Body& body, Gaze& gaze, bool yield, float dt) {
  if (yield) armsOut = handToFace = false;
  float wantArms = armsOut ? Envelope(t, length, kArmsIn, kArmsOut) : 0;
  float wantHand = handToFace ? Envelope(t - handFrom, handTo - handFrom, 0.4f, 0.5f) : 0;
  float outRate = yield ? 25.0f : 8.0f;
  armWeightNow += (wantArms - armWeightNow) * damp(armsOut ? 30.0f : outRate, dt);
  handWeightNow += (wantHand - handWeightNow) * damp(handToFace ? 30.0f : outRate, dt);
  if (armWeightNow < 0.01f && handWeightNow < 0.01f) return;
  Q bodyRot = gaze.BodyRotation();
  V3 right = rot(bodyRot, v3(1, 0, 0)), fwd = rot(bodyRot, v3(0, 0, 1)), up = v3(0, 1, 0);
  if (armWeightNow >= 0.01f) {
    float lift = armsOut ? std::sin(PI * clamp01((t - 0.25f) / std::max(0.3f, length - 0.6f))) : 0;
    for (bool r : {false, true}) {
      V3 shoulder;
      if (!body.ShoulderPosition(r, shoulder)) continue;
      float s = r ? 1.0f : -1.0f;
      if (what == What::Closer && r != (side > 0)) continue;
      V3 target = add(shoulder, add(add(mul(right, s * 0.22f), mul(fwd, 0.25f)), mul(up, -0.27f + 0.06f * lift)));
      body.ApplyReach(r, target, armWeightNow);
      body.FacePalm(r, norm(add(up, mul(fwd, 0.25f))), norm(add(add(mul(fwd, 0.8f), mul(right, s * 0.6f)), mul(up, -0.1f))),
                    armWeightNow * armWeightNow);
      body.OpenHand(r, armWeightNow, 1);
    }
  }
  if (handWeightNow >= 0.01f && body.HeadPivot()) {
    V3 faceFwd = flat(rot(qmul(bodyRot, gaze.HeadLocal()), v3(0, 0, 1)));
    faceFwd = len(faceFwd) > 1e-3f ? norm(faceFwd) : flat(fwd);
    V3 faceRight = v3(faceFwd.z, 0, -faceFwd.x);
    float s = handRight ? 1.0f : -1.0f;
    float sideOff = active == Kind::Playful ? 0.02f : 0.045f;
    V3 target = add(body.HeadPivot()->get_position(),
                    add(add(mul(faceFwd, 0.15f), mul(up, -0.12f)), mul(faceRight, s * sideOff)));
    body.ApplyReach(handRight, target, handWeightNow);
  }
}

void StareReactor::Update(Actor& a, Gaze& gaze, class Face& face, Body* body, UnityEngine::Transform* self, bool watched,
                          Allow allow, float dt) {
  for (float& s : since) s += dt;
  quietLeft -= dt;

  if (watched) {
    lost = 0;
    if (allow.react && quietLeft <= 0) {
      if (stare == 0 && stage == 0) {
        float sleepy = 1 - a.Feel().energy;
        stage1At = Rng::Range(3.0f, 5.0f) * (1 + 0.3f * sleepy);
        stage2At = stage1At + Rng::Range(3.5f, 6.0f);
      }
      stare += dt;
    }
  } else {
    lost += dt;
    if (lost > kLoseAfter && (stare > 0 || stage > 0)) {
      if (sessionReacted) quietLeft = std::max(quietLeft, Rng::Range(25.0f, 60.0f));
      stare = 0;
      stage = 0;
      sessionReacted = whatThisStare = false;
    }
  }

  if (active != Kind::None) {
    if (!allow.react) {
      bool momentOver = !allow.moment;
      if (clip) a.StopOnce(clip);
      if (active == Kind::Shy) gaze.EndLookAway();
      Finish(momentOver ? &a : nullptr, momentOver ? &gaze : nullptr, face, false);
    } else {
      t += dt;
      if (turning) {
        if (!allow.turn || !self) {
          turning = false;
        } else {
          float want = turnDeg * Envelope(t, length, 0.5f, 0.8f);
          self->set_rotation(qmul(euler(0, want - turnApplied, 0), self->get_rotation()));
          turnApplied = want;
        }
      }
      if (active == Kind::Shy && !peeked && t > length * 0.7f) {
        peeked = true;
        if (clip) a.StopOnce(clip);
        gaze.LookAtPlayer(1.5f);
        a.Face(Expression::Joy, 0.55f, 1.6f);
      }
      if (t >= length) Finish(nullptr, nullptr, face, true);
    }
  } else if (allow.react) {
    if (forced != Kind::None) {
      Kind k = forced;
      forced = Kind::None;
      Start(a, gaze, face, body, k, allow);
    } else if (quietLeft <= 0 && stage < 2) {
      if (stage == 0 && stare >= stage1At) {
        stage = 1;
        Kind k = RollStage(a, 1);
        if (k != Kind::None) {
          sessionReacted = true;
          Start(a, gaze, face, body, k, allow);
        }
      } else if (stage == 1 && stare >= stage2At) {
        stage = 2;
        Kind k = RollStage(a, 2);
        if (k != Kind::None) {
          sessionReacted = true;
          Start(a, gaze, face, body, k, allow);
        }
      }
    }
  }

  if (!turning && turnApplied != 0) {
    if (allow.still && self) {
      float next = std::abs(turnApplied) < 0.3f ? 0 : turnApplied * (1 - damp(3.0f, dt));
      self->set_rotation(qmul(euler(0, next - turnApplied, 0), self->get_rotation()));
      turnApplied = next;
    } else if (!allow.still) {
      turnApplied = 0;
    }
  }

  float wantLean = active == Kind::What && allow.lean ? leanDeg * Envelope(t, length, 0.45f, 0.5f) : 0;
  leanNow = allow.animated ? leanNow + (wantLean - leanNow) * damp(12, dt) : 0;
  if (active == Kind::What && t < length * 0.8f) a.HeadTilt(-3 - 0.8f * leanNow, cocked, 0.15f);
  if (body && leanNow > 0.1f) body->ApplyBow(leanNow);
  if (body) UpdateArms(*body, gaze, !allow.arms, dt);
}

}
