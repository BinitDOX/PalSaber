#include "Brain/Intention.hpp"

#ifdef PALSABER_ACTOR_POINTING
#include <algorithm>
#include <cmath>
#include <memory>
#include <set>
#include <string>

#include "Brain/SongCoach.hpp"
#include "Brain/SongRestore.hpp"
#include "Brain/YouActed.hpp"
#include "Config.hpp"
#include "Core/CoachMaps.hpp"
#include "Core/LevelPicker.hpp"
#include "Core/PrivateLog.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/MenuLaser.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
namespace LP = LevelPicker;
namespace SC = SongCoach;

constexpr float kIdleBefore = 25.0f;
constexpr float kSelectTimeout = 25.0f;
constexpr float kYours = 25.0f;
constexpr float kWatchRestore = 6.0f;
constexpr float kRearmEvery = 1.5f;

float Clock() { return UnityEngine::Time::get_realtimeSinceStartup(); }

bool ListFree() {
  if (HandOver::Claimed()) return false;
  if (MenuLaser::PointersTaken() || LP::Busy() || LP::UndoRunning() || LP::SessionActive()) return false;
  return LP::SoloOpen() && LP::SoloSettled() && !MenuLaser::ModalOpen();
}

YouActed::Pose PoseOf(bool right) {
  YouActed::Pose p;
  p.have = MenuLaser::PlayerController(right, p.pos, &p.fwd);
  return p;
}

struct SelectResult {
  bool done = false, ok = false;
  std::string why;
};

std::string KeyOf(SC::Map const& m) { return m.id + "|" + m.ch + "|" + std::to_string(m.diff); }

