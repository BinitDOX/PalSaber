#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "Brain/Intention.hpp"
#include "Npc/PlayerInput.hpp"
#include "Brain/SongShow.hpp"
#include "Config.hpp"
#include "Core/ScoreGuard.hpp"
#include "Core/Song.hpp"
#include "GlobalNamespace/OVRInput.hpp"
#include "Npc/FreeHand.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/HighFive.hpp"
#include "Npc/Duel.hpp"
#include "Npc/SaberControl.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Npc/SpectatorSpot.hpp"
#include "Npc/Voice.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"
#include "Npc/SongEndSpot.hpp"
#include "Brain/SongEndHandBack.hpp"

namespace PalSaber {
namespace {
using namespace M;
namespace Drv = SaberPlayDriver;

constexpr float kCalmToTake = 2.2f;
constexpr float kCalmToGiveBack = 4.0f;
constexpr float kCalmToGiveBackLate = 3.0f;
constexpr float kOfferWait = 6.0f;
constexpr float kGiveBackWithin = 45.0f, kGiveBothBackWithin = 15.0f;
constexpr float kTakeBackDistance = 0.35f;
constexpr float kWalkSpeed = 0.85f;
constexpr float kMinSongTime = 15.0f;
constexpr int kMaxPerMap = 3;
constexpr float kComeEarly = 12.0f;
constexpr float kPlayX = HandOver::kPlayX, kPlayZ = HandOver::kPlayZ;
constexpr int kComboWorthASorry = 20;
constexpr float kSorryEvery = 25;
constexpr float kStepSpeed = 1.4f;
constexpr float kHurrySpeed = 2.2f;
constexpr float kGoodbyeLeast = 1.8f;
constexpr float kGoodbyeYours = 2.5f;
constexpr float kGiveTakes = 1.2f;
constexpr float kHandBackLeast = 2.2f;
constexpr float kHandBackReach = 1.4f;
constexpr float kOfferTimeLeft = 10.0f;
constexpr float kSongKeepOut = 2.0f;

float FaceTowards(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }

bool MapAllows(Song::Now const& s) {
  return s.active && !s.paused && !s.multiplayer && !s.replay && !s.rotating && !s.customGeometry && !s.campaign;
}
float Real(float songSeconds, Song::Now const& s) { return songSeconds / std::max(0.5f, s.songSpeed); }
struct Gap {
  float start = 0, length = 0;
};
Gap LongestGap(Song::Now const& song, float within) {
  static std::vector<Song::NoteInfo> notes;
  float speed = std::max(0.5f, song.songSpeed), w = std::max(0.0f, within);
  Song::NotesBetween(song.time, song.time + (w + 15) * speed, -1, notes);
  if (notes.empty()) return {0, std::max(0.0f, (song.length - song.time) / speed)};
  Gap best;
  float from = 0;
  for (size_t i = 0; i < notes.size() && from <= w; i++) {
    float next = (notes[i].time - song.time) / speed;
    if (next - from > best.length) best = {from, next - from};
    from = next + 0.12f;
  }
  return best;
}
bool SettingsAllow() {
  auto& c = getPluginConfig();
  return c.Enabled.GetValue() && c.InSong.GetValue() && !SaberControl::OneSaber() && !Duel::NotThisMap();
}

bool OfferSettingsAllow() {
  auto& c = getPluginConfig();
  return c.Enabled.GetValue() && c.InSong.GetValue();
}

class StealSaber : public Intention {
 public:
  char const* Id() const override { return "steal-saber"; }

  float Utility(Actor const& a) const override {
    auto& w = a.Now();
    if (w.context != GameContext::Song || w.busyMoving || w.posture != Posture::Standing) return 0;
    if (!dynamic_cast<Drv::Walker const*>(&a)) return 0;
    auto song = Song::Current();
    if (Drv::OfferPending()) {
      Drv::StampOffer(w.songEndCount);
      if (Drv::OfferPending()) return OfferUtility(a, song);
    }
    if (!SettingsAllow() || !MapAllows(song)) return 0;
    NewMapCheck(w);
    TrackStruggle(song);
    using SongShow::Show;
    if (SongShow::Planned(a) != Show::Steal) return 0;
    if (stealsThisMap >= kMaxPerMap) return SongShow::GiveUp(Show::Steal, "no attempts left"), 0;
    int saber = SongShow::SaberOnHerSide(a);
    if (auto no = SaberControl::WhyNotTake(saber))
      return SongShow::Waiting(Show::Steal, std::string("saber not takeable now: ") + no), 0;
    float there = 1.3f * len(flat(sub(a.Position(), v3(a.Position().x < 0 ? -kPlayX : kPlayX, 0, kPlayZ)))) / kWalkSpeed + 2;
    float speed = std::max(0.5f, song.songSpeed), soonest = song.time + there * speed;
    if (gapAt < soonest) {
      float after = std::max({soonest, kMinSongTime, SongShow::StartAfter()});
      gapAt = SongShow::NextGap(song, after, 2.5f, saber);
      if (gapAt < 0 || gapAt > song.length * 0.65f) gapAt = SongShow::NextGap(song, after, SongShow::kStealGap, saber);
      if (gapAt < 0) gapAt = SongShow::NextGap(song, soonest, SongShow::kStealGap, saber);
      if (gapAt < 0) return SongShow::GiveUp(Show::Steal, "no gap long enough is left"), 0;
    }
    if (Real(gapAt - song.time, song) > there + kComeEarly)
      return SongShow::Waiting(Show::Steal, fmt::format("for the gap at {:.0f} s", gapAt)), 0;
    return SongShow::Now(Show::Steal);
  }

