#include "Npc/Motor.hpp"

#include "Utils/Rng.hpp"

namespace PalSaber {
using namespace M;

void Gaze::Enter(Mode m, Input const& in) {
  mode = m;
  idling = false;
  backInReach = -1;
  shifted = true;
  switch (m) {
    case Mode::Player:
      modeTimer = Rng::Range(2.0f, 7.0f);
      break;
    case Mode::Glance: {
      modeTimer = Rng::Range(0.8f, 2.6f);
      V3 fwd = rot(in.bodyRotation, v3(0, 0, 1));
      V3 right = rot(in.bodyRotation, v3(1, 0, 0));
      float r = Rng::Range(0, 1);
      if (r < 0.35f) glancePoint = v3(Rng::Range(-1.0f, 1.0f), Rng::Range(1.2f, 2.0f), 3.0f);
      else if (r < 0.6f) glancePoint = add(in.headPosition, add(mul(fwd, 1.2f), v3(0, -1.0f, 0)));
      else if (r < 0.9f)
        glancePoint = add(in.headPosition, add(mul(fwd, 1.5f), mul(right, Rng::Range(-1.5f, 1.5f))));
      else glancePoint = add(in.headPosition, add(mul(fwd, 1.0f), v3(0, 1.2f, 0)));
      break;
    }
    case Mode::Shy:
      modeTimer = Rng::Range(0.6f, 1.2f);
      shyRest = modeTimer + Rng::Range(4.0f, 8.0f);
      glancePoint = add(in.headPosition, add(mul(rot(in.bodyRotation, v3(0, 0, 1)), 1.0f), v3(Rng::Range(-0.5f, 0.5f), -0.8f, 0)));
      break;
  }
}

float Gaze::PlayerYaw(Input const& in) const {
  V3 local = rot(inv(in.bodyRotation), sub(in.playerHead, in.headPosition));
  return std::abs(std::atan2(local.x, local.z) * RAD);
}

void Gaze::IdleAhead(Input const& in) {
  Enter(Mode::Glance, in);
  idling = true;
  modeTimer = Rng::Range(2.0f, 5.0f);
  V3 fwd = rot(in.bodyRotation, v3(0, 0, 1)), right = rot(in.bodyRotation, v3(1, 0, 0));
  V3 hf = rot(current, v3(0, 0, 1));
  float side = clamp(std::atan2(hf.x, hf.z) * RAD / maxYaw, -1.0f, 1.0f) * 0.6f + Rng::Jitter(0.4f);
  glancePoint = add(in.headPosition, add(add(mul(fwd, 1.6f), mul(right, side)), v3(0, Rng::Range(-0.6f, 0.1f), 0)));
}

std::string Gaze::Describe() const {
  char out[200];
  V3 f = rot(current, v3(0, 0, 1));
  int n = snprintf(out, sizeof out, "head %.0f deg %s, %.0f deg %s; ", std::abs(std::atan2(f.x, f.z) * RAD), f.x < 0 ? "left" : "right",
                   std::abs(std::asin(std::clamp(f.y, -1.0f, 1.0f)) * RAD), f.y < 0 ? "down" : "up");
  if (overrideTimer > 0)
    n += snprintf(out + n, sizeof out - n, "%s (%.1f, %.1f, %.1f) %.1f s more", awayPinned ? "looking away at" : "a look at",
                  overrideTarget.x, overrideTarget.y, overrideTarget.z, overrideTimer);
  else if (playerHold > 0) n += snprintf(out + n, sizeof out - n, "player (held %.1f s more)", playerHold);
  else n += snprintf(out + n, sizeof out - n, "%s", mode == Mode::Shy ? "shy" : mode == Mode::Glance ? (idling ? "glancing ahead, player out of reach" : "glancing") : "player");
  if (reachSide != 0) snprintf(out + n, sizeof out - n, "; player out of reach %.1f s", outOfRange);
  return out;
}

Q Gaze::Update(Input const& in) {
  shifted = false;
  Q prevBody = lastIn.bodyRotation;
  lastIn = in;
  float dt = in.dt;
  if (!init) {
    init = true;
    current = euler(0, 0, 0);
    Enter(Mode::Player, in);
    shifted = false;
  } else {
    Q delta = qmul(inv(in.bodyRotation), prevBody);
    V3 df = rot(delta, v3(0, 0, 1));
    float turned = std::atan2(df.x, df.z) * RAD;
    if (std::abs(turned) > 0.01f && std::abs(turned) < 45.0f && bodyTarget <= 0) {
      current = qmul(delta, current);
      V3 cf = rot(current, v3(0, 0, 1));
      float cy = std::atan2(cf.x, cf.z) * RAD, lim = maxYaw + 5.0f;
      if (std::abs(cy) > lim) current = qmul(euler(0, (cy > 0 ? lim : -lim) - cy, 0), current);
      yawCmd = clamp(yawCmd + turned, -maxYaw, maxYaw);
      yawExt = clamp(yawExt + turned, -maxYaw, maxYaw);
    }
  }
  bodyTarget -= dt;

  V3 toUs = norm(sub(in.headPosition, in.playerHead));
  bool beingWatched = dot(norm(in.playerForward), toUs) > std::cos(15.0f * DEG);
  bool gazeJustMet = beingWatched && mutualTime <= 0.8f && mutualTime + dt > 0.8f;
  mutualTime = beingWatched ? mutualTime + dt : 0;
  notWatchedTime = beingWatched ? 0 : notWatchedTime + dt;

  modeTimer -= dt;
  switch (mode) {
    case Mode::Player:
      if (MutualGaze() && !curiousDone) {
        curiousDone = true;
        tiltTarget = Rng::Chance(0.5f) ? 12.0f : -12.0f;
        tiltTimer = Rng::Range(1.2f, 2.2f);
        modeTimer = std::max(modeTimer, 2.5f);
      }
      if (mutualTime > 3.0f && shyRest <= 0 && Rng::Chance(0.35f * dt)) Enter(Mode::Shy, in);
      else if (modeTimer <= 0) {
        if (!beingWatched && Rng::Chance(0.55f)) Enter(Mode::Glance, in);
        else modeTimer = Rng::Range(1.5f, 5.0f);
      }
      break;
    case Mode::Glance:
      if (idling) {
        if (PlayerYaw(in) < maxYaw - 10.0f) {
          if (backInReach < 0) backInReach = Rng::Range(0.15f, 0.5f);
          else if ((backInReach -= dt) <= 0) Enter(Mode::Player, in);
        } else {
          backInReach = -1;
          if (modeTimer <= 0) IdleAhead(in);
        }
        break;
      }
      if (gazeJustMet && Rng::Chance(0.6f)) Enter(Mode::Player, in);
      else if (modeTimer <= 0) Enter(Mode::Player, in);
      break;
    case Mode::Shy:
      if (modeTimer <= 0) Enter(Mode::Player, in);
      break;
  }
  shyRest -= dt;
  if (notWatchedTime > 1.5f) curiousDone = false;

  saccadeTimer -= dt;
  if (saccadeTimer <= 0) {
    saccadeTimer = Rng::Range(0.25f, 1.2f);
    saccadeYaw = Rng::Jitter(0.6f);
    saccadePitch = Rng::Jitter(0.4f);
  }
  tiltTimer -= dt;
  if (tiltTimer <= 0) tiltTarget = 0;
  tilt += (tiltTarget - tilt) * damp(3.0f, dt);

  overrideTimer -= dt;
  playerHold -= dt;
  if (playerHold > 0 && mode != Mode::Player) Enter(Mode::Player, in);
  V3 target = mode == Mode::Player ? in.playerHead : glancePoint;
  if (overrideTimer > 0 && playerHold <= 0) target = overrideTarget;
  lookTarget = target;
  lookAtPlayer = mode == Mode::Player && !(overrideTimer > 0 && playerHold <= 0);
  V3 local = rot(inv(in.bodyRotation), sub(target, in.headPosition));
  float rawYaw = std::atan2(local.x, local.z) * RAD;
  float pitch = -std::atan2(local.y, std::sqrt(local.x * local.x + local.z * local.z)) * RAD;
  clock += dt;

  constexpr float kSeamZone = 130.0f;
  V3 hf = rot(current, v3(0, 0, 1));
  float headYaw = std::atan2(hf.x, hf.z) * RAD;
  float yaw = rawYaw;
  if (std::abs(rawYaw) > maxYaw) {
    float side = rawYaw > 0 ? 1.0f : -1.0f;
    if (std::abs(rawYaw) > kSeamZone) {
      if (reachSide != 0) side = (float)reachSide;
      else if (std::abs(headYaw) > 10.0f) side = headYaw > 0 ? 1.0f : -1.0f;
    }
    reachSide = side > 0 ? 1 : -1;
    yaw = side * maxYaw;
    outOfRange += dt;
  } else {
    outOfRange = 0;
    if (std::abs(rawYaw) < maxYaw - 15.0f) reachSide = 0;
    else reachSide = rawYaw > 0 ? 1 : -1;
  }
  if (mode == Mode::Player && playerHold <= 0 && overrideTimer <= 0 && outOfRange > 1.2f &&
      std::abs(rawYaw) > maxYaw + 20.0f) {
    IdleAhead(in);
    outOfRange = 0;
  }
  yaw += saccadeYaw;

  constexpr float kReverseMin = 6.0f;
  bool lookingAway = awayPinned && overrideTimer > 0;
  int dir = 0;
  auto advance = [&] {
    float step = std::abs(yaw - yawExt);
    if (step > kReverseMin && clock - extAt > 0.4) prevReverse = lastReverse, lastReverse = clock;
    if (step > 3.0f) extAt = clock;
    yawExt = yaw;
  };
  if (yawDir == 0) {
    if (std::abs(yaw - yawExt) > kReverseMin) yawDir = yaw > yawExt ? 1 : -1, advance();
  } else if (yawDir > 0) {
    if (yaw >= yawExt) advance();
    else if (yawExt - yaw > kReverseMin) dir = -1;
  } else {
    if (yaw <= yawExt) advance();
    else if (yaw - yawExt > kReverseMin) dir = 1;
  }
  if (dir != 0) {
    bool wait = clock - lastReverse < 0.5 || clock - prevReverse < 1.4;
    if (!lookingAway && wait) {
      yaw = yawCmd;
    } else {
      prevReverse = lastReverse, lastReverse = clock;
      yawDir = dir;
      yawExt = yaw;
      extAt = clock;
    }
  }
  yawCmd = yaw;
  pitch = clamp(pitch + saccadePitch, -maxPitch, maxPitch);

  {
    constexpr float kPitchReverseMin = 4.0f;
    int pdir = 0;
    auto advance = [&] {
      float step = std::abs(pitch - pitchExt);
      if (step > kPitchReverseMin && clock - pitchExtAt > 0.4) pitchPrev = pitchLast, pitchLast = clock;
      if (step > 2.0f) pitchExtAt = clock;
      pitchExt = pitch;
    };
    if (pitchDir == 0) {
      if (std::abs(pitch - pitchExt) > kPitchReverseMin) pitchDir = pitch > pitchExt ? 1 : -1, advance();
    } else if (pitchDir > 0) {
      if (pitch >= pitchExt) advance();
      else if (pitchExt - pitch > kPitchReverseMin) pdir = -1;
    } else {
      if (pitch <= pitchExt) advance();
      else if (pitch - pitchExt > kPitchReverseMin) pdir = 1;
    }
    if (pdir != 0) {
      bool wait = clock - pitchLast < 0.5 || clock - pitchPrev < 1.4;
      if (!lookingAway && wait) {
        pitch = pitchCmd;
      } else {
        pitchPrev = pitchLast, pitchLast = clock;
        pitchDir = pdir;
        pitchExt = pitch;
        pitchExtAt = clock;
      }
    }
    pitchCmd = pitch;
  }

  Q desired = euler(pitch, yaw, tilt);
  current = slerp(current, desired, damp(mode == Mode::Player ? 3.5f : 3.0f, dt));

  if (shakeLeft > 0 || shakeEnv > 0.001f) {
    shakeLeft = std::max(0.0f, shakeLeft - dt);
    shakeT += dt;
    float want = shakeLeft > 0 ? std::min(1.0f, shakeT / 0.2f) * clamp01(shakeLeft / 0.2f) : 0.0f;
    shakeEnv += (want - shakeEnv) * damp(25.0f, dt);
    V3 hf2 = rot(current, v3(0, 0, 1));
    float headNow = std::max(std::abs(yawCmd), std::abs(std::atan2(hf2.x, hf2.z) * RAD));
    float amp = clamp(maxYaw + 8.0f - headNow, 5.0f, 16.0f);
    return qmul(current, euler(0, amp * shakeEnv * std::sin(2 * PI * 3.0f * shakeT), 0));
  }
  return current;
}

float Blinker::Update(float dt) {
  constexpr float kBlink = 0.14f;
  if (phase < 0) {
    timer -= dt;
    if (timer <= 0) {
      phase = 0;
      doubleBlink = secondOfDouble ? false : Rng::Chance(0.15f);
      secondOfDouble = false;
    }
    return 0;
  }
  phase += dt;
  float t = phase / kBlink;
  if (t >= 1) {
    if (doubleBlink) {
      doubleBlink = false;
      secondOfDouble = true;
      phase = -1;
      timer = 0.08f;
      return 0;
    }
    phase = -1;
    timer = Rng::Range(1.8f, 6.0f);
    return 0;
  }
  return t < 0.4f ? M::smoothstep(t / 0.4f) : 1.0f - M::smoothstep((t - 0.4f) / 0.6f);
}

float Breath::Update(float dt) {
  wanderTimer -= dt;
  if (wanderTimer <= 0) {
    wanderTimer = Rng::Range(3, 8);
    wander = Rng::Jitter(0.05f);
  }
  phase += (rateHz + wander) * dt * 2 * PI;
  if (phase > 2 * PI) phase -= 2 * PI;
  return std::sin(phase);
}
}
