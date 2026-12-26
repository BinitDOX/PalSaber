#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Brain/Intention.hpp"
#include "Npc/PlayerInput.hpp"
#include "Brain/SongShow.hpp"
#include "Brain/SongEndHandBack.hpp"
#include "Brain/Tired.hpp"
#include "Brain/Personality.hpp"
#include "Config.hpp"
#include "Npc/FullBow.hpp"
#include "Core/Context.hpp"
#include "Core/LevelPicker.hpp"
#include "Core/ScoreGuard.hpp"
#include "Core/Song.hpp"
#include "GlobalNamespace/OVRInput.hpp"
#include "GlobalNamespace/VRController.hpp"
#include "Npc/Companion.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/Confetti.hpp"
#include "Npc/FreeHand.hpp"
#include "Brain/ToYou.hpp"
#include "Npc/Catch.hpp"
#include "Npc/FloorSit.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/MenuHandles.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/PlayerHands.hpp"
#include "Npc/SaberControl.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Npc/SoloShow.hpp"
#include "Npc/SongEndSpot.hpp"
#include "Npc/SaberGesture.hpp"
#include "Npc/SpectatorSpot.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Rng.hpp"
#include "Core/SongName.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
namespace Drv = SaberPlayDriver;
using GlobalNamespace::OVRInput;

bool hers = false;
bool placedBeside = false;
bool played = false;
float hersSince = 0;
bool doneHere = false;
float offeredAt = -1e9f;
float lastNo = -1e9f;
bool lastNoTired = false;
bool grudgingYes = false;
float lastAsked = -1e9f;
bool givesNow = false;
bool performing = false;
bool fullCombo = false;

constexpr float kAskEvery = 900;
constexpr float kAskWaits = 9;
constexpr float kNoLasts = 30;
constexpr float kCountdown = 4;
constexpr float kWalkOn = 2.0f;
constexpr float kTakeBack = 0.40f;
constexpr float kHandBack = 1.9f;
constexpr float kWalkUpFrom = 3.2f;
constexpr float kHandTo = 0.75f;
constexpr float kInPlace = 0.35f;

float Clock() { return UnityEngine::Time::get_realtimeSinceStartup(); }

std::string Never() {
  auto& c = getPluginConfig();
  if (!c.Enabled.GetValue() || !c.InSong.GetValue()) return "not present in songs (settings)";
  return "";
}

void PalmsUp(Actor& a, float weight) {
  V3 you = a.PlayerHead(), here = a.Position(), to = norm(flat(sub(you, here))), across = v3(to.z, 0, -to.x);
  for (bool right : {true, false}) {
    V3 at = add(add(add(here, v3(0, 1.0f, 0)), mul(to, 0.45f)), mul(across, right ? 0.16f : -0.16f));
    if (MenuHandles::InHerHandOn(right) < 0) a.HoldOutHand(right, at, weight);
  }
}
void Given() {
  hers = true, played = doneHere = false, hersSince = Clock();
  ScoreGuard::HerRun();
}

bool HeldOut(Actor const& a, float reach) {
  V3 head = a.PlayerHead(), her = a.Position(), to = flat(sub(her, head));
  if (len(to) > 2.8f || len(to) < 0.4f) return false;
  to = norm(to);
  V3 at[2];
  for (int i : {0, 1}) {
    auto k = PlayerHands::Get(i);
    if (!k) return false;
    at[i] = k->get_position();
    V3 d = sub(at[i], head);
    if (dot(flat(d), to) < reach || d.y > -0.05f || d.y < -0.65f) return false;
  }
  float apart = len(sub(at[0], at[1]));
  return apart > 0.08f && apart < 0.75f;
}

bool UiFree() {
  return (LevelPicker::InMainMenu() || LevelPicker::SoloOpen()) && !MenuLaser::ModalOpen() && !LevelPicker::Busy();
}
char const* UiBusyWhy() {
  return LevelPicker::Busy()          ? "a song being picked"
         : MenuLaser::ModalOpen()     ? "a window open"
         : LevelPicker::ResultsOpen() ? "the results screen"
                                      : "not in the main menu or Solo";
}
constexpr float kUiWait = 6;

