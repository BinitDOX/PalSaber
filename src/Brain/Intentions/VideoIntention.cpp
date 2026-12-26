#include <algorithm>
#include <cmath>

#include "Brain/Intention.hpp"
#include "Npc/Tips.hpp"
#include "Core/Song.hpp"
#include "Npc/BusyParts.hpp"
#include "Npc/HandProps.hpp"
#include "Npc/NodShake.hpp"
#include "Npc/Photos.hpp"
#include "Npc/ShowWish.hpp"
#include "Npc/SongShots.hpp"
#include "Npc/SpectatorSpot.hpp"
#include "Npc/Video.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
using HandProps::Hold;
using HandProps::Kind;
constexpr float kInPocketOut = 0.60f, kInPocketIn = 0.80f;
constexpr float kRegret = 2.8f;
constexpr int kPerFilm = 3;

float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }
float lastFilm = -1e9f;
bool PhoneReady(Actor const& a) {
  return HandProps::Available(Kind::Phone) && a.HasAnim("Phone_Out") && a.HasAnim("Phone_Loop") && a.HasAnim("Phone_In");
}
V3 You() {
  V3 at, fwd;
  Photos::YourHead(at, fwd);
  return add(at, v3(0, -0.3f, 0));
}
float YawTo(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }
V3 Polar(float deg, float r) { return v3(std::sin(deg * DEG) * r, 0, std::cos(deg * DEG) * r); }
template <size_t N>
char const* Pick(char const* const (&lines)[N]) {
  return lines[Rng::RangeInt(0, (int)N - 1)];
}

