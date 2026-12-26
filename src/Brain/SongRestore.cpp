#include "Core/PrivateLog.hpp"
#include "Brain/SongRestore.hpp"

#include "Brain/SongRestoreRules.hpp"
#include "Brain/YouActed.hpp"
#include "Core/Context.hpp"
#include "Npc/MenuLaser.hpp"
#include "UnityEngine/Time.hpp"
#include "logging.hpp"

namespace PalSaber::SongRestore {
namespace {
namespace LP = LevelPicker;
Rules rules;
LP::Pick yours, hers;
Outcome outcome = Outcome::None;
std::string why;
bool logLate = false;
float checkTimer = 0, refAt = 0;
int backBase = 0, yourTop = -1, startsBase = 0, token = 0;
YouActed you;

float Clock() { return UnityEngine::Time::get_realtimeSinceStartup(); }
YouActed::Pose PoseOf(bool right) {
  YouActed::Pose p;
  p.have = MenuLaser::PlayerController(right, p.pos, &p.fwd);
  return p;
}
void Rearm() {
  you.Start(PoseOf(false), PoseOf(true));
  refAt = Clock();
}
void Close(Outcome o, std::string const& w) {
  outcome = o, why = w;
  if (logLate) ((void)0);
  logLate = false;
}
}

void Arm(LevelPicker::Pick const& y, LevelPicker::Pick const& h, int yourTop_) {
  if (rules.armed) Close(Outcome::No, "superseded by a new browse");
  yours = y, hers = h, yourTop = yourTop_;
  rules.Arm(Clock(), yourTop_);
  startsBase = LP::LevelStarts();
  token = 0;
  outcome = Outcome::Pending, why.clear(), logLate = false;
  backBase = LP::BackPresses();
  checkTimer = 0;
  Rearm();
}

void LogWhenDone() {
  if (rules.armed) logLate = true;
}
Outcome Current() { return outcome; }
std::string const& Why() { return why; }

void Update(float dt) {
  if (!rules.armed) return;
  if ((checkTimer -= dt) > 0) return;
  checkTimer = 0.1f;
  See s;
  s.now = Clock();
  s.menu = Context::Current() == GameContext::Menu;
  s.levelStarted = LP::LevelStarts() != startsBase;
  s.undoRunning = token != 0 && LP::UndoToken() == token;
  if (!s.undoRunning) token = 0;
  if (s.menu && !s.levelStarted) {
    s.soloOpen = LP::SoloOpen();
    s.sinceInput = MenuLaser::SinceButtons();
    s.moved = you.Moved(PoseOf(false), PoseOf(true)) != nullptr || LP::BackPresses() != backBase;
    backBase = LP::BackPresses();
    if (s.moved || s.now - refAt > 1.5f) Rearm();
    if (s.soloOpen) {
      s.settled = LP::SoloSettled();
      s.top = LP::TopRow();
      s.yoursSelected = LP::Selected(yours);
      s.yoursShowing = s.yoursSelected || LP::ShowsLevelOf(yours);
      s.hersShowing = LP::ShowsLevelOf(hers);
      s.otherOwner = LP::Busy() || LP::SessionActive() || MenuLaser::PointersTaken() || (LP::UndoRunning() && !s.undoRunning);
      s.modal = s.settled && !s.otherOwner && s.sinceInput > Rules::kStillReopened && MenuLaser::ModalOpen();
    }
  }
  Act act = rules.Step(s);
  switch (act) {
    case Act::Wait: break;
    case Act::Reselect:
    case Act::ReselectKeepList:
      token = LP::Reselect(yours, act == Act::Reselect) ? LP::UndoToken() : 0;
      if (!token) rules.Refused();
      break;
    case Act::StopUndo:
      LP::StopUndo(token);
      token = 0;
      break;
    case Act::DoneScrollBack:
      LP::ScrollTopTo(yourTop);
      Close(Outcome::Yes, "yes, and the list position");
      break;
    case Act::Done: Close(Outcome::Yes, "yes"); break;
    case Act::Drop: Close(Outcome::No, "no (" + rules.why + ")"); break;
  }
}
}