class SoloAsk : public Intention {
 public:
  char const* Id() const override { return "solo-ask"; }

  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving || w.posture != Posture::Standing || hers) return 0;
    if (Clock() - lastAsked < kAskEvery || w.sinceSongEnded < 30) return 0;
    auto const& m = a.Feel();
    if (m.affection < 0.3f) return 0;
    float u = 0.35f * m.play + 0.1f * m.arousal - 0.12f - 0.3f * Tiredness(m.energy);
    if (u <= 0 || HandOver::Claimed() || !Never().empty() || MenuLaser::SincePlayerInput() < 20) return 0;
    return UiFree() ? u : 0;
  }

  void Begin(Actor& a) override {
    beganAt = Clock();
    answering = Clock() - offeredAt < 2, offeredAt = -1e9f;
    bool now = std::exchange(givesNow, false);
    started = false, taken = false;
    picks.clear(), next = 0, result.reset();
    cancelBase = LevelPicker::CancelCount();
    MenuLaser::CancelPressed();
    if (a.Now().context != GameContext::Menu) return Enter(Step::Finish, 0.3f);
    if (!UiFree()) {
      if (!now && !answering) return Enter(Step::Finish, 0.3f);
      waitGiven = now, pressedContinue = false;
      return Enter(Step::Wait);
    }
    if (now) return Take(a);
    if (answering) return Answer(a);
    lastAsked = beganAt;
    a.Say("can I...?");
    a.Face(Expression::Shy, 0.7f, 2);
    V3 you = a.PlayerHead(), out = norm(flat(sub(a.Position(), you)));
    if (a.Now().posture != Posture::Standing) return Enter(Step::Finish, 0.3f);
    float side = out.x < 0 ? -1.0f : 1.0f;
    V3 spot = v3(you.x + side * 0.75f, 0, you.z + 0.55f);
    a.WalkTo(spot, std::atan2(you.x - spot.x, you.z - spot.z) * RAD);
    Enter(Step::Walk);
  }

  Status Tick(Actor& a, float dt) override {
    t += dt;
    bool grabbed = taken && (MenuHandles::TakenBack(0) || MenuHandles::TakenBack(1));
    bool cancel = MenuLaser::CancelPressed() || LevelPicker::CancelCount() != cancelBase || grabbed;
    if (cancel && (taken || step_ == Step::Yes) && !started && step_ != Step::Finish) {
      Undo();
      a.Face(Expression::Sad, 0.6f, 2);
      a.Say("aww, okay");
      Enter(Step::Finish, 1.5f);
    }
    switch (step_) {
      case Step::Wait:
        if (a.Now().context != GameContext::Menu) return Enter(Step::Finish, 0.3f), Status::Running;
        if (UiFree()) {
          if (waitGiven) return Take(a), Status::Running;
          return Answer(a), Status::Running;
        }
        if (LevelPicker::ResultsOpen()) {
          if (!pressedContinue) {
            pressedContinue = true;
            a.LookAtPlayer(2);
          }
          t = 0;
          break;
        }
        if (t > kUiWait) {
          return Drop(a, "hm? later then");
        }
        break;
      case Step::Walk:
        if (!UiFree() || t > 12) return Drop(a, "never mind");
        if (!a.Moving()) {
          a.LookAtPlayer(3);
          a.Face(Expression::Joy, 0.7f, 3);
          a.Say("both of them? please~");
          Enter(Step::Ask);
        }
        break;
      case Step::Ask: {
        PalmsUp(a, std::min(1.0f, t / 0.5f));
        if (std::fmod(t, 3.0f) < dt) a.LookAtPlayer(3.2f);
        held = a.Now().beingWatched && HeldOut(a, 0.30f) ? held + dt : 0;
        bool grips = PlayerInput::Grip(0) && PlayerInput::Grip(1);
        if (held > (grips ? 0.15f : 0.6f)) {
          Take(a);
        } else if (t > kAskWaits || !UiFree() || (t > 1 && MenuLaser::SincePlayerInput() < 0.5f)) {
          return Drop(a, "oh, okay");
        }
        break;
      }
      case Step::Yes:
        HandOver::NodYes(a, t - dt, dt);
        if (t < 15 && (a.Now().posture != Posture::Standing || a.Moving())) {
          if (!a.Moving()) a.StandUp();
          break;
        }
        if (comes < 3 && ToYou::Off(a)) {
          comes++;
          ToYou::Come(a);
          break;
        }
        upFor += dt;
        PalmsUp(a, std::min(1.0f, upFor / 0.35f));
        if (upFor > 0.5f && t > 1.1f) Take(a);
        break;
      case Step::Browse:
        Lease(a, dt);
        if (result && result->done) {
          bool ok = result->ok;
          result.reset();
          if (ok) Count(a);
          else if (!TryNext(a)) return GiveUp(a, "can't decide...");
        } else if (t > 30) {
          return GiveUp(a, "hmm...");
        }
        break;
      case Step::Countdown: {
        Lease(a, dt);
        int n = 3 - (int)std::floor(t - (kCountdown - 3));
        MenuLaser::ShowText(t < kCountdown - 3 ? label : std::to_string(std::clamp(n, 1, 3)));
        if (n != count) {
          count = n;
          a.Face(n <= 1 ? Expression::Surprised : Expression::Joy, 0.6f + 0.1f * (3 - std::min(n, 3)), 0);
          if (!LevelPicker::Selected(pick)) return GiveUp(a, "eh?");
        }
        if (t < kCountdown) break;
        MenuLaser::HideText();
        if (!LevelPicker::StartSelected(pick, true)) return GiveUp(a, "huh, it won't start");
        Given();
        started = true;
        a.Say("watch me!");
        MenuHandles::HoldIntoMap();
        MenuLaser::ResetForMap();
        Enter(Step::Finish, 4);
        break;
      }
      case Step::Finish:
        if (t >= finishAfter) return Status::Done;
        break;
    }
    return Status::Running;
  }

  void End(Actor& a) override {
    if (taken && !started) Undo();
    result.reset();
    MenuLaser::Reset();
    a.Face(Expression::Neutral);
  }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override {
    return !taken && (step_ == Step::Walk || step_ == Step::Ask || step_ == Step::Finish) ? LeaveIt::Now : LeaveIt::Busy;
  }
  float Cooldown() const override { return 20; }

 private:
  enum class Step { Wait, Walk, Ask, Yes, Browse, Countdown, Finish };
  int comes = 0;
  float upFor = 0;
  bool waitGiven = false;
  bool pressedContinue = false;
  struct Result {
    bool done = false, ok = false;
  };

  void Enter(Step s, float after = 0) {
    static char const* const names[] = {"waiting for the menu", "walking over", "palms up", "yes!", "choosing", "countdown", "done"};
    step_ = s, t = 0, finishAfter = after, count = 99, held = 0;
    step = names[(int)s];
  }

  void Answer(Actor& a) {
    auto const& m = a.Feel();
    auto never = Never();
    bool owed = Tired::MustSayYes("solo show", m.energy);
    bool again = Clock() - lastNo < kNoLasts && !lastNoTired && !owed;
    float chance = 0.35f + 0.3f * m.valence + 0.25f * m.affection + 0.25f * m.play;
    bool yes = never.empty() && !again && (owed || !Rng::Chance(Tired::MoodNo(1 - std::clamp(chance, 0.12f, 0.95f), m.energy)));
    auto tired = yes ? Tired::Ask(a, "solo show") : Tired::Answer::Fine;
    if (tired == Tired::Answer::TooTired) yes = false;
    lastNoTired = tired == Tired::Answer::TooTired;
    grudgingYes = tired == Tired::Answer::Rested;
    a.LookAtPlayer(3);
    for (int i : {0, 1}) HandHaptics::Tap(i, yes);
    if (yes) {
      lastNo = -1e9f;
      if (tired == Tired::Answer::Fine) {
        a.Face(Expression::Joy, 1, 3);
        a.FaceMicro(MicroKind::BrowFlash);
        a.Say(Rng::Chance(0.5f) ? "both?! really?" : "ooh, for me?");
      }
      comes = 0, upFor = 0;
      return Enter(Step::Yes);
    }
    if (!again) lastNo = Clock();
    if (tired == Tired::Answer::TooTired) return Enter(Step::Finish, 2.2f);
    int inARow = never.empty() ? Tired::Refused("solo show") : 0;
    a.SayNo();
    a.Face(!never.empty() || Rng::Chance(0.5f) ? Expression::Sad : Expression::Shy, 0.7f, 2.5f);
    a.Say(!never.empty() ? "I'm not there while you play~ (the settings)" : inARow >= 2 ? Tired::StillNoLine()
          : Rng::Chance(0.5f) ? "not now, you play!" : "I'd rather watch you~");
    Enter(Step::Finish, 2.2f);
  }

  void Take(Actor& a) {
    taken = true, faced = false;
    for (int i : {0, 1}) HandHaptics::Tap(i, true);
    HandOver::BothAreHers();
    for (int i : {0, 1}) {
      if (MenuHandles::Hers(i)) {
        if (!MenuHandles::Take(i, 1)) MenuHandles::Take(i, 0);
        continue;
      }
      int other = MenuHandles::InHerHandOn(i == 1);
      if (!MenuHandles::Take(i, other >= 0 && other != i ? 1 - i : i)) ((void)0);
    }
    MenuLaser::TakePointers();
    MenuLaser::SetLaser(true);
    MenuLaser::SincePlayerInput();
    LevelPicker::Begin();
    if (!std::exchange(grudgingYes, false)) a.Face(Expression::Joy, 1, 2);
    a.Feel().On(Feel::SoloShowTaken, {});
    if (LevelPicker::OpenNow(pick) && LevelPicker::CanStart(pick)) {
      if (!LevelPicker::CantJoin(pick)) {
        return Count(a);
      }
      a.Say(Rng::Chance(0.5f) ? "not that one... I'll pick!" : "hmm, that one's too tricky... this one!");
    }
    picks = LevelPicker::Candidates(4);
    if (!TryNext(a)) GiveUp(a, "hmm, nothing to play?");
  }

  bool TryNext(Actor& a) {
    while (next < picks.size()) {
      pick = picks[next++];
      if (LevelPicker::CantJoin(pick)) continue;
      auto r = std::make_shared<Result>();
      if (!LevelPicker::RunSelect(pick, [r](bool ok, std::string const&) { r->done = true, r->ok = ok; }, true)) continue;
      result = r;
      a.Say("hmm...");
      Enter(Step::Browse);
      return true;
    }
    return false;
  }

  void Count(Actor& a) {
    label = "<size=60%><noparse>" + SongName::NoTags(pick.songName) + "</noparse></size>";
    a.LookAtPlayer(1.2f);
    a.Say("this one! watch me~");
    Enter(Step::Countdown);
  }

  void Lease(Actor& a, float dt) {
    MenuLaser::TakePointers();
    V3 to;
    if (!LevelPicker::Focus(to)) to = a.MenuScreens();
    aim = t < 0.05f && step_ == Step::Browse && next <= 1 ? to : lerp(aim, to, damp(7, dt));
    a.PointAt(true, aim, 1);
    if (!faced && !a.Moving()) {
      V3 here = a.Position(), d = flat(sub(a.MenuScreens(), here));
      faced = true, a.WalkTo(here, std::atan2(d.x, d.z) * RAD);
    }
    if ((gaze -= dt) <= 0) gaze = 0.3f, a.LookAt(aim, 0.5f);
  }

  void Undo() {
    if (taken) MenuHandles::GiveBackAll();
    result.reset();
    LevelPicker::CancelPending();
    cancelBase = LevelPicker::CancelCount();
    MenuLaser::Reset();
    taken = false;
  }
  Status GiveUp(Actor& a, char const* line) {
    Undo();
    a.Face(Expression::Sad, 0.5f, 2);
    a.Say(line);
    Enter(Step::Finish, 1.5f);
    return Status::Running;
  }
  Status Drop(Actor& a, char const* line) {
    a.Say(line);
    a.Face(Rng::Chance(0.6f) ? Expression::Relaxed : Expression::Sad, 0.5f, 1.5f);
    Enter(Step::Finish, 1);
    return Status::Running;
  }

  Step step_ = Step::Finish;
  float t = 0, finishAfter = 0, beganAt = 0, held = 0, gaze = 0;
  bool answering = false, taken = false, started = false, faced = false;
  int cancelBase = 0, count = 99;
  std::vector<LevelPicker::Pick> picks;
  size_t next = 0;
  LevelPicker::Pick pick;
  std::string label;
  std::shared_ptr<Result> result;
  V3 aim{0, 1.4f, 3};
};
PALSABER_INTENTION(SoloAsk);