class FilmInSong : public Intention {
 public:
  char const* Id() const override { return "film-song"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Song || w.posture != Posture::Standing || w.busyMoving || w.stayPut) return 0;
    if (!PhoneReady(a) || HandProps::HandsBusy() || HandProps::Active() != Kind::None || !Video::CanFilm()) return 0;
    auto s = Song::Current();
    if (!s.active || s.paused) return 0;
    if (s.length != length || s.time < lastTime - 1) NewMap(a, s);
    lastTime = s.time;
    if (s.time < from || s.time > s.length - 22 || Now() - lastFilm < 240) return 0;
    return busy.BusyWithin(s.time + 4 * s.songSpeed, s.time + 9 * s.songSpeed) ? 2.6f : 0;
  }
  void NewMap(Actor const& a, Song::Now const& s) const {
    length = s.length;
    busy.Plan([](float a, float b) { return Song::Density(a, b); }, s.length);
    auto const& m = a.Feel();
    float chance = std::clamp(0.25f + 0.2f * m.affection + 0.2f * m.mischief, 0.0f, 0.65f);
    bool will = SongShots::ForMap(Song::Which(), chance, Video::CanFilm()) == SongShots::Kind::Video;
    from = will ? Rng::Range(6, std::max(7.0f, 0.5f * s.length)) : 1e9f;
    if (will) ((void)0);
  }
  void Begin(Actor& a) override {
    phase = Phase::Done;
    from = 1e9f;
    if (!PhoneReady(a) || a.Now().context != GameContext::Song || a.Now().posture != Posture::Standing || a.Moving()) return;
    V3 here = flat(a.Position()), you = flat(a.PlayerHead());
    side = here.x >= 0 ? 1.0f : -1.0f;
    bool found = false;
    for (float r = std::max(2.25f, std::min(2.6f, len(here))); r <= 3.01f && !found; r += 0.25f) {
      start = Polar(side * Rng::Range(100, 112), r), back = Polar(180 + side * Rng::Range(-8, 8), r + 0.1f), end = Polar(-side * Rng::Range(100, 112), r);
      found = true;
      for (V3 p : {start, back, end})
        if (len(sub(p, you)) < 1.7f || !SpectatorSpot::Good(p)) found = false;
    }
    if (!found) return ((void)0);
    float away = YawTo(you, back);
    selfieYaw = away + (Rng::Chance(0.5f) ? 1 : -1) * Rng::Range(28, 40);
    selfieFor = Rng::Range(2.6f, 3.8f);
    lastFilm = Now();
    if (len(sub(here, start)) > 0.4f) a.WalkTo(start, YawTo(start, you));
    phase = Phase::ToStart;
    t = 0;
    step = "walking round to film";
  }
  Status Tick(Actor& a, float dt) override {
    float was = t;
    t += dt;
    auto s = Song::Current();
    bool out = phase != Phase::ToStart && phase != Phase::In && phase != Phase::Done;
    if (out && HandProps::Active() != Kind::Phone) return Video::Stop("the hand was needed"), Status::Done;
    if (a.Now().context != GameContext::Song || !s.active) {
      Video::Stop("the map is over");
      if (HandProps::Active() == Kind::Phone) HandProps::Drop();
      return Status::Done;
    }
    if (s.paused && phase != Phase::In) {
      Video::Stop("paused");
      return out ? PutAway(a) : Status::Done;
    }
    if (out && phase != Phase::Out) {
      if (phase == Phase::Selfie) {
        V3 fwd = v3(std::sin(selfieYaw * DEG), 0, std::cos(selfieYaw * DEG));
        HandProps::HoldPhone(Hold::Aim, add(a.Position(), add(mul(fwd, 1.0f), v3(0, 1.85f, 0))));
        V3 phone;
        if (HandProps::PhonePosition(phone)) a.LookAt(phone, 0.3f);
      } else {
        HandProps::HoldPhone(Hold::Aim, You());
        a.LookAtPlayer(0.3f);
      }
    }
    bool filmed = phase == Phase::Round || phase == Phase::Selfie || phase == Phase::Back || phase == Phase::FilmB;
    if (filmed && !Video::Filming() && !a.Moving()) return Video::Stop("15 s"), PutAway(a);
    switch (phase) {
      case Phase::ToStart:
        if (a.Moving() && t < 7) return Status::Running;
        HandProps::Reserve(Kind::Phone);
        a.Loop("Idle_Loop", 0.25f);
        a.Once("Phone_Out", 0.25f);
        return Next(Phase::Out, "taking out the phone");
      case Phase::Out:
        if (was < kInPocketOut && t >= kInPocketOut) HandProps::Show(Kind::Phone);
        if (t > 1.0f) HandProps::HoldPhone(Hold::Aim, You());
        if (!a.OnceDone()) return Status::Running;
        Video::Selfie(false);
        Video::Start();
        if (Rng::Chance(0.4f)) a.Say(Pick({"hehe, I'm filming~", "don't mind me~", "smile!"}));
        a.Face(Expression::Joy, 0.5f, 2);
        filmA = Rng::Range(1.2f, 2.2f);
        return Next(Phase::FilmA, "filming player");
      case Phase::FilmA:
        if (t < filmA) return Status::Running;
        a.WalkTo(back, selfieYaw);
        a.SetWalkSpeed(0.95f);
        return Next(Phase::Round, "filming, walking round behind player");
      case Phase::Round:
        if (a.Moving() && t < 9) return Status::Running;
        Video::Selfie(true);
        a.Face(Rng::Chance(0.3f) ? Expression::Wink : Expression::Joy, 0.9f, selfieFor + 0.5f);
        a.HeadTilt(0, (Rng::Chance(0.5f) ? 1 : -1) * Rng::Range(6, 12), selfieFor);
        if (Rng::Chance(0.5f)) a.Say(Pick({"selfie~!", "us and the notes!", "hehe, peace~"}));
        return Next(Phase::Selfie, "a selfie with player behind");
      case Phase::Selfie:
        if (t < selfieFor) return Status::Running;
        Video::Selfie(false);
        a.WalkTo(end, YawTo(end, a.PlayerHead()));
        a.SetWalkSpeed(0.95f);
        return Next(Phase::Back, "filming, walking further round");
      case Phase::Back:
        if (a.Moving() && t < 9) return Status::Running;
        filmA = Rng::Range(0.8f, 1.5f);
        return Next(Phase::FilmB, "filming player");
      case Phase::FilmB:
        if (t < filmA && Video::Filming()) return Status::Running;
        Video::Stop("finished");
        if (Rng::Chance(0.35f)) a.Say("got it~");
        return PutAway(a);
      case Phase::In:
        if (was < kInPocketIn && t >= kInPocketIn) HandProps::PutAway();
        if (!a.OnceDone()) return Status::Running;
        phase = Phase::Done;
        return Status::Done;
      case Phase::Done: break;
    }
    return Status::Done;
  }
  void End(Actor& a) override {
    Video::Stop("interrupted");
    if (HandProps::Active() == Kind::Phone) HandProps::Drop();
    phase = Phase::Done;
  }
  bool Interruptible() const override { return phase == Phase::Done; }
  float Cooldown() const override { return 5; }

 private:
  enum class Phase { ToStart, Out, FilmA, Round, Selfie, Back, FilmB, In, Done };
  Status Next(Phase p, char const* what) {
    phase = p, t = 0, step = what;
    return Status::Running;
  }
  Status PutAway(Actor& a) {
    a.Once("Phone_In", 0.3f);
    return Next(Phase::In, "putting the phone away");
  }
  Phase phase = Phase::Done;
  float t = 0, side = 1, selfieYaw = 0, selfieFor = 3, filmA = 1.5f;
  V3 start{0, 0, 0}, back{0, 0, 0}, end{0, 0, 0};
  mutable BusyParts busy;
  mutable float length = -1, lastTime = 0, from = 1e9f;
};
PALSABER_INTENTION(FilmInSong);

ShowWish filmWish;

