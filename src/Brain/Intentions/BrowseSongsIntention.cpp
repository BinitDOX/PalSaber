#include "Brain/Intention.hpp"

#ifdef PALSABER_ACTOR_POINTING
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "Brain/SongRestore.hpp"
#include "Brain/YouActed.hpp"
#include "Config.hpp"
#include "Core/LevelPicker.hpp"
#include "Core/PrivateLog.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
namespace LP = LevelPicker;

constexpr float kIdleBefore = 25.0f;
constexpr float kWatchRestore = 6.0f;
constexpr float kBrowseTimeout = 20.0f;
constexpr float kRearmEvery = 1.5f;

float Clock() { return UnityEngine::Time::get_realtimeSinceStartup(); }

bool ListFree() {
  if (HandOver::Claimed()) return false;
  if (MenuLaser::PointersTaken() || LP::Busy()) return false;
  if (!LP::SoloOpen() || !LP::SoloSettled()) return false;
  return !MenuLaser::ModalOpen();
}

std::string WhyNot(LP::Pick& prev) {
  if (auto claim = HandOver::Claimed()) return claim;
  if (MenuLaser::PointersTaken()) return "the pointers are taken";
  if (LP::Busy()) return "a song selection is still running";
  if (!LP::SoloOpen()) return "Solo is not open";
  if (!LP::SoloSettled()) return "Solo is mid-transition";
  if (MenuLaser::ModalOpen()) return "a popup is open";
  if (!LP::OpenNow(prev)) return "no song is open in the Solo list";
  return "";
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

class BrowseSongs : public Intention {
 public:
  char const* Id() const override { return "browse-songs"; }

  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving || a.Lying()) return 0;
    if (Clock() < nextAllowed) return 0;
    if (w.sinceSongEnded < 30) return 0;
    auto const& m = a.Feel();
    if (m.affection < 0.25f) return 0;
    float u = 0.03f + 0.35f * m.boredom * (0.5f + m.arousal) + 0.1f * m.mischief - 0.3f * Tiredness(m.energy);
    if (u <= 0) return 0;
    if (MenuLaser::SincePlayerInput() < kIdleBefore) return 0;
    if (SongRestore::Current() == SongRestore::Outcome::Pending) return 0;
    return ListFree() ? u : 0;
  }

  void Begin(Actor& a) override {
    beganAt = Clock();
    nextAllowed = beganAt + Rng::Range(360.0f, 720.0f);
    t = 0, listenFor = 0, checkTimer = 0, gazeTimer = 0;
    result.reset();
    mine = false, aimValid = false, laser = false, handedOver = false;
    log = "browse-songs:";
    backBase = LP::BackPresses();
    MenuLaser::CancelPressed();
    Rearm();
    if (auto why = WhyNot(prev); !why.empty()) {
      Note("not now: " + why);
      return Finish(a, "restored: not needed (nothing touched)");
    }
    yourTop = LP::TopRow();
    Note("start (song: " + PrivateLog::Song(prev.songName) + ")");
    a.Face(Expression::Joy, 0.5f, 1.5f);
    a.Say(Pick({"ooh, what's in here~", "can I look?", "hmm~ songs..."}));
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
      if (!acted && Clock() - refAt > kRearmEvery && MenuLaser::SincePlayerInput() > Clock() - refAt) Rearm(false);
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
        if (t > 1.0f) StartBrowse(a);
        break;

      case Step::Browse:
        Aim(a, dt);
        if (acted) return YouMoved(a), Status::Running;
        if (result && result->done) {
          bool ok = result->ok;
          std::string why = result->why;
          result.reset();
          if (ok) {
            Note("selected " + PrivateLog::Song(pick.songName));
            listenFor = Rng::Range(3.5f, 6.5f);
            Enter(Step::Listen);
            a.LookAt(a.MenuScreens(), 1.0f);
          } else if (why == "stopped") {
            lastWhy = "a click / trigger / thumbstick";
            YouMoved(a);
          } else {
            Note("selection failed (" + why + ")");
            HandOver(a);
          }
        } else if (t > kBrowseTimeout) {
          Note("timed out");
          LP::StopSelect();
          HandOver(a);
        }
        break;

      case Step::Listen:
        Aim(a, dt);
        if (acted) return YouMoved(a), Status::Running;
        if (t > 0.8f && !said) {
          said = true;
          bool likes = Rng::Chance(0.7f);
          a.Face(likes ? Expression::Joy : Expression::Relaxed, likes ? 0.8f : 0.4f, 2.5f);
          a.Say(likes ? (pick.wildcard ? Pick({"ooh, never heard this one~", "this sounds fun!", "hmm~ what's this one?"})
                                       : Pick({"ooh, this one~", "I like this one", "hehe, this one!"}))
                      : Pick({"hmm... nah", "not this one~", "eh, maybe not"}));
          if (likes) a.Feel().On(Feel::Explored, {});
        }
        if (t > listenFor * 0.6f && !glanced) glanced = true, a.LookAtPlayer(1.2f);
        if (t > listenFor) {
          Note("listened " + std::to_string((int)std::lround(t)) + " s");
          a.LookAtPlayer(1.0f);
          HandOver(a);
        }
        break;

      case Step::HandOver:
        if (SongRestore::Current() == SongRestore::Outcome::Yes) return Finish(a, "restored: " + SongRestore::Why()), Status::Running;
        if (SongRestore::Current() == SongRestore::Outcome::No) return Finish(a, "restored: " + SongRestore::Why()), Status::Running;
        if (t > kWatchRestore) {
          SongRestore::LogWhenDone();
          Finish(a, "restored: pending (until the player is idle; logged later)");
        }
        break;

      case Step::Finish:
        if (t >= 0.8f) return Status::Done;
        break;
    }
    return Status::Running;
  }

  void End(Actor& a) override {
    if (step_ != Step::Finish) {
      result.reset();
      if (step_ != Step::HandOver && mine) LP::StopSelect();
      Note("stopped");
      if (mine && !handedOver) SongRestore::Arm(prev, pick, yourTop), handedOver = true;
      if (handedOver && SongRestore::Current() == SongRestore::Outcome::Pending) {
        SongRestore::LogWhenDone();
        Log("restored: pending (until the player is idle; logged later)");
      } else {
        Log(handedOver ? "restored: " + SongRestore::Why() : "restored: not needed (nothing touched)");
      }
      if (mine) LP::End();
    }
    if (laser) MenuLaser::Reset();
    laser = false;
    step_ = Step::Finish;
  }

  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override { return LeaveIt::Now; }
  float Cooldown() const override { return 360.0f; }

 private:
  enum class Step { GetUp, Walk, Look, Browse, Listen, HandOver, Finish };

  void Enter(Step s) {
    step_ = s;
    t = 0;
    static char const* names[] = {"getting up", "walking over", "looking", "browsing", "listening",
                                  "restoring the selection (on idle)", "done"};
    step = names[(int)s];
  }

  void Note(std::string const& what) { log += " " + what + " |"; }
  void Log(std::string const& last) { }

  void Finish(Actor& a, std::string const& restored) {
    Log(restored);
    if (laser) MenuLaser::Reset();
    laser = false;
    if (mine) LP::End();
    Enter(Step::Finish);
    (void)a;
  }

  std::string Pick(std::vector<char const*> const& lines) {
    int n = (int)lines.size(), i = Rng::RangeInt(0, n - 1);
    if (n > 1 && lines[i] == lastLine) i = (i + 1 + Rng::RangeInt(0, n - 2)) % n;
    lastLine = lines[i];
    return lines[i];
  }

  void Rearm(bool moved = true) {
    you.Start(PoseOf(false), PoseOf(true));
    refAt = Clock();
    if (moved) stillSince = refAt;
  }

  bool Acted() {
    char const* why = nullptr;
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
    a.Say(Pick({"oh, never mind~", "ah, you're busy"}));
    a.Face(Expression::Relaxed, 0.5f, 1.5f);
    Finish(a, "restored: not needed (nothing touched)");
  }

  void YouMoved(Actor& a) {
    LP::StopSelect();
    result.reset();
    if (laser) MenuLaser::Reset();
    laser = false;
    Note(std::string("player moved (") + lastWhy + "): stopped");
    a.Say(Pick({"oh! go ahead~", "ah, sorry~ your turn", "oops, all yours"}));
    a.Face(Expression::Joy, 0.4f, 1.5f);
    a.LookAtPlayer(1.5f);
    HandOver(a);
  }

  void StartWalk(Actor& a) {
    V3 head = a.PlayerHead();
    V3 spot = v3(head.x + 0.75f, 0, head.z + 0.35f);
    V3 screens = a.MenuScreens();
    a.WalkTo(spot, std::atan2(screens.x - spot.x, screens.z - spot.z) * RAD);
    Enter(Step::Walk);
  }

  void StartBrowse(Actor& a) {
    if (!ListFree() || !LP::Selected(prev)) return Finish(a, "restored: not needed (the list changed before the start)");
    std::vector<LP::Pick> ok, wild;
    for (auto& c : LP::Candidates(12)) {
      if (c.levelId == prev.levelId || c.levelId == lastBrowsed || LP::RowOf(c) < 0) continue;
      if (SaberPlayDriver::PeekOffer().kind == SaberPlayDriver::OfferKind::Hand && LP::CantJoin(c)) continue;
      (c.wildcard ? wild : ok).push_back(c);
    }
    bool useWild = !wild.empty() && (ok.empty() || Rng::Chance(0.5f));
    auto& from = useWild ? wild : ok;
    if (from.empty()) {
      a.Say("hmm, nothing new~");
      return Finish(a, "restored: not needed (no suitable entry)");
    }
    pick = from[Rng::RangeInt(0, (int)from.size() - 1)];
    lastBrowsed = pick.levelId;
    auto r = std::make_shared<SelectResult>();
    bool started = LP::RunSelect(
        pick,
        [r](bool ok, std::string const& why) {
          r->done = true, r->ok = ok, r->why = why;
        },
        true, true);
    if (!started) {
      return Finish(a, "restored: not needed (selection not started)");
    }
    result = r;
    mine = true;
    MenuLaser::SetLaser(true);
    laser = true;
    said = glanced = false;
    Note("browsing to " + PrivateLog::Song(pick.songName) + (pick.wildcard ? " (wildcard)" : ""));
    a.Say(Pick({"hmm...", "let's see~", "ooh~"}));
    Enter(Step::Browse);
  }

  void HandOver(Actor& a) {
    if (laser) MenuLaser::Reset();
    laser = false;
    result.reset();
    SongRestore::Arm(prev, pick, yourTop);
    handedOver = true;
    if (mine) LP::End();
    Enter(Step::HandOver);
    (void)a;
  }

  void Aim(Actor& a, float dt) {
    if (!laser) return;
    V3 target;
    if (!LP::Focus(target)) target = a.MenuScreens();
    if (!aimValid) aim = target;
    aimValid = true;
    aim = lerp(aim, target, damp(7, dt));
    a.PointAt(true, aim, step_ == Step::Browse ? std::min(1.0f, t / 0.3f) : 1.0f);
    if ((gazeTimer -= dt) <= 0) {
      gazeTimer = 0.3f;
      a.LookAt(aim, 0.5f);
    }
  }

  static inline float nextAllowed = -1e9f;
  static inline std::string lastBrowsed;
  static inline char const* lastLine = nullptr;
  Step step_ = Step::Finish;
  float t = 0, listenFor = 0, checkTimer = 0, gazeTimer = 0, beganAt = 0, refAt = 0, stillSince = 0;
  int backBase = 0;
  YouActed you;
  char const* lastWhy = "";
  LP::Pick prev, pick;
  std::shared_ptr<SelectResult> result;
  bool mine = false;
  bool handedOver = false;
  int yourTop = -1;
  bool laser = false, aimValid = false, said = false, glanced = false;
  V3 aim{0, 1.4f, 3};
  std::string log;
};
PALSABER_INTENTION(BrowseSongs);
}
}
#endif