class SoloPlay : public Intention {
 public:
  char const* Id() const override { return "solo-show"; }
  float Utility(Actor const&) const override { return 0; }

  void Begin(Actor& a) override {
    walker = dynamic_cast<Drv::Walker*>(&a);
    phase = Phase::Take;
    t = 0;
    gripWas[0] = gripWas[1] = true;
    taken[0] = taken[1] = pauseTook[0] = pauseTook[1] = false;
    performing = true;
    fullCombo = false;
    mine = over = false;
    askFirst = false, asks = 0, clearFor = 0;
    step = "solo show: preparing";
  }

  Status Tick(Actor& a, float dt) override {
    auto song = Song::Current();
    if (a.Now().context != GameContext::Song || !song.active) return over = true, Status::Done;
    if ((!hers && !taken[0] && !taken[1] && phase != Phase::Enjoy) || !walker) return Status::Done;
    bool canTake = phase != Phase::Take && phase != Phase::Reach && phase != Phase::Turn && phase != Phase::Bow && phase != Phase::Home &&
                   phase != Phase::Enjoy && phase != Phase::Leave;
    if (song.paused) {
      gripWas[0] = gripWas[1] = true;
      if (canTake)
        for (int s : {0, 1})
          if (Has(s) && HandOver::PauseTakeBack(s)) {
            Drv::Release(s);
            pauseTook[s] = true;
            a.Say("oh, here!");
            a.LookAtPlayer(2);
          }
      return Status::Running;
    }
    t += dt;
    float left = (song.length - song.time) / std::max(0.5f, song.songSpeed);
    if (canTake)
      for (int s : {0, 1})
        if (std::exchange(pauseTook[s], false) || GrippedBack(s)) {
          Drv::Release(s);
          taken[s] = true;
          if (taken[0] && taken[1]) return Stop(a, "both taken back", false);
          hers = false;
          a.Say(Rng::Chance(0.5f) ? "oh, together?" : "hehe, one each!");
          a.LookAtPlayer(1.5f);
          if (int keep = taken[0] ? 1 : 0; Has(keep) && (phase == Phase::WalkOn || phase == Phase::Play) &&
                                           a.PlayerHead().x * (keep == 0 ? -1.0f : 1.0f) < 0.1f) {
            home = v3(keep == 0 ? -kOneEachX : kOneEachX, 0, 0);
            a.WalkStraightTo(home, 0, 0.7f);
          }
        }
    switch (phase) {
      case Phase::Ask: return Ask(a, dt, song);
      case Phase::Take: {
        if (song.kindPending) return Status::Running;
        if (song.multiplayer || song.replay || song.rotating || song.customGeometry || song.campaign) {
          a.LookAtPlayer(3);
          a.ShakeHead(1.3f);
          a.Say("not on this map... you play!");
          return Stop(a, "not on this kind of map", true);
        }
        for (int s : {0, 1})
          if (auto no = SaberControl::WhyNotTake(s, true); no) {
            if (t < 4) return Status::Running;
            return Stop(a, no, true);
          }
        askFirst = placedBeside || !SoloShow::CentreClear(a.PlayerHead());
        placedBeside = false;
        ScoreGuard::HerRun();
        home = SoloShow::Spot();
        onSpot = len(flat(sub(a.Position(), home))) < kInPlace;
        near = false;
        a.Face(Expression::Joy, 0.9f, 2);
        if (!onSpot) a.LookAtPlayer(1.5f);
        for (int s : {0, 1}) {
          mine = true;
          if (!InHand(s) && !Fly(s)) return Stop(a, "a saber not taken", true);
        }
        Enter(Phase::Reach, onSpot ? "both in hand, on the spot" : "both in hand, beside the spot");
        return Status::Running;
      }
      case Phase::Reach: {
        for (int s : {0, 1})
          if (Drv::State(s) == Drv::Phase::Reaching) return Status::Running;
        for (int s : {0, 1})
          if (!Has(s) && !Fly(s)) return Stop(a, "a saber not taken", true);
        for (int s : {0, 1}) ScoreGuard::SetSettling(s, true);
        a.Say(Rng::Chance(0.5f) ? "thank you~" : "watch me!");
        auto const& m = a.Feel();
        Drv::SetStyle(std::clamp(0.97f - 0.04f * Tiredness(m.energy) + Rng::Jitter(0.01f), 0.92f, 0.99f), 0.9f + 0.25f * m.arousal);
        Drv::SetTrickMood(m.mischief, m.energy);
        SongShow::Happened(a, SongShow::Show::None, "solo show");
        played = true;
        if (askFirst && len(flat(sub(a.Position(), home))) > 0.15f) return AskBegin(a, song);
        if (len(flat(sub(a.Position(), home))) > 0.15f) Go(a, kWalkOn);
        Enter(Phase::WalkOn, onSpot ? "on the spot" : "walking on");
        return Status::Running;
      }
      case Phase::WalkOn:
      case Phase::Play: {
        for (int s : {0, 1})
          if (t > 1 && !Has(s) && !taken[s]) return Stop(a, s == 0 ? "saber A lost" : "saber B lost", true);
        if (!Has(0) && !Has(1)) return Stop(a, "no sabers left", false);
        if (a.Moving()) {
          float speed = 0;
          V3 way = walker->StepLeft(speed);
          if (len(way) > 0) Drv::Walking(way, speed);
        } else if (phase == Phase::WalkOn) {
          a.Loop("Idle_Loop", 0.3f);
          for (int s : {0, 1}) ScoreGuard::SetSettling(s, false);
          V3 you = a.PlayerHead(), here = a.Position();
          Enter(Phase::Play, "playing the song");
        }
        Watch(a, dt);
        if (Song::TimeToNextNote(song.time) < 1e5f) return Status::Running;
        if (phase == Phase::Play || phase == Phase::WalkOn) {
          fullCombo = !taken[0] && !taken[1];
          for (int s : {0, 1}) fullCombo = fullCombo && Song::CompanionStats(s).bad + Song::CompanionStats(s).missed == 0;
        }
        if (left < kHandBack) {
          for (int s : {0, 1}) Drv::Release(s);
          return Enjoy(a);
        }
        for (int s : {0, 1})
          if (Has(s)) Drv::Present(s);
        V3 here = a.Position(), you = a.PlayerHead();
        V3 to = flat(sub(here, you));
        walkUp = left > kWalkUpFrom && len(to) > kHandTo + 0.2f;
        V3 at = walkUp ? add(flat(you), mul(norm(to), kHandTo)) : flat(here);
        if (walkUp) at = SongEndSpot::Nearest(at, flat(you), 3);
        float faceYou = std::atan2(you.x - at.x, you.z - at.z) * RAD;
        if (walkUp) a.WalkStraightTo(at, faceYou, 1.1f);
        else walker->StepToSpot(at, faceYou, std::min(0.4f, Radius(at)), 1);
        a.LookAtPlayer(5);
        a.Face(Expression::Joy, 1, 4);
        Enter(Phase::Turn, walkUp ? "walking to player with sabers" : "turning to player");
        return Status::Running;
      }
      case Phase::Turn:
        if (left > 1.2f && (a.Moving() || t < 0.5f) && t < 4) return Status::Running;
        if (left > kHandBack + 2.2f && !a.Moving() && !a.Lying() && a.Now().posture == Posture::Standing && (Has(0) || Has(1))) {
          float deg = Rng::Range(18.0f, 28.0f) * (1 - 0.3f * CurrentPersonality().shyness), hold = Rng::Range(0.3f, 0.6f);
          Drv::Bow(deg, hold);
          a.HeadTilt(16, 0, 0.6f + hold + 0.7f);
          Enter(Phase::Bow, "bowing with sabers");
          return Status::Running;
        }
        a.HeadTilt(22, 0, 0.5f);
        return HandOver(a, left);
      case Phase::Bow:
        if ((Drv::Bowing() || t < 0.2f) && t < 3 && left > kHandBack + 0.3f) return Status::Running;
        return HandOver(a, left);
      case Phase::Home:
        for (int s : {0, 1})
          if (auto o = SaberControl::State(s); t < 14 && o != SaberControl::Owner::Player && o != SaberControl::Owner::None) return Status::Running;
        a.Say("how was I?");
        return Enjoy(a);
      case Phase::Enjoy:
        if ((glance -= dt) <= 0) {
          float r = Rng::Range(0.0f, 1.0f);
          if (r < 0.35f) a.LookAtPlayer(Rng::Range(1.5f, 3.0f)), a.Face(Expression::Joy, Rng::Range(0.7f, 1.0f), 2);
          else if (r < 0.55f) a.LookAt(add(a.Position(), v3(Rng::Jitter(1.5f), 1.3f, 6)), 1.5f);
          else if (r < 0.75f) a.HeadTilt(Rng::Range(-6.0f, 6.0f), Rng::Range(8.0f, 16.0f) * (Rng::Chance(0.5f) ? 1 : -1), 1.2f);
          else a.Face(Expression::Relaxed, 0.8f, 2), a.CloseEyes(0.6f);
          glance = Rng::Range(1.4f, 2.8f);
        }
        return Status::Running;
      case Phase::Leave:
        return a.Moving() ? Status::Running : Status::Done;
    }
    return Status::Done;
  }

