#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "Core/PrivateLog.hpp"
#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Brain/Remind.hpp"
#include "Core/LevelPicker.hpp"
#include "Core/Memories.hpp"
#include "Npc/MenuLaser.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
constexpr int kPerSession = 3;
constexpr double kApart = 900;

class RemindIntention : public Intention {
 public:
  char const* Id() const override { return "remind"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving || w.musicPlaying || a.Lying() || a.HoldingHands()) return 0;
    auto const& done = Remind::Remarks();
    if (done.count >= kPerSession || HumShare::Clock() - done.at < kApart) return 0;
    if (MenuLaser::ModalOpen() || MenuLaser::PointersTaken() || LevelPicker::Busy() || w.sinceLookedAt > 8) return 0;
    auto const& m = a.Feel();
    if (m.valence < 0.35f || Tiredness(m.energy) > 0.75f) return 0;
    double clock = HumShare::Clock();
    if (clock - checkedAt > 20) {
      checkedAt = clock;
      have = !Memories::RemarksNow().empty();
    }
    if (!have) return 0;
    double since = Remind::SinceGreeted();
    if (since > 6 && since < 90) {
      if (rolledFor != Remind::GreetedAt()) {
        rolledFor = Remind::GreetedAt();
        afterHello = Rng::Chance(std::clamp(0.35f + 0.4f * (m.affection - 0.5f), 0.15f, 0.6f));
      }
      if (afterHello) return 0.6f;
    }
    if (w.sinceLookedAt > 4) return 0;
    float shy = CurrentPersonality().shyness;
    return std::max(0.0f, 0.012f + 0.03f * m.affection + 0.02f * m.mischief + 0.02f * m.valence - 0.02f * shy);
  }
  void Begin(Actor& a) override {
    t = 0, said = false, afterHello = false, pick = {};
    auto all = Memories::RemarksNow();
    if (all.empty()) {
      step = "nothing to say";
      return;
    }
    auto const& m = a.Feel();
    double now = (double)std::time(nullptr);
    std::vector<float> wts;
    float sum = 0;
    for (auto const& r : all) {
      float tone = r.tone == Memories::Tone::Warm ? 0.5f + m.affection : r.tone == Memories::Tone::Tease ? 0.3f + m.mischief : 0.5f + m.valence;
      float fresh = 1.0f / (1.0f + (float)std::max(0.0, now - r.t) / 86400.0f);
      wts.push_back(tone * fresh), sum += tone * fresh;
    }
    float x = Rng::Range(0.0f, sum);
    size_t i = 0;
    for (; i + 1 < all.size() && x > wts[i]; i++) x -= wts[i];
    pick = all[i];
    a.LookAtPlayer(3.5f);
    step = "remembering";
  }
  Status Tick(Actor& a, float dt) override {
    if (pick.line.empty() || a.Now().context != GameContext::Menu) return Status::Done;
    t += dt;
    if (t > 0.45f && !said) {
      said = true;
      auto& done = Remind::Remarks();
      done.count++, done.at = HumShare::Clock();
      Memories::Said(pick);
      a.SayVoiced(pick.line, pick.voice);
      step = "remembers";
      switch (pick.tone) {
        case Memories::Tone::Tease: a.Face(Rng::Chance(0.5f) ? Expression::Smug : Expression::Joy, 0.7f, 2.6f); break;
        case Memories::Tone::Proud: a.Face(Expression::Joy, 0.9f, 2.6f); break;
        default: a.Face(Rng::Chance(0.5f) ? Expression::Relaxed : Expression::Joy, 0.6f, 2.8f);
      }
      if (pick.tone == Memories::Tone::Tease && Rng::Chance(0.35f)) a.FacePart(FaceChannel::Eyes, Expression::Wink, 0.9f, 0.5f);
    }
    float k = std::clamp(std::min((t - 0.3f) / 0.4f, (3.4f - t) / 0.5f), 0.0f, 1.0f);
    a.HeadTilt(pick.tone == Memories::Tone::Tease ? 3 * k : -2 * k, (pick.tone == Memories::Tone::Warm ? 7 : 10) * k, 0.2f);
    return t < 3.6f ? Status::Running : Status::Done;
  }
  void End(Actor& a) override { a.HeadTilt(0, 0, 0); }
  float Cooldown() const override { return 900; }

 private:
  mutable double checkedAt = -1e9, rolledFor = -2e9;
  mutable bool have = false, afterHello = false;
  float t = 0;
  bool said = false;
  Memories::Remark pick;
};
PALSABER_INTENTION(RemindIntention);
}
}
