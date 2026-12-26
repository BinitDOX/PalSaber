#include "Npc/Companion/State.hpp"

namespace PalSaber {

void CompanionState::UpdateAskedFive(float dt, V3 playerHead, V3 headPos, bool facingIt, bool const busy[2]) {
  FiveGesture::Hand in[2];
  askCool -= dt;
  auto p3 = [](V3 v) { return FiveGesture::P{v.x, v.y, v.z}; };
  for (auto& [p, node] : pat.Grips()) {
    int i = node == UnityEngine::XR::XRNode::LeftHand.value__ ? 0 : 1;
    auto c = PlayerHands::Get(i);
    if (!c) continue;
    Q r = c->get_transform()->get_rotation();
    V3 to = norm(sub(headPos, p));
    in[i].found = true, in[i].busy = busy[i], in[i].pos = p3(p), in[i].pointing = p3(rot(r, v3(0, 0, 1)));
    in[i].palm = dot(rot(r, norm(v3(i == 0 ? 0.85f : -0.85f, -0.45f, 0))), to);
    in[i].trigger = c->get_triggerValue();
  }
  int hand = askFive.Update(in, p3(playerHead), p3(headPos), dt);
  if (askedHand >= 0) {
    if (brain.CurrentId() == "high-five" || askCool > 1.2f)
      for (int i = 0; i < 2; i++)
        HighFive::Asking(i, i == askedHand, in[i].found ? v3(in[i].pos.x, in[i].pos.y, in[i].pos.z) : headPos,
                         i == askedHand || askFive.Raised(i) ? askFive.DownFor(i) : 9.0f);
    else askedHand = -1;
  }
  bothUpFor = HighFive::Up() && !SaberPlayDriver::ArmBusy() && askFive.Raised(0) && askFive.Raised(1) ? bothUpFor + dt : 0;
  if (bothUpFor > 0.12f && !HighFive::BothUp()) {
    HighFive::AddOther();
    Say("both? high ten!");
  }
  if (world.context != GameContext::Menu) return;
  for (int i = 0; i < 2; i++) {
    auto& l = askFive.Last(i);
    if ((askLog[i] -= dt) > 0 || !l.near || !facingIt) continue;
    askLog[i] = 2.5f;
  }
  if (hand < 0) return;
  if (askCool > 0 || HighFive::ArmBusy()) return askFive.Again(hand, 0.3f);
  if (!facingIt) {
    askFive.Again(hand, 0.3f);
    return;
  }
  Nudge("a raised hand");
  if (!NoticesYou(true)) {
    return askFive.Again(hand, 0.8f);
  }
  if (brain.CurrentId() == "nap") return askFive.Again(hand, 0.8f);
  if (auto why = CantAnswer()) return ((void)0);
  askedHand = hand;
  askCool = 2.5f;
  HighFive::Ask(hand);
  brain.ForceNext("high-five");
}

constexpr float kFiveRest = 10;
void CompanionState::UpdateQuickFive(float dt, V3 playerHead, V3 headPos, bool paused) {
  namespace Drv = SaberPlayDriver;
  if (dt <= 0) return;
  fiveCool -= dt, fiveLog -= dt;
  auto song = Song::Current();
  bool playing = world.context == GameContext::Song && song.active && !paused;
  int saber = -1, count = 0;
  bool otherBusy = false;
  for (int s = 0; s < 2; s++) {
    auto p = Drv::State(s);
    if (p == Drv::Phase::Playing) saber = s, count++;
    else otherBusy |= p != Drv::Phase::Idle && p != Drv::Phase::Failed;
  }
  if (otherBusy) count = 0;
  float calm = playing ? Song::TimeToNextNote(song.time) / std::max(0.5f, song.songSpeed) : 0;
  if (fiveTime >= 0) {
    fiveTime += dt;
    float strength, rest = kFiveRest;
    if (HighFive::TakeHit(strength)) {
      mood.On(Feel::QuickFive, CurrentPersonality().mood);
      mood.On(Feel::QuickFiveHard, CurrentPersonality().mood, strength);
      memory.affection = mood.affection;
      Face(Expression::Joy, 1, 2);
      face.Micro(MicroKind::BrowFlash, 1);
      Voice::Play(Voice::Sound::Five);
      Say(Rng::Chance(0.5f) ? "yay~" : "nice!");
    } else if (HighFive::Up() && playing && count == 1 && patWith < 0 && fiveTime < (fiveQuick ? 2.2f : 4.0f)) {
      return;
    } else if (HighFive::Up()) {
      if (patWith >= 0 || !playing || count != 1) rest = 1.2f;
      HighFive::Lower(0.25f);
    }
    fiveTime = -1;
    fiveCool = rest;
    return;
  }
  bool up = false, quick = false;
  bool seen[2] = {false, false};
  for (auto& [p, node] : pat.Grips()) {
    int i = node == UnityEngine::XR::XRNode::LeftHand.value__ ? 0 : 1;
    auto c = PlayerHands::Get(i);
    if (!playing || !c || patWith == i || patClaims[i] || !FreeHand::Free(i)) continue;
    seen[i] = true;
    V3 to = rot(c->get_transform()->get_rotation(), v3(0, 0, 1));
    up |= handUp[i].Update({p.x, p.y, p.z}, {to.x, to.y, to.z}, {playerHead.x, playerHead.y, playerHead.z},
                           {headPos.x, headPos.y, headPos.z}, dt);
    quick |= handUp[i].Quick();
    if ((handUpLog[i] -= dt) <= 0 && handUp[i].Tried()) {
      handUpLog[i] = 1.5f;
      auto& l = handUp[i].Last();
    }
  }
  for (int i = 0; i < 2; i++)
    if (!seen[i]) handUp[i].Reset();
  fiveQuick = !up && quick && calm >= kFastFive;
  if (!(up || fiveQuick)) return;
  if (fiveCool > 0) {
    if (fiveLog <= 0) ((void)0), fiveLog = 2;
    return;
  }
  char const* why = count != 1                                          ? "not playing with exactly one saber"
                    : patWith >= 0 || HighFive::ArmBusy()               ? "holding player's hands"
                    : HandOver::HasPending() || motion.Busy()           ? "hand-over or move active"
                                                                        : nullptr;
  if (why) {
    if (fiveLog <= 0) ((void)0), fiveLog = 2;
    return;
  }
  HighFive::Raise(!Drv::RightArm(saber), true);
  Face(Expression::Joy, 0.9f, 2.5f);
  if (calm > 1.5f) gaze.LookAtPlayer(std::min(1.5f, calm - 0.7f));
  Say("up here!");
  fiveTime = 0;
}

void CompanionState::OnWave(bool evenMoving) {
  if ((motion.Busy() && !evenMoving) || waveTime >= 0 || holdingWith >= 0) {
    return;
  }
  if (brain.CurrentId() == "meet") {
    gaze.LookAtPlayer(2);
    Face(Expression::Joy, 0.9f, 2);
    mood.On(Feel::WavedAt, personality);
    return;
  }
  auto const& persona = CurrentPersonality();
  float like = (0.55f + 0.35f * mood.affection + 0.2f * (mood.valence - 0.5f)) * persona.waveBack;
  if (!Rng::Chance(std::min(like, 0.98f))) {
    Face(Expression::HalfLidded, 0.6f, 1.5f);
    Say("...");
    return;
  }
  bool bashful = Rng::Chance(persona.shyness);
  waveTime = 0;
  waveLength = Rng::Range(1.4f, 2.4f) * (0.7f + 0.6f * mood.arousal) * (bashful ? 0.6f : 1.0f);
  gaze.LookAtPlayer(bashful ? 0.8f : waveLength + 0.5f);
  Face(bashful ? (Rng::Chance(0.6f) ? Expression::Shy : Expression::Relaxed) : Expression::Joy, (0.7f + 0.3f * mood.valence) * (bashful ? 0.7f : 1.0f),
       waveLength);
  if (!bashful && Rng::Chance(0.45f + 0.35f * mood.valence)) CloseEyes(waveLength * Rng::Range(0.55f, 0.75f));
  mood.On(Feel::WavedAt, personality);
  Say(bashful ? "h-hi..." : "hi!");
}

void CompanionState::UpdateBehind(float dt, V3 playerHead, V3 playerFwd, V3 headPos) {
  behindLog -= dt;
  V3 toHer = sub(headPos, playerHead);
  bool aside = std::abs(std::atan2(toHer.x, toHer.z)) > 25 * DEG;
  std::string cur = aside ? brain.CurrentId() : "";
  if (!aside || world.stayPut || world.posture != Posture::Standing || cur == "behind-you" || cur == "walk-past" || SaberPlayDriver::Active() || HandOver::Catching() || HandOver::HasPending()) {
    behind = {};
    return;
  }
  BehindGesture::Input in;
  in.head = playerHead, in.forward = playerFwd, in.her = headPos;
  PlayerHands::Update();
  for (int h : {0, 1}) {
    auto k = PlayerHands::Get(h);
    if (!k) continue;
    auto view = k->__cordl_internal_get__viewAnchorTransform();
    in.hands[h] = {true, k->get_position(), view ? V3(view->get_forward()) : V3(k->get_forward())};
  }
  if (behind.Update(in, dt)) {
    brain.ForceNext("behind-you");
  } else if (behind.Note() && behindLog <= 0) {
    behindLog = 5;
  }
}

void CompanionState::UpdatePauseIdle(bool paused, float pdt) {
  bool const playing = SaberPlayDriver::PlayPaused();
  bool can = paused && !motion.Busy() && motion.LieBlend() <= 0 && (!SaberPlayDriver::ArmBusy() || playing);
  struct Tell {
    CompanionState& s;
    bool playing;
    ~Tell() { SaberPlayDriver::PauseBodyIdle(playing && s.pauseIdle != nullptr); }
  } tell{*this, playing};
  if (pauseIdle && pauseBody != body.get()) pauseIdle = nullptr;
  if (!can) {
    if (pauseIdle) {
      body->PauseIdle(nullptr);
      pauseIdle = nullptr;
    }
    return;
  }
  pauseFor += pdt;
  if (!pauseIdle) {
    static char const* const kStand[] = {"Idle_Loop", "Idle_Female_Loop", "Idle_Happy_Loop"};
    char const* pick = nullptr;
    if (world.posture == Posture::Seated) pick = body->HasState("Sitting_Idle_Loop") ? "Sitting_Idle_Loop" : nullptr;
    else if (world.posture == Posture::Standing) {
      char const* options[3];
      int n = 0;
      for (auto k : kStand)
        if (body->HasState(k) && k != pauseLast && (k != kStand[2] || mood.valence > 0.4f)) options[n++] = k;
      pick = n ? options[Rng::RangeInt(0, n - 1)] : nullptr;
    }
    if (!pick) return;
    body->PauseIdle(pick);
    pauseIdle = pauseLast = pick;
    pauseBody = body.get();
    pauseFor = 0;
    pauseSound = Rng::Range(12, 25);
    pauseGlance = Rng::Range(1.5f, 3.5f);
    pauseWaved = playing || !Rng::Chance(0.3f * CurrentPersonality().waveBack);
    if (playing) {
      gaze.LookAtPlayer(Rng::Range(1.5f, 2.5f));
      Face(Expression::Surprised, Rng::Range(0.25f, 0.45f), 1.2f);
      bool said = Rng::Chance(0.65f) && Voice::Play(Voice::Sound::Hm);
      pauseGlance = Rng::Range(3, 5);
    } else {
      bool said = !SaberPlayDriver::ArmBusy() && Rng::Chance(0.45f) && Voice::Play(Voice::Sound::Hm);
    }
    return;
  }
  if (!pauseWaved && pauseFor > 4 && waveTime < 0 && holdingWith < 0 && !HighFive::ArmBusy() && gaze.MutualGaze()) {
    pauseWaved = true;
    waveTime = 0;
    waveLength = Rng::Range(0.9f, 1.4f);
    Face(Expression::Joy, 0.6f + 0.3f * mood.valence, 1.8f);
    return;
  }
  if ((pauseGlance -= pdt) > 0) return;
  pauseGlance = Rng::Range(3, 7);
  float r = Rng::Range(0, 1);
  if (r < 0.45f) {
    gaze.LookAtPlayer(Rng::Range(1.5f, 3));
    bool sound = pauseFor > pauseSound && Rng::Chance(0.5f) && Voice::Play(Rng::Chance(0.5f) ? Voice::Sound::Hum : Voice::Sound::Giggle);
    if (sound) pauseSound = pauseFor + Rng::Range(25, 50);
  } else if (r < 0.8f && body->Root()) {
    auto root = body->Root();
    float side = Rng::Chance(0.5f) ? 1.0f : -1.0f;
    V3 at = add(root->get_position(), rot(root->get_rotation(), v3(side * Rng::Range(0.8f, 2), Rng::Range(0.4f, 1.6f), Rng::Range(0.6f, 2))));
    gaze.LookAt(at, Rng::Range(1.2f, 2.5f));
  }
}

bool CompanionState::UpperBody(char const* s) {
  if (s && (!body || !body->HasUpper(s))) return false;
  if (s) upperClip = s;
  upperOn = s != nullptr;
  return true;
}

void CompanionState::UpdateWave(float dt) {
  if (HighFive::ArmBusy()) waveTime = -1;
  if (waveTime < 0 || !body) return;
  waveTime += dt;
  float t = waveTime / waveLength;
  if (t >= 1) {
    waveTime = -1;
    return;
  }
  float weight = smoothstep(std::min(t / 0.2f, (1 - t) / 0.25f));
  body->ApplyWave(std::min(1.0f, weight), waveTime * 2 * PI * 2.2f);
}
}