  void End(Actor& a) override {
    performing = false;
    if (mine)
      for (int s : {0, 1}) Drv::Release(s);
    bool gone = a.Now().context != GameContext::Song || !Song::Current().active;
    if (!over && !gone && phase != Phase::Leave && phase != Phase::Enjoy) hers = false;
    if (walker && a.Now().context == GameContext::Song) walker->KeepOutRadius(2.0f);
    a.Face(Expression::Neutral);
  }
  bool Interruptible() const override { return false; }
  float Cooldown() const override { return 0; }

 private:
  enum class Phase { Ask, Take, Reach, WalkOn, Play, Turn, Bow, Home, Enjoy, Leave };

  static constexpr float kOneEachX = 0.5f;
  static constexpr float kClearFor = 0.5f;
  static constexpr float kAskLead = 0.35f;
  Status AskBegin(Actor& a, Song::Now const& song) {
    V3 you = a.PlayerHead();
    askNext = Rng::Range(0.3f, 0.9f);
    clearFor = 0, asks = 0;
    a.LookAtPlayer(2);
    float first = Song::TimeToNextNote(song.time) / std::max(0.5f, song.songSpeed);
    Enter(Phase::Ask, "asking for the playing spot");
    return Status::Running;
  }
  Status Ask(Actor& a, float dt, Song::Now const& song) {
    V3 you = a.PlayerHead(), spot = SoloShow::Spot();
    clearFor = SoloShow::CentreClear(you) ? clearFor + dt : 0;
    float first = Song::TimeToNextNote(song.time) / std::max(0.5f, song.songSpeed);
    float walk = len(flat(sub(a.Position(), home))) / kWalkOn + kAskLead;
    bool cleared = clearFor >= kClearFor, due = first <= walk + 0.15f;
    if (cleared || due) {
      if (cleared) {
        if (Rng::Chance(0.6f)) a.Say(Rng::Chance(0.5f) ? "thank you~" : "hehe, thanks!");
        a.Face(Expression::Joy, 0.8f, 2);
      } else {
        if (!SoloShow::CentreClear(you) && Rng::Chance(0.5f)) a.Say(Rng::Chance(0.5f) ? "excuse me~" : "coming through!"), a.Face(Expression::Joy, 0.6f, 1.5f);
      }
      Go(a, kWalkOn);
      Enter(Phase::WalkOn, "walking on");
      return Status::Running;
    }
    Cues(a, spot);
    if (a.Moving() || (askNext -= dt) > 0) return Status::Running;
    asks++;
    askNext = Rng::Range(2.5f, 4.5f);
    auto const& m = a.Feel();
    float shy = CurrentPersonality().shyness;
    a.LookAtPlayer(Rng::Range(1.2f, 2.0f));
    a.HeadTilt(10, 0, 0.6f);
    if (float room = first - walk - 0.25f; room >= SaberGesture::kLeast && (asks == 1 || Rng::Chance(0.6f))) {
      int kind = Rng::RangeInt(0, 2);
      if (kind == lastGesture) kind = (kind + 1 + Rng::RangeInt(0, 1)) % 3;
      lastGesture = kind;
      Drv::IntroGesture(kind, spot, std::min(room, 3.0f));
    }
    if (asks == 1) {
      float r = Rng::Range(0, 1);
      if (r < 0.25f + 0.4f * shy) a.Say(Rng::Chance(0.5f) ? "um... can I have the spot?" : "can I stand there?"), a.Face(Expression::Shy, 0.7f, 2.5f);
      else if (r < 0.6f + 0.2f * m.play) a.Say(Rng::Chance(0.5f) ? "scoot over~!" : "that's my spot now~"), a.Face(Expression::Joy, 0.8f, 2);
      else a.Say("may I?"), a.Face(Expression::Relaxed, 0.6f, 2);
    } else if (first < 4 && Rng::Chance(0.6f)) {
      a.Say(Rng::Chance(0.5f) ? "the notes are coming!" : "quick, quick!"), a.Face(Expression::Surprised, 0.6f, 1.5f);
    } else {
      float r = Rng::Range(0, 1);
      if (r < 0.35f) a.Say("pleeease~?"), a.Face(Expression::Shy, 0.6f, 2);
      else if (r < 0.6f) a.Say("hey... my spot!"), a.Face(Expression::Angry, 0.35f, 2);
      else if (r < 0.8f) a.HeadTilt(0, Rng::Chance(0.5f) ? 12.0f : -12.0f, 1.5f);
      else a.Say("..."), a.LookAt(add(spot, v3(0, 0.1f, 0)), 1.2f);
    }
    return Status::Running;
  }
  void Cues(Actor& a, V3 spot) {
    SaberGesture::Pose c;
    if (!Drv::GestureCue(c) || c.weight < 0.05f) return void(cueLook = cueFlick = false);
    a.HeadTilt(c.nod * c.weight, c.tilt * c.weight, 0.2f);
    bool down = c.look > 0.5f;
    if (down != cueLook) down ? a.LookAt(add(spot, v3(0, 0.8f, 0)), 0.6f) : a.LookAtPlayer(1.2f), cueLook = down;
    if (down && !cueFlick && lastGesture == 1) a.FaceMicro(MicroKind::Pout, 0.8f);
    cueFlick |= down;
  }
  void Enter(Phase p, char const* what) {
    phase = p, t = 0, step = std::string("solo show: ") + what;
  }
  static bool Has(int s) { return Drv::Holding(s) || Drv::State(s) == Drv::Phase::Adopting; }
  static float Radius(V3 p) { return std::max(0.4f, std::sqrt(p.x * p.x + p.z * p.z) - 0.1f); }