  void Begin(Actor& a) override {
    walker = dynamic_cast<Drv::Walker*>(&a);
    auto song = Song::Current();
    NewMapCheck(a.Now());
    int forced = -1;
    Drv::Offer offer = !debug && Drv::OfferPending() ? Drv::PeekOffer() : Drv::Offer{};
    friendly = offer.kind != Drv::OfferKind::None;
    bool inHand = false;
    offeredHand = offer.kind == Drv::OfferKind::Hand;
    offerHand = offer.playerHand;
    phase = Phase::Approach;
    t = 0;
    sabers.clear();
    mine = false;
    goodbye = false, keepsToMenu = false;
    carriedHand[0] = carriedHand[1] = -1;
    handBack = false;
    given = 0;
    lostSoFar = -1, sorryFor = Nothing;
    if (a.Now().context != GameContext::Song) {
      phase = Phase::Leave;
      step = "not in a map";
      return;
    }
    if (!walker) {
      if (offer.kind == Drv::OfferKind::Held) {
        Drv::TakeOffer();
        Drv::Release(offer.saber);
      }
      Bail(a, "no movement control");
      return;
    }
    if (offer.kind == Drv::OfferKind::Held) return BeginHeldOffer(a, offer.saber, song);
    if (offer.kind == Drv::OfferKind::Hand) {
      int s = SaberInHand(offer.playerHand);
      inHand = HandOver::InHerHand() == offer.playerHand;
      if (s < 0 || SaberControl::WhyNotTake(s, inHand)) {
        Bail(a, "offered saber not takeable");
        return;
      }
      forced = s == 0 ? 1 : 2;
    }

    bool both = forced == 3 || (!debug && !friendly && Struggling(song) && SongShow::NextGap(song, gapAt - 0.1f, 6, -1) == gapAt && Rng::Chance(0.35f));
    int one = forced == 1 ? 0 : forced == 2 ? 1 : SongShow::SaberOnHerSide(a);
    if (forced != 1 && forced != 2 && !SaberControl::CanTake(one)) one = 1 - one;
    if (both && SaberControl::CanTake(0) && SaberControl::CanTake(1)) {
      sabers = {one, 1 - one};
    } else if (!SaberControl::WhyNotTake(one, inHand)) {
      sabers = {one};
    } else {
      Bail(a, "no saber to take");
      return;
    }
    if (!friendly) stealsThisMap++;
    sneaks = !friendly && forced <= 0;
    int hand0 = SaberControl::HeldInHand(sabers[0]);
    for (int s : sabers) ownRight[s] = OwnHandIsRight(s);
    side = (offeredHand || sneaks) && hand0 >= 0 ? (hand0 == 0 ? -1.0f : 1.0f) : HandSide(sabers[0]);
    beside = offeredHand || sneaks;

    auto& m = a.Feel();
    Drv::SetStyle(ExpertSkill(a), 0.85f + 0.3f * m.arousal);
    Drv::SetTrickMood(m.mischief, m.energy);

    if (StartInHand(a, song)) return;
    V3 hand;
    if (!SaberControl::PlayerHandPose(sabers[0], &hand, nullptr)) {
      Bail(a, "no hand");
      return;
    }
    V3 spot = add(flat(hand), v3(side * 0.45f, 0, 0.05f));
    if (len(spot) < 0.5f) spot = mul(norm(spot), 0.5f);
    if (beside) spot = v3(side * kPlayX, 0, kPlayZ);
    walker->WalkToSpot(spot, FaceTowards(spot, beside ? v3(0, 0, 0.2f) : flat(hand)),
                       beside ? std::min(kPlayX, RadiusNow()) : 0.4f);
    approachSpot = spot;
    a.Face(Expression::Joy, friendly ? 0.8f : 0.5f, 0);
    a.Say(friendly ? "ooh, can I?" : "hehe...");
    step = friendly ? "coming for the offered saber" : "approaching the saber";
  }