class ShowVideo : public Intention {
 public:
  char const* Id() const override { return "show-video"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    int undecided = Video::Store().Undecided();
    bool around = w.beingWatched || w.sinceLookedAt < 90;
    if (filmWish.Update(Now(), w.context == GameContext::Menu, around, undecided * kPerFilm, 0) && undecided) {
      auto r = filmWish.Last();
    }
    if (w.context != GameContext::Menu || w.busyMoving || a.Lying() || !PhoneReady(a) || HandProps::HandsBusy() || HandProps::Active() != Kind::None) return 0;
    return filmWish.Due(Now()) == ShowWish::Kind::New ? 3.2f : 0;
  }
  void Begin(Actor& a) override {
    phase = Phase::Done;
    calledAway = false;
    if (!PhoneReady(a) || a.Now().context != GameContext::Menu || a.Moving() || a.Lying()) return;
    if (!Video::Store().Newest()) return ((void)0);
    if (a.Now().posture != Posture::Standing) {
      a.StandUp();
      Next(Phase::Rise, "getting up with the phone");
      return;
    }
    TakeOut(a);
  }
  Status Tick(Actor& a, float dt) override {
    float was = t;
    t += dt;
    bool inHand = phase != Phase::Rise && phase != Phase::Out && phase != Phase::In && phase != Phase::Done;
    if ((phase == Phase::Out || inHand) && HandProps::Active() != Kind::Phone) return Status::Done;
    if (inHand && a.Now().context != GameContext::Menu) return HandProps::Drop(), Status::Done;
    if (calledAway && inHand) {
      calledAway = false;
      if (phase == Phase::Go) a.StopHere();
      return PutAway(a);
    }
    switch (phase) {
      case Phase::Rise:
        if (a.Now().context != GameContext::Menu || t > 8) return Status::Done;
        if (t > 0.3f && !a.Moving() && a.Now().posture == Posture::Standing) TakeOut(a);
        return Status::Running;
      case Phase::Out:
        if (was < kInPocketOut && t >= kInPocketOut) HandProps::Show(Kind::Phone);
        if (!a.OnceDone()) return Status::Running;
        return Go(a);
      case Phase::Go: return TickGo(a);
      case Phase::Show: return TickShow(a, dt);
      case Phase::Told: return TickTold(a, dt);
      case Phase::In:
        if (was < kInPocketIn && t >= kInPocketIn) HandProps::PutAway();
        if (!a.OnceDone()) return Status::Running;
        phase = Phase::Done;
        return Status::Done;
      case Phase::Done: break;
    }
    return Status::Done;
  }
  void End(Actor& a) override {
    filmWish.Missed(Now());
    Video::Close();
    if (HandProps::Active() == Kind::Phone) HandProps::Drop();
    if (phase != Phase::Done && !a.Moving() && a.Now().posture == Posture::Standing) a.Loop("Idle_Loop", 0.3f);
    phase = Phase::Done;
  }
  bool Interruptible() const override { return phase == Phase::Done; }
  LeaveIt ForYou(Actor const&) const override { return phase == Phase::Done || phase == Phase::Rise ? LeaveIt::Now : LeaveIt::Soon; }
  void WrapUp(Actor&) override { calledAway = true; }
  float Cooldown() const override { return 0; }