  void Go(Actor& a, float speed) {
    V3 to = home;
    if (std::abs(to.x) < 0.02f) to.x = a.Position().x < 0 ? -0.02f : 0.02f;
    walker->StepToSpot(to, 0, 0, speed);
  }
  static bool PlayArm(int s) { return SaberControl::HeldInHand(s) < 0 ? s == 1 : SaberControl::HeldInHand(s) == 1; }
  Status HandOver(Actor& a, float left) {
    bool reach = len(flat(sub(a.PlayerHead(), a.Position()))) < 1.4f;
    for (int s : {0, 1})
      if (Has(s)) {
        if (reach && left > kHandBack) Drv::HandBack(s, std::clamp(left - 1.6f, 1.0f, 10.0f));
        else Drv::GiveBack(s, std::clamp(left - 1.3f, 0.05f, 0.4f));
      }
    if (reach) a.Say(Rng::Chance(0.5f) ? "here~" : "your turn!");
    Enter(Phase::Home, "returning sabers");
    return Status::Running;
  }
  static bool InHand(int s) {
    if (Has(s)) return true;
    if (SaberControl::State(s) != SaberControl::Owner::Player || !SaberControl::Take(s, true)) return false;
    Drv::AdoptInHand(s, PlayArm(s));
    return true;
  }
  static bool Fly(int s) {
    if (Has(s)) return true;
    if (SaberControl::State(s) != SaberControl::Owner::Player || !SaberControl::Take(s, true)) return false;
    Drv::Adopt(s, PlayArm(s));
    return true;
  }
  void Watch(Actor& a, float dt) {
    if ((glance -= dt) > 0) return;
    V3 note{0, 0, 0};
    float in = 9;
    if (!Drv::NextNote(note, in)) in = 9;
    if (in < 1.5f) glance = Rng::Range(0.35f, 0.7f), a.LookAt(add(note, v3(0, 0, 2.5f)), 1.2f);
    else if (in > 2.5f && Rng::Chance(0.35f)) glance = 0.8f, a.LookAtPlayer(0.8f), a.Face(Expression::Joy, 0.9f, 1.5f);
    else glance = Rng::Range(0.5f, 0.9f), a.LookAt(add(a.Position(), v3(Rng::Jitter(0.4f), 1.2f, 5)), glance + 0.5f);
  }
  bool GrippedBack(int s) {
    int hand = SaberControl::HeldInHand(s);
    if (hand < 0 || !Has(s)) return false;
    bool grip = PlayerInput::Grip(hand), pressed = grip && !gripWas[s];
    gripWas[s] = grip;
    V3 at, yours;
    return pressed && !FreeHand::ForHead(hand) && SaberControl::SaberPose(s, &at, nullptr) &&
           SaberControl::PlayerHandPose(s, &yours, nullptr) && len(sub(at, yours)) < kTakeBack;
  }
  Status Stop(Actor& a, std::string const& why, bool sad) {
    if (mine)
      for (int s : {0, 1}) Drv::Release(s);
    mine = hers = played = false;
    if (sad) a.Face(Expression::Sad, 0.6f, 2);
    else a.Say("oh, your turn!");
    return Finish(a);
  }
  Status Enjoy(Actor& a) {
    doneHere = true;
    mine = false;
    auto song = Song::Current();
    V3 here = flat(walker->Position()), you = flat(a.PlayerHead());
    float left = (song.length - song.time) / std::max(0.5f, song.songSpeed);
    if (song.active && left > 1.5f && len(sub(here, you)) < SongEndSpot::kStayNear && !SongEndSpot::Clear(here, you)) {
      V3 to = SongEndSpot::Nearest(here, you, 3);
      walker->WalkToSpot(to, std::atan2(you.x - to.x, you.z - to.z) * RAD, std::min(0.4f, Radius(to)));
    }
    a.Face(Expression::Joy, 1, 3);
    a.LookAtPlayer(2.5f);
    glance = 2.5f;
    Enter(Phase::Enjoy, "staying beside player");
    return Status::Running;
  }
  Status Finish(Actor& a) {
    doneHere = true;
    V3 here = walker->Position();
    if (auto song = Song::Current(); a.Now().context == GameContext::Song && song.active &&
        (song.length - song.time) / std::max(0.5f, song.songSpeed) < SongEndSpot::kStayLeft &&
        len(flat(sub(here, a.PlayerHead()))) < SongEndSpot::kStayNear) {
      return Enjoy(a);
    }
    Spot p = SpectatorSpot::Pick(here.x >= 0 ? 1.0f : -1.0f);
    walker->WalkToSpot(p.pos, p.yaw, std::min(2.0f, Radius(here)));
    Enter(Phase::Leave, "going to the side");
    return Status::Running;
  }

