#include <string>

#include "Brain/Intention.hpp"
#include "Brain/HumShare.hpp"
#include "Brain/Remind.hpp"
#include "Core/Journal.hpp"
#include "Core/Seal.hpp"
#include "Npc/MenuLaser.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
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
      if (news) Journal::NewDiaryTold();
      a.Line(news ? "diary.new" : "diary.offer");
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