  Status Tick(Actor& a, float dt) override {
    auto song = Song::Current();
    if (a.Now().context != GameContext::Song || !song.active) {
      if (keepsToMenu && mine && StillHolding() && a.Now().context == GameContext::Song && SongEndHandBack::Carrying()) return Status::Running;
      ReleaseMine();
      return Status::Done;
    }
    if (song.paused) {
      gripWas[0] = gripWas[1] = true;
      bool any = false;
      if (mine)
        for (int s : sabers)
          if (Has(s) && HandOver::PauseTakeBack(s)) {
            Drv::Release(s);
            any = true;
          }
      if (any) {
        HandOver::YouPlayIt();
        a.Say("oh, here!");
        a.LookAtPlayer(2);
        pauseTook = !StillHolding();
      }
      return Status::Running;
    }
    if (std::exchange(pauseTook, false)) return Leave(a, "taken back in the pause");
    if (HandOver::HasPending()) return Status::Running;
    if (!mine && HandOver::Catching() && (phase == Phase::EyeContact || (phase == Phase::Approach && !a.Moving())))
      return Status::Running;
    if (offeredHand && !mine && (phase == Phase::Approach || phase == Phase::EyeContact)) {
      auto o = Drv::PeekOffer();
      if (o.kind != Drv::OfferKind::Hand) return Leave(a, "the offer has ended");
      if (o.playerHand != offerHand) {
        Begin(a);
        return Status::Running;
      }
    }
    t += dt;
    switch (phase) {
      case Phase::Approach: {
        if (a.Moving()) {
          float left = 1.3f * len(flat(sub(approachSpot, walker->Position()))) / kWalkSpeed;
          if (!debug && !beside && Real(Song::TimeToNextNote(song.time), song) < left + kCalmToTake)
            return Bail(a, "not in time");
          return Status::Running;
        }
        if (!debug && ((!beside && Real(Song::TimeToNextNote(song.time), song) < kCalmToTake + 1.0f) ||
                       !(friendly ? OfferSettingsAllow() : SettingsAllow())))
          return Bail(a, "too late");
        if (!beside)
          for (int s : sabers)
            if (!SaberControl::CanTake(s)) return Bail(a, "not takeable");
        a.Loop("Idle_Loop", 0.3f);
        a.LookAtPlayer(2.5f);
        a.Face(friendly ? Expression::Joy : a.Feel().mischief > 0.5f ? Expression::Wink : Expression::Smug, 0.9f, 1.5f);
        wait = Rng::Range(0.5f, 1.3f);
        lookedAt = 0;
        Enter(Phase::EyeContact, "eye contact");
        return Status::Running;
      }
      case Phase::EyeContact:
        if (t < wait) return Status::Running;
        if (offeredHand) {
          std::vector<Song::NoteInfo> later;
          Song::NotesBetween(song.time + kOfferTimeLeft * std::max(0.5f, song.songSpeed), song.length + 1, -1, later);
          if (later.empty()) return Bail(a, "the map is nearly over");
          bool free = SaberControl::CanTake(sabers[0]);
          if (t - dt < wait) takeBy = kOfferWait;
          if (!free) takeBy = std::max(takeBy, t + 2.5f);
          Gap gap = LongestGap(song, takeBy - t);
          if (!free || gap.start > 0.02f) {
            if (t - lookedAt > 2.5f) lookedAt = t, a.LookAtPlayer(2.6f);
            step = free ? "in place, waiting for a gap" : "in place, waiting for the trick to end";
            return Status::Running;
          }
        } else if (sneaks) {
          static std::vector<Song::NoteInfo> next;
          Song::NotesBetween(song.time, song.time + 10, sabers.size() > 1 ? -1 : sabers[0], next);
          float gap = next.empty() ? 10.0f : Real(next[0].time - song.time, song);
          if (gap < SongShow::kStealGapLeft || (!debug && song.time < gapAt) || !SaberControl::CanTake(sabers[0])) {
            if (t > kComeEarly + 8) return Bail(a, "no gap found");
            if (t - lookedAt > 2.5f) lookedAt = t, a.LookAtPlayer(2.6f);
            step = "in place, waiting for the next gap";
            return Status::Running;
          }
        } else if (!debug && Real(Song::TimeToNextNote(song.time), song) < kCalmToTake) return Bail(a, "next note too close");
        for (int s : sabers)
          if (!SaberControl::CanTake(s)) return Bail(a, "not takeable");
        mine = true;
        for (size_t i = 0; i < sabers.size(); i++)
          Drv::Reach(sabers[i], sabers.size() > 1 ? ownRight[sabers[i]] : side < 0);
        Enter(Phase::Reach, "taking a saber");
        return Status::Running;
      case Phase::Reach: {
        bool waiting = false, any = false;
        for (int s : sabers) {
          if (Drv::Holding(s)) any = true;
          else if (Drv::State(s) == Drv::Phase::Reaching) waiting = true;
        }
        if (waiting) return Status::Running;
        std::vector<int> got;
        for (int s : sabers)
          if (Drv::Holding(s)) got.push_back(s);
        sabers = got;
        if (!any) return Bail(a, "missed");
        for (int s : sabers)
          if (Drv::RightArm(s) != ownRight[s] && !Drv::SwitchHand(s))
            ((void)0);
        SongShow::Happened(a, friendly ? SongShow::Show::None : SongShow::Show::Steal, friendly ? "saber given" : "saber taken");
        a.Face(Expression::Joy, 1, 2);
        if (friendly) Drv::TakeOffer();
        if (beside)
          for (int s : sabers) ScoreGuard::SetSettling(s, true);
        if (friendly) a.Say(Rng::Chance(0.5f) ? "thanks~" : "let's play!");
        else a.Say(Rng::Chance(0.5f) ? "my turn!" : "lend me this~");
        a.Feel().On(Feel::StoleSaber, {});
        GoToPlaySpot();
        return Status::Running;
      }
      case Phase::ToSpot:
        if (TakenBack(a)) return Leave(a, "taken back");
        if (!StillHolding()) return Lost(a);
        if (a.Moving()) {
          float speed = 0;
          V3 left = walker ? walker->StepLeft(speed) : v3(0, 0, 0);
          if (len(left) > 0) Drv::Walking(left, speed), sidestep = true;
          Sorry(a, song, dt, true);
          if (sidestep) WatchNotes(a, dt);
          return Status::Running;
        }
        return InPlace(a, song);
      case Phase::Play: {
        if (!StillHolding()) return Lost(a);
        Sorry(a, song, dt);
        WatchNotes(a, dt);
        if (TakenBack(a)) return Leave(a, "taken back");
        if (!StillHolding()) return Lost(a);
        Judge(song);
    bool askNow = false;
        if (!askNow && GoodbyeTime(song)) return Goodbye(a, song);
        bool keeps = friendly && !doingBadly;
        bool ending = !keeps && song.length - song.time < 4;
        bool lastDone = Song::TimeToNextNote(song.time) > 1e5f;
        if (lastDone && !askNow && !ending && Real(Song::TimeToNextObject(song.time), song) < kCalmToGiveBack)
          return Status::Running;
        if (!askNow && !lastDone && (keeps || (!ending && !doingBadly && t < playFor))) return Status::Running;
        if (!askNow && !ending && !lastDone) {
          waitedForCalm += dt;
          float within = (sabers.size() > 1 ? kGiveBothBackWithin : kGiveBackWithin) - waitedForCalm;
          Gap gap = LongestGap(song, std::min(within, Real(song.length - song.time, song) - 6));
          if (gap.start > 0.02f) return Status::Running;
          if (gap.length < kCalmToGiveBackLate) {
            ReleaseMine();
            return Leave(a, "returned between the notes");
          }
        }
        a.Face(Expression::Joy, 0.7f, 2);
        a.LookAtPlayer(3);
        if (lastDone && !askNow && friendly && Real(song.length - song.time, song) >= kGoodbyeLeast) return Goodbye(a, song);
        if (lastDone && !askNow && Real(song.length - song.time, song) < kGoodbyeLeast) {
          if (StaysToTheEnd(a)) {
            for (int s : sabers)
              if (Has(s) && (carriedHand[s] = SaberControl::HeldInHand(s)) >= 0) SongEndHandBack::Carry(carriedHand[s], Drv::RightArm(s));
            keepsToMenu = true;
            return Stay(a, "kept until the menu");
          }
          ReleaseMine();
          a.Say(Rng::Chance(0.5f) ? "here~" : "that was fun!");
          return Leave(a, "returned");
        }
        Drv::GiveBack(sabers[given]);
        Enter(Phase::GiveBack, "returning it");
        return Status::Running;
      }
      case Phase::Goodbye: {
        if (TakenBack(a)) return Leave(a, "taken back");
        if (!StillHolding()) return Lost(a);
        float left = Real(song.length - song.time, song);
        if (a.Moving()) {
          float speed = 0;
          V3 way = walker ? walker->StepLeft(speed) : v3(0, 0, 0);
          if (len(way) > 0) Drv::Walking(way, speed);
        } else if (facedAt < 0) {
          facedAt = t;
          a.Face(farewell == 0 ? Expression::Joy : farewell == 1 ? Expression::Relaxed : farewell == 2 ? Expression::Wink : Expression::Shy, 0.9f, 3);
          if (farewell != 2) a.HeadTilt(farewell == 3 ? 8 : 4, side * Rng::Range(5, 10), 1.2f);
          a.FaceMicro(MicroKind::BrowFlash);
          wait = std::clamp(left - kGiveTakes - 0.3f, 0.15f, wait);
        }
        bool hurry = left < kGiveTakes + 0.3f;
        if (!hurry && (facedAt < 0 || t - facedAt < wait || Real(Song::TimeToNextObject(song.time), song) < kGiveTakes)) return Status::Running;
        float hold = std::clamp(left - kGiveTakes, 0.05f, Rng::Range(0.2f, 0.5f));
        handBack = friendly && left > kHandBackLeast && len(flat(sub(a.PlayerHead(), walker->Position()))) < kHandBackReach;
        for (int s : sabers) {
          if (handBack) Drv::HandBack(s, std::clamp(left - 1.0f, 1.0f, 10.0f));
          else Drv::GiveBack(s, hold);
        }
        if (handBack) a.Say(Rng::Chance(0.5f) ? "here~" : "your turn!");
        Enter(Phase::GiveBack, "returning it");
        return Status::Running;
      }
      case Phase::GiveBack: {
        int s = sabers[given];
        if (goodbye) {
          bool away = true;
          for (int x : sabers) {
            auto o = SaberControl::State(x);
            away = away && (o == SaberControl::Owner::Player || o == SaberControl::Owner::None);
          }
          if (!handBack && TakenBack(a)) return Leave(a, "taken back");
          if (!away && t < (handBack ? 12.0f : 4.0f)) return Status::Running;
          a.Say(Rng::Chance(0.5f) ? "that was fun!" : "here~ thank you!");
          return Leave(a, "returned");
        }
        if (Drv::Thrown(s)) {
          a.Say(Rng::Chance(0.5f) ? "catch!" : "here~");
          given++;
          if (given >= (int)sabers.size()) return Leave(a, "returned");
          wait = Rng::Range(0.8f, 1.4f);
          waitedForCalm = 0;
          Enter(Phase::BetweenThrows, "second saber");
          return Status::Running;
        }
        if (!Has(s) && Drv::State(s) != Drv::Phase::Raising) {
          given++;
          if (given >= (int)sabers.size()) return Leave(a, "lost");
          Drv::GiveBack(sabers[given]);
        }
        return Status::Running;
      }
      case Phase::BetweenThrows: {
        TakenBack(a);
        if (!Drv::Holding(sabers[given])) {
          if (++given >= (int)sabers.size()) return Leave(a, "lost");
          return Status::Running;
        }
    bool askNow = false;
        if (!askNow && t < wait) return Status::Running;
        if (!askNow && Real(Song::TimeToNextNote(song.time), song) < kCalmToGiveBackLate) {
          ReleaseMine();
          return Leave(a, "returned the second one");
        }
        a.LookAtPlayer(3);
        Drv::GiveBack(sabers[given]);
        Enter(Phase::GiveBack, "returning the second one");
        return Status::Running;
      }
      case Phase::Leave:
        Stray(song);
        if (a.Moving()) return Status::Running;
        if (walker) walker->KeepOutRadius(kSongKeepOut);
        return Status::Done;
      case Phase::Stay:
        Stray(song);
        if (mine) {
          TakenBack(a);
          for (int s : sabers)
            if (!Has(s) && carriedHand[s] >= 0) SongEndHandBack::Drop(carriedHand[s]), carriedHand[s] = -1;
          return Status::Running;
        }
        if (HighFive::WantedInMap(a)) return Status::Done;
        if (a.Moving()) return Status::Running;
        if ((wait -= dt) <= 0) {
          float r = Rng::Range(0.0f, 1.0f);
          if (r < 0.45f) a.LookAtPlayer(Rng::Range(1.5f, 3.0f)), a.Face(Expression::Joy, Rng::Range(0.7f, 1.0f), 2);
          else if (r < 0.65f) a.LookAt(add(a.Position(), v3(Rng::Jitter(1.5f), 1.3f, 6)), 1.5f);
          else a.HeadTilt(Rng::Range(-6.0f, 6.0f), Rng::Range(8.0f, 16.0f) * (Rng::Chance(0.5f) ? 1 : -1), 1.2f);
          wait = Rng::Range(1.4f, 2.8f);
        }
        return Status::Running;
    }
    return Status::Done;
  }