  Drv::Walker* walker = nullptr;
  Phase phase = Phase::Take;
  float t = 0, glance = 0;
  V3 home{0, 0, 0};
  bool askFirst = false;
  int asks = 0;
  float clearFor = 0, askNext = 0;
  int lastGesture = -1;
  bool cueLook = false, cueFlick = false;
  bool gripWas[2] = {true, true}, taken[2] = {false, false}, pauseTook[2] = {false, false}, near = false, onSpot = false, walkUp = false, mine = false, over = false;
};
PALSABER_INTENTION(SoloPlay);

constexpr float kStillBy = 4.5f;
class SoloBow : public Intention {
 public:
  char const* Id() const override { return "solo-bow"; }
  float Utility(Actor const&) const override { return 0; }
  void Begin(Actor& a) override {
    t = 0;
    bows = 0, seatedAt = -1, bowFor = 0, stillBy = kStillBy, turned = false;
    result = a.Now().lastResult;
    a.LookAtPlayer(5);
    bool won = result == World::Result::Cleared;
    bool fc = std::exchange(fullCombo, false);
    if (won || result == World::Result::Failed) Confetti::HerResult(won, won && fc);
    a.Face(won ? Expression::Joy : result == World::Result::Failed ? Expression::Sad : Expression::Relaxed, 0.9f, 4);
    if (won) a.Say(Rng::Chance(0.5f) ? "ta-daa!" : "thank you, thank you~");
    else if (result == World::Result::Failed) a.Say(Rng::Chance(0.5f) ? "that one was hard..." : "s-sorry, I'll practise!");
    if (won) a.Feel().On(Feel::SoloShowWon, {});
    step = "after the show";
  }
  Status Tick(Actor& a, float dt) override {
    if (a.Now().context != GameContext::Menu) return Status::Done;
    t += dt;
    if (!turned && a.Moving() && !a.Lying() && a.Now().posture == Posture::Standing) {
      turned = true, stillBy = std::max(stillBy, t + 2.0f);
      V3 to = flat(sub(a.PlayerHead(), a.Position()));
      a.WalkTo(a.Position(), std::atan2(to.x, to.z) * RAD);
    }
    bool still = !a.Moving() && !a.Lying();
    bool standing = a.Now().posture == Posture::Standing && still;
    if (!standing && FullBow::Active()) FullBow::Release();
    if (t > 1.2f && !bows && result != World::Result::Quit && still && !a.FacesPlayer() && !turned &&
        a.Now().posture == Posture::Standing) {
      turned = true, stillBy = std::max(stillBy, t + 2.0f);
      V3 to = flat(sub(a.PlayerHead(), a.Position()));
      a.WalkTo(a.Position(), std::atan2(to.x, to.z) * RAD);
    }
    bool waiting = !still && t < stillBy;
    if (t > 1.2f && !bows && result != World::Result::Quit && !waiting && (a.FacesPlayer() || (turned && t >= stillBy))) {
      bows = 1;
      bool won = result == World::Result::Cleared;
      float shy = CurrentPersonality().shyness, hold = Rng::Range(0.5f, 0.9f);
      if (standing) {
        auto const& m = a.Feel();
        float bowDeg = (won ? Rng::Range(48.0f, 62.0f) : Rng::Range(38.0f, 48.0f)) * (1 - 0.25f * shy);
        float curtsyDeg = (won ? Rng::Range(45.0f, 60.0f) : Rng::Range(30.0f, 45.0f)) * (1 - 0.2f * shy);
        float chance = std::clamp(0.3f + 0.35f * m.valence + 0.15f * m.mischief + (won ? 0.1f : 0) -
                                      (FullBow::LastWasCurtsy() ? 0.25f : 0),
                                  0.15f, 0.85f);
        hold = Rng::Range(1.0f, 1.6f);
        FullBow::StartFinish(bowDeg, curtsyDeg, hold, chance);
        bowFor = t + 6;
        a.HeadTilt(18, 0, 1.2f + hold + 0.9f);
      } else {
        seatedDeg = (won ? Rng::Range(10.0f, 15.0f) : Rng::Range(7.0f, 11.0f)) * (1 - 0.3f * shy), seatedAt = t, seatedHold = hold;
        a.HeadTilt(24, 0, 0.5f + hold + 0.5f);
      }
    }
    if (seatedAt >= 0) {
      float u = t - seatedAt, len = 0.5f + seatedHold + 0.5f;
      if (u >= len) seatedAt = -1;
      else a.Lean(seatedDeg * M::smoothstep(std::clamp(std::min(u / 0.5f, (len - u) / 0.5f), 0.0f, 1.0f)));
    }
    bool bowing = (FullBow::Active() && t < bowFor) || seatedAt >= 0;
    bool before = !bows && result != World::Result::Quit && t < stillBy + 0.5f;
    return t < 4 || bowing || before ? Status::Running : Status::Done;
  }
  bool Interruptible() const override { return bows && seatedAt < 0 && !FullBow::Active(); }
  LeaveIt ForYou(Actor const&) const override { return Interruptible() ? LeaveIt::Now : LeaveIt::Soon; }
  void End(Actor&) override { FullBow::Release(); }
  float Cooldown() const override { return 0; }