 private:
  enum class Phase { Rise, Out, Go, Show, Told, In, Done };
  Status Next(Phase p, char const* what) {
    phase = p, t = 0, step = what;
    return Status::Running;
  }
  void TakeOut(Actor& a) {
    HandProps::Reserve(Kind::Phone);
    a.Loop("Phone_Loop", 0.25f);
    a.Once("Phone_Out", 0.25f);
    Next(Phase::Out, "taking out the phone");
  }
  Status Go(Actor& a) {
    showing = Video::Store().Newest();
    if (!showing || !Video::Play(showing)) return PutAway(a);
    gone = seen = false;
    V3 you = flat(a.PlayerHead()), d = flat(sub(a.Position(), you));
    float dist = len(d);
    d = dist > 0.1f ? norm(d) : v3(1, 0, 0.3f);
    if (dist > 1.0f || dist < 0.65f) a.WalkTo(add(you, mul(d, 0.8f)), YawTo(d, v3(0, 0, 0)));
    else if (!a.FacesPlayer()) a.WalkTo(a.Position(), YawTo(d, v3(0, 0, 0)));
    a.LookAtPlayer(2);
    a.Face(Expression::Joy, 0.7f, 2.5f);
    a.Say(Pick({"look, I filmed you!", "wanna see? I made a video~", "hehe, look at you go!"}));
    return Next(Phase::Go, "coming to show a video");
  }
  Status TickGo(Actor& a) {
    if (a.Moving() && t < 14) return Status::Running;
    if (len(flat(sub(a.PlayerHead(), a.Position()))) > 1.5f) {
      return PutAway(a);
    }
    head.Reset();
    noteAt = -9;
    a.Loop("Idle_Loop", 0.3f);
    return Next(Phase::Show, "showing a video");
  }
  Status TickShow(Actor& a, float dt) {
    V3 at, fwd;
    Photos::YourHead(at, fwd);
    HandProps::HoldPhone(Hold::Show, at);
    if (Video::Playing() != showing) {
      if (t > 4) return ((void)0), PutAway(a);
      head.Reset();
      return Status::Running;
    }
    if (!seen) {
      seen = true;
      shownAt = t;
      filmWish.Shown(Now(), false);
    }
    a.LookAtPlayer(0.4f);
    float s = t - shownAt, ask = std::max(4.0f, std::min(Video::Length() + 0.5f, 9.0f));
    if (s > ask && s - dt <= ask) {
      a.Say(Pick({"shall I keep it?", "cute, right? keep it?", "good one?"}));
      a.HeadTilt(0, Rng::Chance(0.5f) ? 9.0f : -9.0f, 1.6f);
    }
    auto answer = s > 0.9f ? Answer(at, fwd, dt) : NodShake::Answer::None;
    if (answer == NodShake::Answer::Yes) return Keep(a);
    if (answer == NodShake::Answer::No) {
      head.Reset();
      a.Face(Expression::Surprised, 0.5f, 1.2f);
      a.Say("no? delete it?");
      return Next(Phase::Told, "asking whether to delete it");
    }
    float d = len(flat(sub(at, a.Position())));
    if (s < std::clamp(1.6f * Video::Length(), 14.0f, 24.0f) + Tips::ExtraWaitFor("ask:keep-clip") && d < 1.8f) return Status::Running;
    a.Face(Expression::Relaxed, 0.4f, 2);
    a.Say("okay, later~");
    return PutAway(a);
  }
  Status TickTold(Actor& a, float dt) {
    V3 at, fwd;
    Photos::YourHead(at, fwd);
    HandProps::HoldPhone(Hold::Show, at);
    a.LookAtPlayer(0.4f);
    if (!gone) {
      if (Answer(at, fwd, dt) == NodShake::Answer::Yes) return Keep(a);
      if (t < kRegret) return Status::Running;
      gone = true;
      t = 0;
      if (!Video::Store().Delete(showing)) return PutAway(a);
      Video::Show(Video::Mark::Deleted);
      auto& m = a.Feel();
      if (Rng::Chance(std::clamp(0.2f + 0.6f * m.valence + 0.2f * m.mischief, 0.0f, 0.85f))) {
        a.Face(Expression::Joy, 0.7f, 2.2f);
        a.Say(Pick({"haha, okay, gone!", "hehe, I'll film a better one", "okay okay, deleted~"}));
      } else {
        a.Face(Expression::Angry, 0.35f, 2.2f);
        a.Say(Pick({"mou... I liked that one", "hmph. gone", "aww... okay"}));
        m.valence = clamp01(m.valence - 0.02f);
      }
      return Status::Running;
    }
    if (t < 1.6f) return Status::Running;
    return PutAway(a);
  }
  Status Keep(Actor& a) {
    if (!Video::Store().Keep(showing)) ((void)0);
    Video::Show(Video::Mark::Kept);
    a.Face(Expression::Joy, 0.9f, 3);
    a.FaceMicro(MicroKind::BrowFlash, 1);
    a.Say(Pick({"yay! I'm keeping it", "hehe, saved~", "our first movie!"}));
    a.HeadTilt(0, Rng::Chance(0.5f) ? 10.0f : -10.0f, 1.5f);
    auto& m = a.Feel();
    m.valence = clamp01(m.valence + 0.05f), m.affection = clamp01(m.affection + 0.006f);
    gone = true;
    phase = Phase::Told;
    t = -0.6f;
    return Status::Running;
  }
  Status PutAway(Actor& a) {
    Video::Close();
    a.Loop("Idle_Loop", 0.25f);
    a.Once("Phone_In", 0.25f);
    return Next(Phase::In, "putting the phone away");
  }
  NodShake::Answer Answer(V3 at, V3 fwd, float dt) {
    V3 phone;
    if (!HandProps::PhonePosition(phone)) return NodShake::Answer::None;
    auto answer = head.Update(fwd, sub(phone, at), dt);
    if (!head.Note().empty() && t - noteAt > 2) noteAt = t, ((void)0);
    if (answer != NodShake::Answer::None) Tips::Hook(answer == NodShake::Answer::Yes ? "answer:yes" : "answer:no");
    return answer;
  }
  Phase phase = Phase::Done;
  float t = 0, shownAt = 0, noteAt = -9;
  int showing = 0;
  bool gone = false, seen = false, calledAway = false;
  NodShake head;
};
PALSABER_INTENTION(ShowVideo);
}
}