  void Stray(Song::Now const& song) {
    if (Real(Song::TimeToNextNote(song.time), song) >= 1.0f) return;
    for (int s : sabers) {
      auto st = SaberControl::State(s);
      if (st == SaberControl::Owner::Flying || st == SaberControl::Owner::OnFloor) SaberControl::Release(s);
    }
  }

  void End(Actor& a) override {
    pauseTook = false;
    auto pending = Drv::PeekOffer();
    if (mine) for (int s : sabers)
      if (!(pending.kind == Drv::OfferKind::Held && pending.saber == s)) Drv::Release(s);
    if (walker && a.Now().context == GameContext::Song) {
      walker->KeepOutRadius(kSongKeepOut);
    }
    a.Face(Expression::Neutral);
    cooldown = friendly ? 20 : 5;
  }

  bool Interruptible() const override { return false; }
  float Cooldown() const override { return Drv::OfferPending() ? 0 : cooldown; }

 private:
  enum class Phase { Approach, EyeContact, Reach, ToSpot, Play, GiveBack, BetweenThrows, Leave, Goodbye, Stay };

  bool GoodbyeTime(Song::Now const& song) const {
    float left = Real(song.length - song.time, song);
    if (left > 60 || left < kGoodbyeLeast) return false;
    static std::vector<Song::NoteInfo> rest;
    Song::NotesBetween(song.time, song.length + 5, -1, rest);
    for (auto const& n : rest)
      for (int s : sabers)
        if (n.color == s) return false;
    if (!rest.empty() && Real(rest.back().time - song.time, song) > kGoodbyeYours) return false;
    static std::vector<Song::NoteInfo> bombs;
    float after = song.time;
    for (auto const& n : rest) {
      if (after + Song::TimeToNextObject(after) < n.time - 0.01f) return false;
      after = n.time + 0.01f;
    }
    Song::BombsBetween(song.time, after, bombs);
    if (!bombs.empty()) return false;
    return Real(Song::TimeToNextObject(after), song) > 4;
  }