 private:
  float t = 0;
  int bows = 0;
  float bowFor = 0;
  float stillBy = 0;
  bool turned = false;
  float seatedAt = -1, seatedDeg = 0, seatedHold = 0;
  World::Result result = World::Result::None;
};
PALSABER_INTENTION(SoloBow);

class SoloNow : public Intention {
 public:
  char const* Id() const override { return "solo-now"; }
  float Utility(Actor const&) const override { return 0; }
  void Begin(Actor& a) override {
    if (a.Now().context == GameContext::Song) Given();
    else givesNow = true;
  }
  Status Tick(Actor& a, float) override {
    if (auto c = Companion::Instance(); c && givesNow) c->ForceIntention("solo-ask");
    return Status::Done;
  }
};
PALSABER_INTENTION(SoloNow);
}

bool SoloShow::Hers() { return hers; }
void SoloShow::PlacedBeside(bool beside) { placedBeside = beside; }
bool SoloShow::Performing() { return performing; }

void SoloShow::Update(Actor& a, float dt) {
  auto comp = Companion::Instance();
  if (!comp) return;
  static float held = 0, rest = 0;
  static GameContext last = GameContext::Unknown;
  auto now = Context::Current();
  bool arrived = now != last;
  last = now;
  if (now == GameContext::Song) {
    held = 0;
    if (!hers) return;
    auto song = Song::Current();
    if (!song.active) doneHere = false, rest = 0;
    if (song.active && !doneHere && !song.paused && a.Now().posture == Posture::Standing && comp->CurrentIntention() != "solo-show" && (rest -= dt) <= 0)
      rest = 1, comp->ForceIntention("solo-show");
    return;
  }
  if (now != GameContext::Menu) return;
  rest = 0;
  if (arrived || Clock() - hersSince > 20) {
    if (arrived && hers && played) comp->ForceIntention("solo-bow");
    if (hers) ScoreGuard::HerRun(false);
    hers = played = false;
  } else if (hers && Clock() - hersSince > 1 && MenuLaser::SincePlayerInput() < 0.5f) {
    hers = false;
    ScoreGuard::HerRun(false);
  }
}