class SongCoachIntention : public Intention {
 public:
  char const* Id() const override { return "song-coach"; }

  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving || a.Lying()) return 0;
    if (Clock() < nextAllowed || w.sinceSongEnded < 30) return 0;
    auto const& m = a.Feel();
    if (m.affection < 0.35f || m.valence < 0.4f) return 0;
    float u = 0.02f + 0.12f * m.affection + 0.08f * m.valence - 0.15f * Tiredness(m.energy);
    if (u <= 0 || MenuLaser::SincePlayerInput() < kIdleBefore) return 0;
    if (SongRestore::Current() == SongRestore::Outcome::Pending) return 0;
    return ListFree() ? u : 0;
  }

  void Begin(Actor& a) override {
    nextAllowed = Clock() + Rng::Range(1500.0f, 2700.0f);
    t = 0, checkTimer = 0, gazeTimer = 0;
    result.reset();
    mine = laser = aimValid = handedOver = said = wasHers = offered = false;
    notSel = 0;
    log = "song-coach:";
    backBase = LP::BackPresses();
    starts = LP::LevelStarts();
    MenuLaser::CancelPressed();
    Rearm();
    if (!ListFree() || !LP::OpenNow(prev)) return Quiet(a, "not now (Solo list is busy, or no song is open)");
    maps = LP::CoachMaps();
    std::set<std::string> skip = declined;
    if (!last.empty()) skip.insert(last);
    auto s = SC::Choose(maps, Rng::Range(0.0f, 0.999f), skip, [&](int i) {
      LP::Pick p;
      p.levelId = maps[i].id, p.characteristic = maps[i].ch, p.difficulty = maps[i].diff;
      return maps[i].id != prev.levelId && LP::RowOf(p) >= 0;
    });
    if (s.index < 0) {
      nextAllowed = Clock() + Rng::Range(900.0f, 1500.0f);
      return Quiet(a, s.why);
    }
    sug = s, map = maps[s.index];
    last = KeyOf(map);
    pick.levelId = map.id, pick.songName = map.name, pick.characteristic = map.ch, pick.difficulty = map.diff;
    pick.reason = "a step up";
    yourTop = LP::TopRow();
    Note("open: " + PrivateLog::Song(prev.songName) + " | suggests " + PrivateLog::Song(map.name) + " [" + SC::DiffName(map.diff) + "] (" + s.why + ")");
    a.Face(Expression::Joy, 0.4f, 1.5f);
    if (a.Now().posture == Posture::Seated) {
      a.StandUp();
      Enter(Step::GetUp);
    } else {
      StartWalk(a);
    }
  }

  Status Tick(Actor& a, float dt) override {
    t += dt;
    if (a.Now().context != GameContext::Menu || LP::LevelStarts() != starts) {
      if (step_ != Step::Finish) Started(a);
      return Status::Done;
    }
    bool acted = false;
    if ((checkTimer -= dt) <= 0) {
      checkTimer = 0.1f;
      acted = Acted();
      if (!acted && Clock() - refAt > kRearmEvery && MenuLaser::SincePlayerInput() > Clock() - refAt) Rearm();
      if (mine && LP::SoloOpen() && !LP::Busy()) wasHers = LP::Selected(pick);
    }
    switch (step_) {
      case Step::GetUp:
        if (acted) return NeverMind(a), Status::Running;
        if (!a.Moving()) StartWalk(a);
        else if (t > 8) NeverMind(a);
        break;

      case Step::Walk:
        if (acted) return NeverMind(a), Status::Running;
        if (!a.Moving() || t > 12) {
          a.LookAt(a.MenuScreens(), 1.2f);
          Enter(Step::Look);
        }
        break;

      case Step::Look:
        if (acted) return NeverMind(a), Status::Running;
        if (t > 1.0f) StartSelect(a);
        break;

      case Step::Select:
        Aim(a, dt);
        if (acted) return YouMoved(a), Status::Running;
        if (result && result->done) {
          bool ok = result->ok;
          std::string why = result->why;
          result.reset();
          if (ok) {
            Enter(Step::Suggest);
            a.LookAtPlayer(1.2f);
          } else {
            Note("selection failed (" + (why == "stopped" ? std::string("player moved") : why) + ")");
            HandOver(a);
          }
        } else if (t > kSelectTimeout) {
          Note("timed out");
          LP::StopSelect();
          HandOver(a);
        }
        break;

      case Step::Suggest:
        Aim(a, dt);
        if (!said && t > 0.4f) {
          said = true;
          offered = true;
          a.Say(SC::Line(sug, map, Rng::Range(0.0f, 0.999f), lastLine));
          a.Face(Expression::Joy, 0.7f, 3.0f);
          if (Rng::Chance(0.5f)) a.FaceMicro(MicroKind::BrowFlash);
        }
        if (t > 2.5f) {
          if (laser) MenuLaser::Reset();
          laser = false;
          a.LookAtPlayer(2.0f);
          Rearm();
          Enter(Step::Yours);
        }
        break;

      case Step::Yours:
        if ((gazeTimer -= dt) <= 0) gazeTimer = Rng::Range(2.0f, 4.0f), a.LookAtPlayer(1.5f);
        notSel = !LP::Selected(pick) && LP::SoloOpen() && !LP::Busy() ? notSel + dt : 0;
        if (LP::BackPresses() != backBase || notSel > 0.4f) {
          Declined(a, LP::BackPresses() != backBase ? "player pressed Back" : "player changed the selection", false);
        } else if (MenuLaser::CancelPressed()) {
          Declined(a, "B/Y", true);
        } else if (t > kYours) {
          Declined(a, "no answer", true);
        }
        break;

      case Step::HandOver:
        if (SongRestore::Current() != SongRestore::Outcome::Pending) return Finish("restored: " + SongRestore::Why()), Status::Running;
        if (t > kWatchRestore) {
          SongRestore::LogWhenDone();
          Finish("restored: pending (until idle)");
        }
        break;

      case Step::Finish:
        if (t >= 0.8f) return Status::Done;
        break;
    }
    return Status::Running;
  }

  void End(Actor& a) override {
    if (step_ != Step::Finish && (a.Now().context != GameContext::Menu || LP::LevelStarts() != starts)) Started(a);
    if (step_ != Step::Finish) {
      result.reset();
      if (step_ == Step::Select && mine) LP::StopSelect();
      Note("stopped");
      if (mine && !handedOver) SongRestore::Arm(prev, pick, yourTop), handedOver = true;
      Log(handedOver ? "restored: " + std::string(SongRestore::Current() == SongRestore::Outcome::Pending
                                                      ? "pending (until idle)"
                                                      : SongRestore::Why())
                     : "nothing touched");
      if (mine) LP::End();
    }
    if (laser) MenuLaser::Reset();
    laser = false;
    step_ = Step::Finish;
    (void)a;
  }

  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override { return LeaveIt::Now; }
  float Cooldown() const override { return 600.0f; }

 private:
  enum class Step { GetUp, Walk, Look, Select, Suggest, Yours, HandOver, Finish };

  void Enter(Step s) {
    step_ = s;
    t = 0;
    static char const* names[] = {"getting up", "walking over", "looking", "selecting a step up", "suggesting it",
                                  "waiting", "restoring the selection (on idle)", "done"};
    step = names[(int)s];
  }
  void Note(std::string const& what) { log += " " + what + " |"; }
  void Log(std::string const& last) { }
  void Finish(std::string const& outcome) {
    Log(outcome);
    if (laser) MenuLaser::Reset();
    laser = false;
    if (mine) LP::End();
    mine = false;
    Enter(Step::Finish);
  }
  void Quiet(Actor&, std::string const& why) {
    Note(why);
    Finish("nothing touched");
  }

  void Rearm() {
    you.Start(PoseOf(false), PoseOf(true));
    refAt = Clock();
  }
  bool Acted() {
    char const* why = nullptr;
    if (step_ == Step::Yours || step_ == Step::Suggest) return false;
    if (MenuLaser::CancelPressed()) why = "B/Y";
    else if (LP::BackPresses() != backBase) why = "Back";
    else if (MenuLaser::SincePlayerInput() < Clock() - refAt) why = "a click / trigger / thumbstick";
    else if (char const* m = you.Moved(PoseOf(false), PoseOf(true))) why = m;
    else if (MenuLaser::ModalOpen()) why = "a popup";
    if (!why) return false;
    backBase = LP::BackPresses();
    lastWhy = why;
    return true;
  }

  void NeverMind(Actor& a) {
    Note(std::string("player busy (") + lastWhy + ")");
    a.Face(Expression::Relaxed, 0.5f, 1.5f);
    nextAllowed = Clock() + Rng::Range(600.0f, 1200.0f);
    Finish("nothing touched");
  }
  void YouMoved(Actor& a) {
    LP::StopSelect();
    result.reset();
    Note(std::string("player moved (") + lastWhy + "): stopped");
    a.Say(Rng::Chance(0.5f) ? "oh! go ahead~" : "ah, sorry~ your turn");
    a.Face(Expression::Joy, 0.4f, 1.5f);
    a.LookAtPlayer(1.5f);
    HandOver(a);
  }
  void Declined(Actor& a, char const* why, bool putBack) {
    declined.insert(KeyOf(map));
    nextAllowed = Clock() + Rng::Range(3600.0f, 7200.0f);
    Note(std::string("not now (") + why + ")");
    a.Say(Rng::Chance(0.5f) ? "hehe, okay~ another time" : "mm, okay~ whenever you want");
    a.Face(Expression::Relaxed, 0.5f, 2.0f);
    if (putBack) return HandOver(a);
    if (mine) LP::End();
    Finish("selection kept");
  }
  void Started(Actor& a) {
    result.reset();
    if (!offered) Note("a song started before the suggestion");
    else if (wasHers) Note("accepted: played"), a.Feel().On(Feel::Explored, {});
    else Note("another map was played"), declined.insert(KeyOf(map)), nextAllowed = Clock() + Rng::Range(3600.0f, 7200.0f);
    if (mine) LP::End();
    mine = false;
    if (laser) MenuLaser::Reset();
    laser = false;
    Log("nothing to restore");
    step_ = Step::Finish;
  }
  void HandOver(Actor& a) {
    if (laser) MenuLaser::Reset();
    laser = false;
    result.reset();
    SongRestore::Arm(prev, pick, yourTop);
    handedOver = true;
    if (mine) LP::End();
    mine = false;
    Enter(Step::HandOver);
    (void)a;
  }

  void StartWalk(Actor& a) {
    V3 head = a.PlayerHead();
    V3 spot = v3(head.x + 0.75f, 0, head.z + 0.35f);
    V3 screens = a.MenuScreens();
    a.WalkTo(spot, std::atan2(screens.x - spot.x, screens.z - spot.z) * RAD);
    Enter(Step::Walk);
  }
  void StartSelect(Actor& a) {
    if (!ListFree() || !LP::Selected(prev)) return Finish("nothing touched (the list changed before the start)");
    auto r = std::make_shared<SelectResult>();
    bool started = LP::RunSelect(
        pick, [r](bool ok, std::string const& why) { r->done = true, r->ok = ok, r->why = why; }, true,
        true);
    if (!started) return Finish("nothing touched (selection not started)");
    result = r;
    mine = true;
    MenuLaser::SetLaser(true);
    laser = true;
    a.Say(Rng::Chance(0.5f) ? "hm~ let me show you something" : "ooh, I have an idea~");
    Enter(Step::Select);
  }
  void Aim(Actor& a, float dt) {
    if (!laser) return;
    V3 target;
    if (!LP::Focus(target)) target = a.MenuScreens();
    if (!aimValid) aim = target;
    aimValid = true;
    aim = lerp(aim, target, damp(7, dt));
    a.PointAt(true, aim, step_ == Step::Select ? std::min(1.0f, t / 0.3f) : 1.0f);
    if ((gazeTimer -= dt) <= 0) {
      gazeTimer = 0.3f;
      a.LookAt(aim, 0.5f);
    }
  }

  static inline float nextAllowed = -1e9f;
  static inline std::set<std::string> declined;
  static inline std::string last, lastLine;
  Step step_ = Step::Finish;
  float t = 0, checkTimer = 0, gazeTimer = 0, refAt = 0;
  int backBase = 0, starts = 0, yourTop = -1;
  YouActed you;
  char const* lastWhy = "";
  std::vector<SC::Map> maps;
  SC::Suggestion sug;
  SC::Map map;
  LP::Pick prev, pick;
  std::shared_ptr<SelectResult> result;
  bool mine = false, handedOver = false, laser = false, aimValid = false, said = false, wasHers = false, offered = false;
  float notSel = 0;
  V3 aim{0, 1.4f, 3};
  std::string log;
};
PALSABER_INTENTION(SongCoachIntention);
}
}
#endif