  Status InPlace(Actor& a, Song::Now const& song) {
    a.Loop("Idle_Loop", 0.3f);
    playFor = Rng::Range(8, 30) * (0.5f + 0.5f * a.Feel().energy) * (1.2f - 0.5f * a.Feel().boredom);
    if (sabers.size() > 1) playFor *= 0.6f;
    playFor = std::min(std::max(6.0f, playFor), Real(song.length - song.time, song) - 25);
    glance = 0;
    waitedForCalm = 0;
    judgeAt = 0;
    doingBadly = false;
    for (int s : sabers) ScoreGuard::SetSettling(s, false);
    Enter(Phase::Play, "playing notes");
    return Status::Running;
  }

  bool StartInHand(Actor& a, Song::Now const& song) {
    if (!offeredHand || HandOver::InHerHand() != offerHand || sabers.size() != 1) return false;
    if (song.time - HandOver::InHerHandAt() > HandOver::kInHandFor) return HandOver::SetInHerHand(-1), false;
    HandOver::SetInHerHand(-1);
    int s = sabers[0];
    V3 spot = v3(side * kPlayX, 0, kPlayZ);
    float off = len(flat(sub(a.Position(), spot)));
    if (SaberControl::State(s) != SaberControl::Owner::Player || !SaberControl::Take(s, true)) {
      char const* no = SaberControl::WhyNotTake(s, true);
      return false;
    }
    Drv::AdoptInHand(s, ownRight[s]);
    mine = true;
    Drv::TakeOffer();
    SongShow::Happened(a, SongShow::Show::None, "saber given");
    a.Feel().On(Feel::StoleSaber, {});
    a.Face(Expression::Joy, 1, 2);
    if (Rng::Chance(0.5f)) a.Say(Rng::Chance(0.5f) ? "let's play!" : "together~");
    approachSpot = spot;
    if (off > 0.4f) {
      ScoreGuard::SetSettling(s, true);
      GoToPlaySpot();
    } else {
      InPlace(a, song);
    }
    return true;
  }