void SoloShow::BothHeldOut(Actor& a) {
  auto comp = Companion::Instance();
  if (!comp || Context::Current() != GameContext::Menu) return;
  auto notNow = [](std::string const& why) { };
  if (PlayerInput::Grip(0) || PlayerInput::Grip(1)) return notNow("a grip is pressed");
  std::string doing = comp->CurrentIntention();
  bool hasOne = doing == "hand-saber" && HandOver::InHerHand() >= 0 && !HandOver::HasPending();
  for (auto busy : {"solo-", "hand-saber"})
    if (!hasOne && doing.starts_with(busy)) return notNow("busy with " + doing);
  if (SongEndHandBack::Pending()) return notNow("returning a saber first");
  bool ownPick = doing == "pick-song" && HandOver::InHerHand() < 0 && SaberPlayDriver::PeekOffer().kind == SaberPlayDriver::OfferKind::None;
  bool pointers = MenuLaser::PointersTaken() && !ownPick;
  if (pointers || hers) {
    static float saidAt = -99;
    if (Clock() - saidAt > 4) {
      saidAt = Clock();
      a.LookAtPlayer(2);
      a.Face(Expression::Joy, 0.5f, 2);
      a.Say(hers ? "it's starting, watch me~" : "one sec~ I'm picking a song!");
    }
  }
  if (pointers || hers) return notNow(hers ? "next song already assigned" : "the pointers are taken");
  a.Nudge("both sabers held out");
  offeredAt = Clock();
  Catch::GiveWay();
  if (hasOne) return comp->ForceIntention("solo-ask");
  comp->YouCall({"both sabers held out", "solo-ask",
                 [](Actor& a, char const* with) {
                   a.LookAtPlayer(2.5f);
                   a.Face(Expression::Joy, 0.5f, 2);
                   a.Say(Rng::Chance(0.5f) ? "both? one sec~ this first!" : "in a moment, okay?");
                 },
                 [](Actor const& a) { return offeredAt = Clock(), a.Now().context == GameContext::Menu; }});
}
}
