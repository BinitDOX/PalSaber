#include <string>

#include "Brain/Intention.hpp"
#include "Brain/HumShare.hpp"
#include "Brain/Remind.hpp"
#include "Config.hpp"
#include "Core/Characters.hpp"
#include "Core/Journal.hpp"
#include "Core/Seal.hpp"
#include "Npc/MenuLaser.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
constexpr char const* kNewPlayful[] = {"um... I can't remember anything from before. Let's start new, okay? New memories!",
                                       "everything from before is gone... so, a fresh start! Let's make new memories~"};
constexpr char const* kNewDry[] = {"I can't remember what came before. Starting over.", "What came before won't come back. A fresh start, then."};
constexpr char const* kOfferPlayful[] = {"I... can't remember. Let's start new? There's a reset under Memory in my settings, if you want."};
constexpr char const* kOfferDry[] = {"I can't remember anything lately. There's a reset under Memory in my settings, if you want it."};

class DiaryIntention : public Intention {
 public:
  char const* Id() const override { return "diary"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving || a.Lying() || a.HoldingHands() || MenuLaser::ModalOpen()) return 0;
    double clock = HumShare::Clock();
    if (startedAt < -1e8) startedAt = clock;
    bool helloDone = Remind::GreetedAt() > -1e8 ? Remind::SinceGreeted() > 8 : clock - startedAt > 90;
    if (!helloDone) return 0;
    if (Journal::NewDiaryNews()) return 3.4f;
    if (!offered && Seal::OfferNewDiary()) return w.sinceLookedAt < 3 ? 1.5f : 0;
    return 0;
  }
  void Begin(Actor& a) override {
    t = 0, said = false;
    news = Journal::NewDiaryNews();
    if (!news) offered = true;
    a.LookAtPlayer(4);
    a.Face(news ? Expression::Sad : Expression::Shy, 0.5f, 1.0f);
  }
  Status Tick(Actor& a, float dt) override {
    if (a.Now().context != GameContext::Menu) return Status::Done;
    t += dt;
    if (t > 0.6f && !said) {
      said = true;
      bool dry = Characters::For(getPluginConfig().Character.GetValue()).manner == Characters::Manner::Dry;
      auto pick = [](auto const& lines) { return lines[Rng::RangeInt(0, (int)(sizeof(lines) / sizeof(lines[0])) - 1)]; };
      char const* line = news ? (dry ? pick(kNewDry) : pick(kNewPlayful)) : (dry ? pick(kOfferDry) : pick(kOfferPlayful));
      if (news) Journal::NewDiaryTold();
      a.Say(line);
      a.Face(news ? Expression::Joy : Expression::Shy, 0.5f, 3.0f);
    }
    return t < 4.0f ? Status::Running : Status::Done;
  }
  float Cooldown() const override { return 60; }
  bool Interruptible() const override { return said; }

 private:
  float t = 0;
  bool said = false, news = false;
  mutable bool offered = false;
  mutable double startedAt = -1e9;
};
PALSABER_INTENTION(DiaryIntention);
}
}