  Status Goodbye(Actor& a, Song::Now const& song) {
    float left = Real(song.length - song.time, song);
    V3 you = flat(a.PlayerHead()), here = flat(walker->Position());
    V3 spot = v3(you.x + side * 0.87f, 0, you.z + 0.44f);
    V3 way = sub(spot, here);
    float far = left < 2.6f ? 0.35f : 0.8f;
    if (float l = len(way); l > far) way = mul(way, far / l);
    spot = add(here, way);
    walker->StepToSpot(spot, FaceTowards(spot, you), std::min(kPlayX, RadiusNow()), kStepSpeed);
    for (int s : sabers) Drv::Present(s);
    auto const& m = a.Feel();
    static int last = -1;
    float w[4] = {1, 0.7f, 0.2f + m.mischief, 0.2f + m.affection}, sum = 0;
    if (last >= 0) w[last] = 0;
    for (float x : w) sum += x;
    farewell = 0;
    for (float r = Rng::Range(0.0f, sum); farewell < 3 && (r -= w[farewell]) > 0;) farewell++;
    if (farewell == last) farewell = (last + 1) % 4;
    last = farewell;
    wait = Rng::Range(0.4f, 1.1f);
    facedAt = -1;
    goodbye = true;
    a.LookAtPlayer(5);
    Enter(Phase::Goodbye, "facing player");
    return Status::Running;
  }

  void Enter(Phase p, char const* what) {
    phase = p;
    t = 0;
    step = what;
    std::string arms;
    for (int s : sabers)
      arms += fmt::format(" {}:{}", s == 0 ? "A" : "B", Drv::ToString(Drv::State(s)));
  }

  static bool Has(int s) { return Drv::Holding(s) || Drv::State(s) == Drv::Phase::Adopting; }
  bool StillHolding() const {
    for (int s : sabers)
      if (Has(s)) return true;
    return false;
  }

  bool TakenBack(Actor& a) {
    bool any = false;
    for (int s : sabers)
      if (GrippedBack(s)) {
        Drv::Release(s);
        any = true;
      }
    if (!any) return false;
    HandOver::YouPlayIt();
    a.Say("oh, here!");
    a.LookAtPlayer(2);
    return !StillHolding();
  }
  bool GrippedBack(int s) {
    using GlobalNamespace::OVRInput;
    int hand = SaberControl::HeldInHand(s);
    if (hand < 0) return false;
    bool grip = PlayerInput::Grip(hand);
    bool pressed = grip && !gripWas[s];
    gripWas[s] = grip;
    V3 mineAt, yours;
    return pressed && !FreeHand::ForHead(hand) && Drv::Holding(s) && SaberControl::SaberPose(s, &mineAt, nullptr) &&
           SaberControl::PlayerHandPose(s, &yours, nullptr) && len(sub(mineAt, yours)) < kTakeBackDistance;
  }

  void Judge(Song::Now const& song) {
    if (t < judgeAt) return;
    int good = 0, lost = 0;
    for (int s : sabers) {
      auto c = Song::CompanionStats(s);
      good += c.good, lost += c.bad + c.missed;
    }
    if (judgeAt > 0 && lost - judgedLost > good - judgedGood && lost - judgedLost + good - judgedGood >= 8) {
      if (!doingBadly) ((void)0);
      doingBadly = true;
    }
    judgedGood = good, judgedLost = lost;
    judgeAt = t + 12;
  }

  Status Lost(Actor& a) { return Leave(a, "not held"); }

  void ReleaseMine() {
    if (mine) for (int s : sabers) Drv::Release(s);
    mine = false;
  }

