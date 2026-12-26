#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <string>

#include "Brain/HumShare.hpp"
#include "Brain/Intention.hpp"
#include "Brain/Remind.hpp"
#include "Core/Holidays.hpp"
#include "Core/LevelPicker.hpp"
#include "Npc/Confetti.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/Voice.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using Holidays::Kind;
using Holidays::Tone;

double WallNow() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }
double ToMidnight() {
  double now = WallNow();
  std::time_t s = (std::time_t)now;
  std::tm l{};
  localtime_r(&s, &l);
  return 86400.0 - (l.tm_hour * 3600 + l.tm_min * 60 + l.tm_sec) - (now - (double)s);
}

class HolidayIntention : public Intention {
 public:
  char const* Id() const override { return "holiday"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving || a.Lying() || a.HoldingHands() || MenuLaser::ModalOpen()) return 0;
    if (Confetti::Waiting(15) != Confetti::Moment::None) return 0;
    double clock = HumShare::Clock();
    if (startedAt < -1e8) startedAt = clock;
    if (clock - checkedAt > 1) checkedAt = clock, due = Holidays::Due();
    if (!due) return 0;
    if (due->kind == Kind::Countdown) {
      if (MenuLaser::PointersTaken() || LevelPicker::Busy() || w.musicPlaying) return 0;
      return 8;
    }
    double since = Remind::SinceGreeted();
    if (since > 4 && since < 120) return 3.2f;
    bool helloDone = Remind::GreetedAt() > -1e8 || clock - startedAt > 90;
    return helloDone && w.sinceLookedAt < 3 ? 1.6f : 0;
  }
  void Begin(Actor& a) override {
    t = 0, said = false, popped = false, counted = -1, midnight = 0, midnightWall = 0;
    h = Holidays::Due();
    if (!h) return;
    stands = a.Now().posture == Posture::Standing;
    a.LookAtPlayer(h->kind == Kind::Countdown ? 40 : 4);
    step = h->id;
    if (h->kind == Kind::Countdown) {
      midnight = ToMidnight();
      if (midnight > 40 || midnight < 0.5) midnight = 0;
      midnightWall = WallNow() + midnight;
      a.Face(Expression::Surprised, 0.7f, 0.8f);
      if (midnight > 5) a.Say(h->line);
      return;
    }
    a.Face(h->tone == Tone::Shy ? Expression::Shy : Expression::Joy, 0.6f, 0.8f);
  }
  Status Tick(Actor& a, float dt) override {
    if (!h || a.Now().context != GameContext::Menu) return Status::Done;
    t += dt;
    if (h->kind == Kind::Countdown) return Countdown(a);
    if (t > 0.5f && !said) {
      said = true;
      Holidays::Said(*h);
      a.SayVoiced(h->line, h->line);
      switch (h->tone) {
        case Tone::Shy:
          a.Face(Expression::Shy, 0.8f, 2.8f);
          a.FacePart(FaceChannel::Mouth, Expression::Joy, 0.7f, 2.6f);
          break;
        case Tone::Tease:
          a.Face(Rng::Chance(0.5f) ? Expression::Smug : Expression::Joy, 0.8f, 2.8f);
          if (Rng::Chance(0.5f)) a.FacePart(FaceChannel::Eyes, Expression::Wink, 0.9f, 0.5f);
          break;
        default:
          a.Face(Expression::Joy, h->tone == Tone::Party ? 1.0f : 0.95f, 3);
          if (stands && a.HasAnim("Cheer_Fist") && Rng::Chance(h->tone == Tone::Party ? 0.7f : 0.35f)) a.Once("Cheer_Fist", 0.2f);
      }
    }
    if (said) {
      float k = std::clamp(std::min((t - 0.5f) / 0.4f, (3.3f - t) / 0.5f), 0.0f, 1.0f);
      if (h->tone == Tone::Shy)
        a.HeadTilt(10 * k, 6 * k, 0.25f);
      else
        a.HeadTilt(-2 * k, 9 * k * std::sin((t - 0.5f) * 4.2f), 0.2f);
    }
    return t < 3.5f ? Status::Running : Status::Done;
  }
  void End(Actor& a) override { a.HeadTilt(0, 0, 0); }
  float Cooldown() const override { return 30; }
  bool Interruptible() const override { return said && (!h || h->kind != Kind::Countdown); }
  LeaveIt ForYou(Actor const&) const override {
    return h && h->kind == Kind::Countdown ? LeaveIt::Busy : said ? LeaveIt::Now : LeaveIt::Soon;
  }

 private:
  Status Countdown(Actor& a) {
    if (midnight <= 0) return Status::Done;
    double left = midnightWall - WallNow();
    auto const& w = a.Now();
    if (counted == -1 && left > 2.4 &&
        (MenuLaser::ModalOpen() || MenuLaser::PointersTaken() || LevelPicker::Busy() || w.musicPlaying || a.HoldingHands())) {
      return Status::Done;
    }
    int n = left > 2.4 ? -1 : left > 1.6 ? 3 : left > 0.8 ? 2 : left > 0 ? 1 : 0;
    if (n != counted) {
      counted = n;
      if (n == 3) a.Say("3..."), Voice::Play(Voice::Sound::Countdown), a.Face(Expression::Joy, 0.8f, 3);
      if (n == 2) a.Say("2...");
      if (n == 1) a.Say("1...");
      if (n == 0) {
        said = true;
        Holidays::Said(*h);
        a.SayVoiced("happy new year!!", "happy new year!!");
        a.Face(Expression::Joy, 1.0f, 4);
        if (stands && a.HasAnim("Cheer_Fist")) a.Once("Cheer_Fist", 0.2f);
      }
    }
    if (popped == false && said && left <= -1.2) popped = true, Confetti::Happened(Confetti::Moment::Milestone);
    return left > -2.0 ? Status::Running : Status::Done;
  }
  mutable double checkedAt = -1e9, startedAt = -1e9;
  mutable std::optional<Holidays::Holiday> due;
  std::optional<Holidays::Holiday> h;
  double midnight = 0, midnightWall = 0;
  float t = 0;
  int counted = -1;
  bool said = false, popped = false, stands = true;
};
PALSABER_INTENTION(HolidayIntention);
}
}
