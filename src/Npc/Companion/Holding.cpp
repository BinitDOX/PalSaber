#include "Core/PrivateLog.hpp"
#include "Npc/Companion/State.hpp"
#include "Npc/PlayerInput.hpp"

#include "Core/Rhythm.hpp"

namespace PalSaber {

bool CompanionState::UpdateHolding(float dt, std::vector<std::pair<V3, int>> const& hands) {
  using GlobalNamespace::OVRInput;
  hapticNear[0] = hapticNear[1] = -1;
  hapticTug = 0;
  hapticFake = false;
  if (!body || world.context == GameContext::Song) return false;
  V3 ctrlPos[2];
  bool ctrlFound[2] = {false, false}, fakeGrip[2] = {false, false}, faked[2] = {false, false};
  for (auto& [pos, node] : hands) {
    int i = node == UnityEngine::XR::XRNode::LeftHand.value__ ? 0 : 1;
    ctrlPos[i] = pos;
    ctrlFound[i] = true;
  }
  for (int i = 0; i < 2; i++) {
    bool grip = faked[i] ? fakeGrip[i] : ctrlFound[i] && PlayerInput::Grip(i);
    bool pressed = grip && !gripWas[i] && !Catch::Owns(i) && !Catch::ArmBusy();
    if (Holds(i) && faked[i]) hapticFake = true;
    if (!ctrlFound[i]) hapticNear[i] = 9;
    gripWas[i] = grip;
    if (holdingWith < 0 && pendingHold < 0 && patWith < 0 && !HighFive::ArmBusy() && !Catch::ArmBusy() && !Catch::Owns(i) && ctrlFound[i] && !faked[i] && Grabbable() && !motion.Lying() &&
        pointFresh <= 0 && !MenuLaser::PointersTaken())
      for (bool right : {true, false}) {
        V3 h;
        if (body->PalmPosition(right, h)) {
          float d = len(sub(ctrlPos[i], h));
          hapticNear[i] = hapticNear[i] < 0 ? d : std::min(hapticNear[i], d);
        }
      }
    if (holdingWith < 0 && pendingHold < 0 && patWith < 0 && !patClaims[i] && !HighFive::ArmBusy() && pressed && Grabbable() && !motion.Lying() &&
        pointFresh <= 0 && !MenuLaser::PointersTaken()) {
      for (bool right : {true, false}) {
        V3 h;
        if (body->PalmPosition(right, h) && len(sub(ctrlPos[i], h)) < 0.25f) {
          if (FloorSit::Active()) {
            FloorSit::AskUp("player reached for hand");
            Face(Expression::Joy, 0.5f, 1.5f);
            gaze.LookAtPlayer(1.5f);
          } else if (motion.CurrentPosture() == Posture::Seated) {
            pendingHold = i;
            pendingHoldRight = right;
            brain.Abort(*this);
            motion.StandUp();
            Face(Expression::Joy, 0.5f, 1.5f);
            gaze.LookAtPlayer(1.5f);
          } else {
            StartHolding(i, right);
          }
          break;
        }
      }
    }
    bool canSecond = holdingWith >= 0 && holdingWith != i && holdingSecond < 0 && ctrlFound[i] && !Catch::Owns(i) && !patClaims[i] && patWith < 0 &&
                     !HighFive::ArmBusy() && !MenuLaser::PointersTaken();
    V3 freePalm;
    if (canSecond && body->PalmPosition(!holdingRight, freePalm)) {
      float d = len(sub(ctrlPos[i], freePalm));
      if (!faked[i]) hapticNear[i] = d;
      if (pressed && d < HandHaptics::kGrabRange) StartSecond(i);
    }
    if (pendingHold == i && !grip) pendingHold = -1;
    if (holdingSecond == i && !grip) StopSecond(false);
    if (holdingWith == i && !grip) {
      if (holdingSecond >= 0) LetGoFirst();
      else StopHolding(false);
    }
  }
  if (pendingHold >= 0) {
    motion.Update(dt);
    if (motion.Busy() || motion.CurrentPosture() != Posture::Standing) return true;
    int c = pendingHold;
    pendingHold = -1;
    V3 h;
    if (body->PalmPosition(pendingHoldRight, h) && len(sub(ctrlPos[c], h)) < 0.45f) StartHolding(c, pendingHoldRight);
  }
  if (holdingWith < 0) {
    EaseOutHands(dt);
    return false;
  }

  holdTime += dt;
  auto shoulderOf = [&](bool right) {
    V3 sh;
    if (!body->ShoulderPosition(right, sh)) sh = add(self->get_position(), v3(0, 1.3f, 0));
    return sh;
  };
  if (holdingSecond >= 0 && len(sub(ctrlPos[holdingSecond], shoulderOf(secondRight))) > 1.3f) StopSecond(false);
  if (len(sub(ctrlPos[holdingWith], shoulderOf(holdingRight))) > 1.3f) {
    if (holdingSecond >= 0) LetGoFirst();
    else {
      StopHolding(false);
      EaseOutHands(dt);
      return false;
    }
  }
  if (holdingSecond >= 0) secondTime += dt;
  bothW = std::clamp(bothW + (holdingSecond >= 0 ? dt : -dt) / 0.4f, 0.0f, 1.0f);
  V3 target = ctrlPos[holdingWith];
  V3 shoulder = shoulderOf(holdingRight);
  float reach = 0.42f;
  V3 pull = flat(sub(target, shoulder));
  float excess = len(pull) - reach;
  float maxSpeed = grumpyHold ? 0.6f : 1.3f;
  float speed = excess > 0 ? std::min(maxSpeed, excess * 4.0f) : 0;
  hapticTug = std::clamp((excess * 4.0f - maxSpeed) / 1.5f, 0.0f, 1.0f);
  V3 p = self->get_position();
  V3 before = p;
  V3 step = speed > 0 ? mul(norm(pull), speed) : v3(0, 0, 0);
  V3 bothFace{0, 0, 0};
  float sw = smoothstep(bothW);
  if (sw > 0.001f) {
    if (holdingSecond >= 0) {
      V3 a = ctrlPos[holdingWith], b = ctrlPos[holdingSecond];
      V3 mid = flat(mul(add(a, b), 0.5f));
      V3 across = flat(sub(b, a)), fromYou = flat(sub(mid, flat(lastPlayerHead)));
      V3 out = len(across) > 0.05f ? norm(v3(-across.z, 0, across.x)) : len(fromYou) > 0.02f ? norm(fromYou) : bothOut;
      if (dot(out, fromYou) < 0) out = mul(out, -1);
      bothOut = out, bothWant = add(mid, mul(out, 0.28f));
    }
    V3 out = bothOut;
    V3 to = flat(sub(bothWant, p));
    float maxBoth = grumpyHold ? 0.6f : 1.4f, gain = grumpyHold ? 2.5f : 5.0f;
    V3 v = mul(to, gain);
    if (len(v) > maxBoth) v = mul(norm(v), maxBoth);
    if (len(to) < 0.04f) v = v3(0, 0, 0);
    bothVel = add(bothVel, mul(sub(v, bothVel), damp(8, dt)));
    step = add(mul(step, 1 - sw), mul(bothVel, sw));
    speed = len(step);
    float tugBoth = std::clamp((len(to) * gain - maxBoth) / 1.5f, 0.0f, 1.0f);
    hapticTug = hapticTug * (1 - sw) + tugBoth * sw;
    bothFace = mul(out, -1);
  } else {
    bothVel = v3(0, 0, 0);
  }
  p = add(p, mul(step, dt));
  float r = std::sqrt(p.x * p.x + p.z * p.z);
  if (r < 0.45f && r > 1e-3f) p = mul(p, 0.45f / r);
  if (!motion.Seats().empty()) p = SeatSpace::Slide(motion.Seats(), before, p, dt);
  self->set_position(p);
  holdSpeed += (speed - holdSpeed) * damp(6, dt);
  if (dt > 1e-4f) holdVel = add(holdVel, mul(sub(mul(flat(sub(p, before)), 1.0f / dt), holdVel), damp(5, dt)));
  V3 face = len(holdVel) > 0.12f ? holdVel : flat(sub(lastPlayerHead, p));
  if (sw > 0.001f) {
    V3 blend = add(mul(len(face) > 0.05f ? norm(face) : v3(0, 0, 0), 1 - sw), mul(bothFace, sw));
    face = len(blend) > 0.2f ? blend : bothFace;
  }
  if (len(face) > 0.05f) self->set_rotation(slerp(self->get_rotation(), look(face), damp(sw > 0.5f ? 6 : 4, dt)));
  bool walking = holdSpeed > 0.15f;
  if (walking != holdWalking) {
    holdWalking = walking;
    motion.Loop(walking && HasAnim("Walk_Loop") ? "Walk_Loop" : "Idle_Loop", 0.25f);
  }
  if (walking) body->SetSpeed(std::clamp(holdSpeed / body->WalkClipSpeed(), 0.4f, 1.6f));
  {
    V3 ahead = flat(rot(self->get_rotation(), v3(0, 0, 1)));
    float along = walking && len(ahead) > 0.1f ? dot(holdVel, norm(ahead)) / std::max(0.15f, len(holdVel)) : 1.0f;
    holdBack = along < (holdBack ? -0.35f : -0.5f);
    body->SetWalkForward(holdBack ? -1.0f : 1.0f);
  }
  body->ApplyReach(holdingRight, target, std::min(1.0f, holdTime / 0.3f));
  body->HandShape(holdingRight, Rps::Rock, 0.5f * std::min(1.0f, holdTime / 0.3f));
  reachAt[holdingRight] = target;
  easeOutW[holdingRight] = 0;
  if (holdingSecond >= 0) {
    body->ApplyReach(secondRight, ctrlPos[holdingSecond], std::min(1.0f, secondTime / 0.3f));
    body->HandShape(secondRight, Rps::Rock, 0.5f * std::min(1.0f, secondTime / 0.3f));
    reachAt[secondRight] = ctrlPos[holdingSecond];
    easeOutW[secondRight] = 0;
  }
  EaseOutHands(dt);
  if (grumpyHold && holdTime > pullFreeAt) StopHolding(true);
  if (Holds(holdingWith) && (faked[holdingWith] || (holdingSecond >= 0 && faked[holdingSecond]))) hapticFake = true;
  return holdingWith >= 0;
}

void CompanionState::StartHolding(int controller, bool right) {
  brain.Abort(*this);
  holdVel = v3(0, 0, 0);
  holdingWith = controller;
  holdingRight = right;
  holdingSecond = -1, bothW = 0, bothVel = v3(0, 0, 0), easeOutW[right] = 0;
  holdTime = 0;
  holdSpeed = 0;
  holdWalking = holdBack = false;
  resumeIn = 0;
  hasResume = motion.Heading(resumeTo, resumeSit);
  if (motion.PushingSeat()) ((void)0);
  if (hasResume) ((void)0);
  motion.Hold();
  motion.Loop("Idle_Loop", 0.25f);
  grumpyHold = mood.valence + 0.3f * (mood.affection - 0.5f) < 0.35f || Rng::Chance(0.1f + 0.3f * mood.mischief);
  pullFreeAt = Rng::Range(2.0f, 5.0f);
  if (grumpyHold) {
    Face(Expression::Angry, 0.6f, 2);
    Say("mou...");
  } else {
    Face(Expression::Joy, 0.8f, 3);
    gaze.LookAtPlayer(1.5f);
    Say(Rng::Chance(0.5f) ? "where are we going?" : "hehe");
    mood.On(Feel::LedByHand, personality);
  }
}

void CompanionState::EaseOutHands(float dt) {
  for (int h = 0; h < 2; ++h) {
    if (easeOutW[h] <= 0) continue;
    bool busy = (holdingWith >= 0 && holdingRight == (h == 1)) || (holdingSecond >= 0 && secondRight == (h == 1)) || HighFive::ArmBusy() || Catch::ArmBusy() ||
                patWith >= 0;
    if (busy || !body) {
      easeOutW[h] = 0;
      continue;
    }
    easeOutW[h] = std::max(0.0f, easeOutW[h] - dt / (easeOutQuick ? 0.25f : 0.45f));
    body->ApplyReach(h == 1, reachAt[h], smoothstep(easeOutW[h]));
  }
  if (easeOutW[0] <= 0 && easeOutW[1] <= 0) easeOutQuick = false;
}

void CompanionState::StartSecond(int controller) {
  holdingSecond = controller, secondRight = !holdingRight, secondTime = 0;
  if (!grumpyHold) {
    Face(Expression::Joy, 0.7f, 2);
    gaze.LookAtPlayer(2);
    if (Rng::Chance(0.4f)) Say(Rng::Chance(0.5f) ? "both hands? hehe" : "like dancing~");
  }
}

void CompanionState::StopSecond(bool pulledFree) {
  if (holdingSecond < 0) return;
  if (!hapticFake) HandHaptics::Release(holdingSecond, pulledFree);
  easeOutW[secondRight] = std::min(1.0f, secondTime / 0.3f);
  holdingSecond = -1;
}

void CompanionState::LetGoFirst() {
  if (!hapticFake) HandHaptics::Release(holdingWith, false);
  easeOutW[holdingRight] = std::min(1.0f, holdTime / 0.3f);
  holdingWith = holdingSecond, holdingRight = secondRight, holdingSecond = -1;
  holdTime = std::max(holdTime, secondTime);
}

void CompanionState::StopHolding(bool pulledFree) {
  StopSecond(pulledFree);
  if (!hapticFake) HandHaptics::Release(holdingWith, pulledFree);
  if (holdingWith >= 0) easeOutW[holdingRight] = std::min(1.0f, holdTime / 0.3f);
  easeOutQuick = pulledFree;
  holdingWith = -1;
  bothW = 0;
  body->SetSpeed(1);
  motion.PlaceStanding({self->get_position(), self->get_eulerAngles().y});
  world.sinceLastMove = 0;
  if (pulledFree) {
    mood.On(Feel::PulledFree, personality);
    Face(Expression::Angry, 0.9f, 2.5f);
    Say("hmph!");
    if (!hasResume) brain.ForceNext("wander");
  } else {
    mood.On(Feel::WalkedTogether, personality);
    if (!grumpyHold) {
      Face(Expression::Joy, 0.6f, 1.5f);
      gaze.LookAtPlayer(2);
    }
  }
  if (hasResume) {
    resumeIn = Rng::Range(1.5f, 3.5f);
    resumeContext = world.context;
    if (!pulledFree) Face(Rng::Chance(0.5f) ? Expression::Shy : Expression::Relaxed, 0.6f, resumeIn);
    gaze.LookAtPlayer(resumeIn * 0.8f);
  }
}

bool CompanionState::UpdateResume(float dt) {
  if (resumeIn <= 0) return false;
  if (brain.HasForced() || motion.Busy() || world.context != resumeContext) {
    resumeIn = 0, hasResume = false;
    return false;
  }
  if ((resumeIn -= dt) > 0) return true;
  resumeIn = 0, hasResume = false;
  if (KeepsPlaySpot("resuming previous walk")) return false;
  if (resumeSit && StaysUp("the seat")) return false;
  if (resumeSit) motion.WalkToSeat(resumeTo);
  else motion.WalkTo(resumeTo);
  world.sinceLastMove = 0;
  return false;
}

void CompanionState::UpdateWorld(float dt) {
  world.context = Context::Current();
  world.posture = motion.CurrentPosture();
  if (world.posture != lastPosture) world.sinceLastMove = 0;
  lastPosture = world.posture;
  world.busyMoving = motion.Busy();
  hourTimer -= dt;
  if (hourTimer <= 0) {
    hourTimer = 30;
    world.hour = LocalHour();
    if (world.context == GameContext::Menu) Dress();
  }
  world.nightFactor = Rhythm::NightNow(world.hour);
  world.beingWatched = gaze.BeingWatched();
  world.sinceLookedAt = world.beingWatched ? 0 : world.sinceLookedAt + dt;
  {
    float was = world.watchedFor;
    world.watchedFor = world.beingWatched ? world.watchedFor + dt : 0;
    if (world.context == GameContext::Menu && was < 0.9f && world.watchedFor >= 0.9f) brain.Wake();
  }
  world.sinceLastMove += dt;
  world.sinceNudge += dt;
  if (world.context == GameContext::Song) {
    auto song = Song::Current();
    world.musicPlaying = song.active && !song.paused;
    world.bpm = song.bpm;
    world.beat = song.beat;
    world.calmAhead = song.active ? Song::TimeToNextNote(song.time) : 0;
    world.densityAhead = song.active ? Song::Density(song.time, song.time + 4) : 0;
    world.stayPut = song.multiplayer || song.replay || song.rotating || song.customGeometry;
    bool looked = spotAge < 1;
    spotAge += dt;
    if (looked && spotAge >= 1) {
      SpectatorSpot::Look(self);
      V3 at = flat(Position());
      spotBad = len(at) < 1.9f || at.z < 0.2f || !SpectatorSpot::Good(Position());
    }
    if (song.active && !song.paused && !song.kindPending && (spotBad || spotWide != song.customGeometry) && spotAge < 8 && !motion.Busy() &&
        !SoloShow::Performing() &&
        HandOver::InHerHand() < 0 &&
        !KeepsPlaySpot("spot check: too near player")) {
      spotBad = false;
      spotWide = song.customGeometry;
      motion.SetMinRadius(2.0f);
      motion.WalkTo(SpectatorSpot::Pick(Position().x < 0 ? -1.0f : 1.0f));
    }
  } else {
    auto music = Music::Current();
    world.musicPlaying = music.preview;
    world.bpm = music.bpm;
    world.beat = music.beat;
    world.calmAhead = 999;
    world.densityAhead = 0;
    world.stayPut = false;
  }
  world.sinceSongEnded += dt;
  reactCooldown -= dt;
  recentMisses = std::max(0.0f, recentMisses - dt * 0.8f);
}

void CompanionState::UpdateFace(float dt) {
  faceTimer -= dt;
  float ease = 1.5f;
  if (faceHeld && faceTimer <= 0) {
    faceHeld = false;
    moodFaceTimer = 0;
    ease = 1.0f, restSet = false;
  }
  moodFaceTimer -= dt;
  if (!faceHeld && moodFaceTimer <= 0) {
    moodFaceTimer = 1.5f;
    restPose = RestLook::PoseOf(mood, restPose);
    auto look = RestLook::FaceFor(mood, world.nightFactor, restPose);
    if (!restSet || look.e != restLook.e || std::abs(look.weight - restLook.weight) > 0.06f) {
      face.SetRest(look.e, look.weight, ease);
      restLook = look, restSet = true;
    }
  }
  FaceInput fi;
  fi.valence = mood.valence;
  fi.arousal = mood.arousal;
  fi.energy = mood.energy;
  fi.affection = mood.affection;
  fi.mischief = mood.mischief;
  fi.nightFactor = world.nightFactor;
  fi.mutualGaze = gaze.MutualGaze();
  fi.lookTarget = gaze.LookTarget();
  fi.lookingAtPlayer = gaze.LookingAtPlayer();
  fi.playerHead = lastPlayerHead;
  fi.headFrame = qmul(gaze.BodyRotation(), gaze.HeadLocal());
  fi.hasHeadFrame = true;
  face.Update(dt, fi);
}

void CompanionState::OnPat(bool again) {
  auto const& persona = CurrentPersonality();
  mood.On(Feel::Patted, personality, persona.patJoy);
  if (!again) memory.pats++, Nudge("a pat");
  Catch::Forgive();
  memory.affection = mood.affection;
  float r = Rng::Range(0, 1);
  if (mood.valence < 0.3f && r < 0.4f) {
    Face(Expression::Angry, 0.7f, 2);
    PatLook(2.5f);
    Say("hmph");
  } else if (Rng::Chance(persona.shyness)) {
    bool shy = Rng::Chance(0.7f);
    Face(shy ? Expression::Shy : Expression::Joy, shy ? 0.85f : 0.55f, 2.5f);
    if (!PlayingNow()) HeadTilt(14, 6, 1.6f);
    Say("ehehe...");
  } else {
    if (r < 0.15f && face.Has(Expression::Wink)) Face(Expression::Wink, 1, 1.5f);
    else Face(Expression::Joy, 1, 2.5f);
    PatLook(2.5f);
    Say(mood.valence < 0.3f ? "hmph" : "hehe");
  }
}

bool CompanionState::FacesPlayer() const {
  if (!self) return false;
  V3 to = flat(sub(lastPlayerHead, self->get_position()));
  return len(to) < 0.05f || dot(norm(to), norm(flat(rot(self->get_rotation(), v3(0, 0, 1))))) > 0.5f;
}
}
