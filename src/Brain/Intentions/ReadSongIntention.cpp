#include "Brain/Intention.hpp"

#ifdef PALSABER_ACTOR_POINTING
#include <algorithm>
#include <cmath>
#include <string>

#include "Brain/SongRemarks.hpp"
#include "Brain/SongRestore.hpp"
#include "Brain/YouActed.hpp"
#include "Core/HerScores.hpp"
#include "Core/LevelPicker.hpp"
#include "Core/SongStats.hpp"
#include "Npc/MenuLaser.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
namespace LP = LevelPicker;
namespace SR = SongRemarks;

constexpr float kIdleBefore = 12.0f;
constexpr float kShownFor = 6.0f;
constexpr float kRearmEvery = 1.5f;

float Clock() { return UnityEngine::Time::get_realtimeSinceStartup(); }

std::string OpenKey() {
  LP::Pick p;
  if (!LP::OpenNow(p)) return "";
  return p.levelId + "/" + p.characteristic + "/" + std::to_string(p.difficulty);
}

bool PanelFree() {
  if (MenuLaser::PointersTaken() || LP::Busy() || LP::UndoRunning() || LP::SessionActive()) return false;
  if (SongRestore::Current() == SongRestore::Outcome::Pending) return false;
  return LP::SoloOpen() && LP::SoloSettled() && !MenuLaser::ModalOpen();
}

YouActed::Pose PoseOf(bool right) {
  YouActed::Pose p;
  p.have = MenuLaser::PlayerController(right, p.pos, &p.fwd);
  return p;
}