  void Sorry(Actor& a, Song::Now const& song, float dt, bool onlyCombo = false) {
    int lost = 0;
    for (int s : sabers) lost += Song::CompanionStats(s).bad + Song::CompanionStats(s).missed;
    int combo = comboBefore;
    comboBefore = song.combo;
    sorryRest -= dt, winceRest -= dt, sorryAge += dt;
    bool broke = combo >= kComboWorthASorry;
    if (lostSoFar >= 0 && lost > lostSoFar && (broke || !onlyCombo)) {
      if (winceRest <= 0) a.FaceMicro(MicroKind::Squint, 0.8f), winceRest = 4;
      if (broke ? sorryRest < kSorryEvery - 10 : sorryFor == Nothing && sorryRest <= 0 && Rng::Chance(0.35f))
        sorryFor = broke ? Combo : std::max(sorryFor, Miss), sorryAge = 0;
    }
    lostSoFar = lost;
    if (sorryFor == Nothing) return;
    V3 note{0, 0, 0};
    float in = 9;
    if (!Drv::NextNote(note, in)) in = 9;
    bool quick = sorryFor == Combo && sorryAge > 4;
    if (in < (quick ? 0.6f : 1.0f) || Song::Density(song.time, song.time + 1.5f) > (quick ? 4.5f : 3.0f)) {
      if (sorryAge > (sorryFor == Combo ? 20 : 4)) sorryFor = Nothing;
      return;
    }
    bool big = sorryFor == Combo;
    sorryFor = Nothing, sorryRest = kSorryEvery;
    Voice::Play(Voice::Sound::Sorry);
    a.Face(big || Rng::Chance(0.4f) ? Expression::Sad : Expression::Shy, 0.8f, big ? 2.0f : 1.5f);
    if (in >= 1) a.HeadTilt(big ? 12 : 8, 0, 0.8f);
    if (in > 1.5f) a.LookAtPlayer(0.8f);
    a.Say(big ? "sorry!! your combo..." : "s-sorry!");
    glance = 1.2f;
  }

  void WatchNotes(Actor& a, float dt) {
    glance -= dt;
    V3 note{0, 0, 0};
    float in = 9;
    if (!Drv::NextNote(note, in)) in = 9;
    if (glance <= 0) {
      float dance = std::max(0.0f, Drv::Dancing());
      bool grinning = in > 1.5f && Rng::Chance(0.5f + 0.3f * dance);
      if (grinning) {
        glance = Rng::Range(0.6f, 0.8f), a.LookAtPlayer(glance);
        if (dance > 0.2f) a.Face(Expression::Joy, 0.5f + 0.5f * dance, glance + 0.6f);
      }
      else if (in < 1.5f) glance = Rng::Range(0.35f, 0.7f), a.LookAt(add(note, v3(0, 0, 2.5f)), 1.2f);
      else glance = Rng::Range(0.5f, 0.9f), a.LookAt(v3(side * 0.3f + Rng::Jitter(0.3f), 1.1f, 5), glance + 0.5f);
    }
  }

  void GoToPlaySpot() {
    V3 spot = v3(side * kPlayX, 0, kPlayZ);
    auto song = Song::Current();
    static std::vector<Song::NoteInfo> soon;
    float there = len(sub(spot, flat(walker->Position()))) / kStepSpeed + 0.3f;
    Song::NotesBetween(song.time, song.time + there * std::max(0.5f, song.songSpeed), sabers.size() > 1 ? -1 : sabers[0], soon);
    walker->StepToSpot(spot, FaceTowards(spot, v3(side * 0.35f, 0, 3)), std::min(kPlayX, RadiusNow()), soon.empty() ? kStepSpeed : kHurrySpeed);
    glance = 0, sidestep = false;
    lostSoFar = -1, sorryFor = Nothing;
    gripWas[0] = gripWas[1] = true;
    Enter(Phase::ToSpot, "stepping to the play spot");
  }

  static int SaberInHand(int playerHand) {
    for (int s = 0; s < 2; s++)
      if (SaberControl::HeldInHand(s) == playerHand) return s;
    return -1;
  }

  float OfferUtility(Actor const& a, Song::Now const& song) const {
    auto o = Drv::PeekOffer();
    if (!OfferSettingsAllow() || !MapAllows(song) || song.time < 2) return 0;
    if (o.kind == Drv::OfferKind::Held) {
      if (Drv::Holding(o.saber) || Drv::State(o.saber) == Drv::Phase::Adopting) return 3;
      Drv::TakeOffer();
      return 0;
    }
    return 0;
  }

  void BeginHeldOffer(Actor& a, int s, Song::Now const& song) {
    Drv::TakeOffer();
    if (!Drv::Holding(s) && Drv::State(s) != Drv::Phase::Adopting) {
      Leave(a, "offered saber not held");
      return;
    }
    sabers = {s};
    mine = true;
    SongShow::Happened(a, SongShow::Show::None, "saber given");
    int owner = SaberControl::HeldInHand(s);
    side = owner == 0 ? -1.0f : owner == 1 ? 1.0f : HandSide(s);
    auto& m = a.Feel();
    Drv::SetStyle(ExpertSkill(a), 0.85f + 0.3f * m.arousal);
    Drv::SetTrickMood(m.mischief, m.energy);
    a.Face(Expression::Joy, 1, 2);
    a.Say(Rng::Chance(0.5f) ? "thanks~" : "let's play!");
    a.Feel().On(Feel::StoleSaber, {});
    if (!OfferSettingsAllow() || !MapAllows(song) || song.length - song.time < 10) {
      Drv::GiveBack(s);
      Enter(Phase::GiveBack, "no time to play: returning it");
      return;
    }
    bool wantRight = owner == 1 || (owner < 0 && s == 1);
    if (Drv::RightArm(s) != wantRight && !Drv::SwitchHand(s))
      ((void)0);
    GoToPlaySpot();
  }

  static float ExpertSkill(Actor& a) {
    auto& m = a.Feel();
    float s = 0.97f - 0.05f * m.mischief * m.arousal - 0.05f * Tiredness(m.energy) + Rng::Jitter(0.01f);
    return std::clamp(s, 0.9f, 0.99f);
  }

  float RadiusNow() const {
    if (!walker) return kSongKeepOut;
    V3 here = walker->Position();
    return std::max(0.4f, std::sqrt(here.x * here.x + here.z * here.z));
  }

  static bool OwnHandIsRight(int saber) {
    int h = SaberControl::HeldInHand(saber);
    return h == 1 || (h < 0 && saber == 1);
  }
  static float HandSide(int saber) {
    V3 hand;
    if (SaberControl::PlayerHandPose(saber, &hand, nullptr) && std::abs(hand.x) > 0.03f) return hand.x < 0 ? -1.0f : 1.0f;
    return saber == 0 ? -1.0f : 1.0f;
  }

  Status Leave(Actor& a, char const* why) {
    ReleaseMine();
    phase = Phase::Leave;
    t = 0;
    step = std::string("going back to watch: ") + why;
    if (!walker) return Status::Done;
    if (HighFive::WantedInMap(a)) return Status::Done;
    if (StaysToTheEnd(a)) return Stay(a, why);
    V3 here = walker->Position();
    float side2 = here.x >= 0 ? 1.0f : -1.0f;
    Spot p = SpectatorSpot::Pick(side2);
    walker->WalkToSpot(p.pos, p.yaw, std::min(kSongKeepOut, RadiusNow()));
    return Status::Running;
  }

  bool StaysToTheEnd(Actor& a) const {
    auto song = Song::Current();
    if (a.Now().context != GameContext::Song || !song.active || song.paused || a.Now().stayPut) return false;
    if (Real(song.length - song.time, song) >= SongEndSpot::kStayLeft) return false;
    return len(flat(sub(walker->Position(), a.PlayerHead()))) < SongEndSpot::kStayNear;
  }
  Status Stay(Actor& a, char const* why) {
    V3 here = flat(walker->Position()), you = flat(a.PlayerHead()), to = here;
    auto song = Song::Current();
    if (V3 out = SongEndSpot::Nearest(here, you, 3); Real(song.length - song.time, song) > 1.5f && len(sub(out, here)) > 0.1f &&
        !SongEndSpot::Clear(here, you))
      to = out;
    if (!mine) walker->WalkToSpot(to, FaceTowards(to, you), std::min(kPlayX, RadiusNow()));
    else to = here;
    a.LookAtPlayer(2.5f);
    a.Face(Expression::Joy, 1, 3);
    wait = 2.5f;
    phase = Phase::Stay;
    t = 0;
    step = std::string("staying beside player to the end: ") + why;
    return Status::Running;
  }

  Status Bail(Actor& a, char const* why) {
    a.Face(Expression::Relaxed, 0.5f, 1.5f);
    a.Say("...next time");
    return Leave(a, why);
  }

  void NewMapCheck(World const& w) const {
    if (w.songEndCount != mapId) {
      mapId = w.songEndCount;
      stealsThisMap = 0;
      missesAt = 0;
      streakMisses = 0;
      streakStart = 0;
      gapAt = -1;
      sorryRest = 0;
    }
  }

  void TrackStruggle(Song::Now const& s) const {
    if (s.misses < missesAt || s.time - streakStart > 15) {
      streakStart = s.time;
      streakMisses = 0;
      missesAt = s.misses;
    }
    streakMisses = s.misses - missesAt;
  }
  bool Struggling(Song::Now const& s) const { return s.energy < 0.4f || streakMisses >= 4; }

  Drv::Walker* walker = nullptr;
  Phase phase = Phase::Approach;
  std::vector<int> sabers;
  bool ownRight[2] = {false, true};
  bool mine = false;
  int given = 0;
  enum { Nothing, Miss, Combo } sorryFor = Nothing;
  int lostSoFar = -1, comboBefore = 0;
  float sorryAge = 0, winceRest = 0;
  mutable float sorryRest = 0;
  bool sidestep = false;
  float side = 1, t = 0, wait = 0, playFor = 10, glance = 0, waitedForCalm = 0;
  static constexpr bool debug = false;
  bool goodbye = false;
  bool keepsToMenu = false;
  int carriedHand[2] = {-1, -1};
  bool handBack = false;
  int farewell = 0;
  float facedAt = -1;
  bool sneaks = false;
  bool beside = false;
  bool offeredHand = false;
  bool pauseTook = false;
  bool gripWas[2] = {true, true};
  bool doingBadly = false;
  float judgeAt = 0;
  int judgedGood = 0, judgedLost = 0;
  int offerHand = -1;
  float lookedAt = 0, takeBy = 0;
  bool friendly = false;
  V3 approachSpot{0, 0, 0};
  float cooldown = 30;
  mutable float gapAt = -1;
  mutable int mapId = -1, stealsThisMap = 0, missesAt = 0, streakMisses = 0;
  mutable float streakStart = 0;
};
PALSABER_INTENTION(StealSaber);
}
}