class ReadSong : public Intention {
 public:
  char const* Id() const override { return "read-song"; }

  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving || a.Lying()) return 0;
    if (Clock() < nextAllowed || w.sinceSongEnded < 20) return 0;
    auto const& m = a.Feel();
    if (m.affection < 0.2f) return 0;
    float u = 0.04f + 0.25f * m.boredom + 0.1f * m.affection + 0.05f * m.mischief - 0.3f * Tiredness(m.energy);
    if (u <= 0 || MenuLaser::SincePlayerInput() < kIdleBefore) return 0;
    if (!LP::SoloOpen()) return 0;
    std::string key = OpenKey();
    if (key != shownKey) shownKey = key, shownSince = Clock();
    if (key.empty() || key == lastReadKey || Clock() - shownSince < kShownFor) return 0;
    return PanelFree() ? u : 0;
  }

  void Begin(Actor& a) override {
    nextAllowed = Clock() + Rng::Range(240.0f, 480.0f);
    t = 0, checkTimer = 0, gazeTimer = 0;
    pointing = false, said = false, logged = false;
    song.clear();
    backBase = LP::BackPresses();
    key = OpenKey();
    SongStats::Yours y;
    if (key.empty() || !PanelFree() || !SongStats::Selected(y)) return Done(a, "?", "not now (no song open, or the menu is busy)");
    song = y.name;
    lastReadKey = key;
    SR::Facts f;
    f.have = true, f.plays = y.plays, f.rank = y.rank, f.fullCombo = y.fullCombo;
    HerScores::Entry e;
    if (HerScores::ForThisSong(e) && e.passes > 0 && e.best.most > 0) {
      f.hers = true, f.her = e.Percent();
      f.yours = y.plays > 0 ? 100.0f * (float)y.highScore / (float)e.best.most : 0;
      if (f.yours > 100) f.yours = 0;
    }
    remark = SR::Choose(f, lastKind, lastLine, Rng::Range(0.0f, 0.999f), Rng::Range(0.0f, 0.999f));
    if (!remark.ok) return Done(a, song, "nothing to say");
    lastKind = remark.kind, lastLine = remark.line;
    you.Start(PoseOf(false), PoseOf(true));
    refAt = Clock();
    if (a.Now().posture == Posture::Seated) {
      a.StandUp();
      Enter(Step::GetUp);
    } else {
      StartWalk(a);
    }
  }

  Status Tick(Actor& a, float dt) override {
    t += dt;
    bool acted = false;
    if ((checkTimer -= dt) <= 0) {
      checkTimer = 0.1f;
      acted = Acted();
      if (!acted && Clock() - refAt > kRearmEvery) you.Start(PoseOf(false), PoseOf(true)), refAt = Clock();
    }
    switch (step_) {
      case Step::GetUp:
        if (acted) return Never(a), Status::Running;
        if (!a.Moving()) StartWalk(a);
        else if (t > 8) Done(a, song, "getting up took too long");
        break;
      case Step::Walk:
        if (acted) return Never(a), Status::Running;
        if (!a.Moving() || t > 12) {
          Look(a);
          Enter(Step::Look);
        }
        break;
      case Step::Look:
        if (acted) return Never(a), Status::Running;
        if (t > 0.8f) {
          pointing = true;
          Say(a);
          Enter(Step::Point);
        }
        break;
      case Step::Point:
        Point(a, dt);
        if (acted) return Stop(a), Status::Running;
        if (t > 2.2f) {
          pointing = false;
          a.LookAtPlayer(1.4f);
          Enter(Step::Glance);
        }
        break;
      case Step::Glance:
        if (t > 1.4f) return Log(Said()), Status::Done;
        break;
      case Step::Finish:
        if (t >= 0.5f) return Status::Done;
        break;
    }
    return Status::Running;
  }

  void End(Actor& a) override {
    if (!logged) Log(said ? Said() + " | stopped after" : "stopped");
    pointing = false;
    step_ = Step::Finish;
    (void)a;
  }

  bool Interruptible() const override { return true; }
  float Cooldown() const override { return 240.0f; }

 private:
  enum class Step { GetUp, Walk, Look, Point, Glance, Finish };

  void Enter(Step s) {
    step_ = s;
    t = 0;
    static char const* names[] = {"getting up", "walking over", "looking at the song", "reading it out",
                                  "glancing at player", "done"};
    step = names[(int)s];
  }
  void Log(std::string const& what) {
    logged = true;
  }
  void Done(Actor& a, std::string const& name, std::string const& why) {
    song = name;
    Log(why);
    Enter(Step::Finish);
    (void)a;
  }

  bool Acted() {
    char const* why = nullptr;
    if (MenuLaser::SinceButtons() < Clock() - refAt) why = "a click / button";
    else if (LP::BackPresses() != backBase) why = "Back";
    else if (char const* m = you.Moved(PoseOf(false), PoseOf(true))) why = m;
    else if (OpenKey() != key) why = "the selection changed";
    else if (MenuLaser::ModalOpen()) why = "a popup";
    if (!why) return false;
    lastWhy = why;
    return true;
  }

  void Never(Actor& a) {
    Done(a, song, std::string("player busy (") + lastWhy + "): cancelled");
    a.Face(Expression::Relaxed, 0.4f, 1.2f);
  }
  void Stop(Actor& a) {
    pointing = false;
    a.Say("oh~");
    a.LookAtPlayer(1.2f);
    Done(a, song, Said() + " | player moved (" + lastWhy + ")");
  }

  void StartWalk(Actor& a) {
    V3 head = a.PlayerHead();
    V3 spot = v3(head.x + 0.75f, 0, head.z + 0.35f);
    V3 screens = a.MenuScreens();
    a.WalkTo(spot, std::atan2(screens.x - spot.x, screens.z - spot.z) * RAD);
    Enter(Step::Walk);
  }

  void Look(Actor& a) {
    if (!SongStats::PageSpot(page)) page = a.MenuScreens();
    a.LookAt(page, 1.0f);
  }

  void Say(Actor& a) {
    switch (remark.mood) {
      case SR::Mood::Joy: a.Face(Expression::Joy, 0.6f, 2.5f); break;
      case SR::Mood::Smug: a.Face(Expression::Smug, 0.55f, 2.5f); break;
      case SR::Mood::Pout: a.Face(Expression::Pout, 0.7f, 2.5f); break;
      case SR::Mood::Surprised: a.Face(Expression::Surprised, 0.45f, 1.5f); break;
      case SR::Mood::Relaxed: a.Face(Expression::Relaxed, 0.45f, 2.5f); break;
    }
    a.Say(remark.line);
    said = true;
  }
  std::string Said() const { return std::string(SR::ToString(remark.kind)) + ": " + remark.line; }

  void Point(Actor& a, float dt) {
    if (!pointing) return;
    V3 target;
    if (SongStats::PageSpot(target)) page = lerp(page, target, damp(6, dt));
    a.PointAt(true, page, std::min(1.0f, t / 0.3f));
    if ((gazeTimer -= dt) <= 0) gazeTimer = 0.4f, a.LookAt(page, 0.6f);
  }

  static inline float nextAllowed = -1e9f;
  static inline std::string lastReadKey, lastLine;
  static inline SR::Kind lastKind = SR::Kind::Count;
  static inline std::string shownKey;
  static inline float shownSince = 0;

  Step step_ = Step::Finish;
  float t = 0, checkTimer = 0, gazeTimer = 0, refAt = 0;
  int backBase = 0;
  bool pointing = false, logged = false, said = false;
  std::string key, song;
  char const* lastWhy = "";
  SR::Remark remark;
  YouActed you;
  V3 page{0, 1.4f, 3};
};
PALSABER_INTENTION(ReadSong);
}
}
#endif
