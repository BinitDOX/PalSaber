#include <algorithm>
#include <cmath>

#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Config.hpp"
#include "Core/Characters.hpp"
#include "Core/Journal.hpp"
#include "Npc/ChristmasTree.hpp"
#include "Npc/TreePlay.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;

bool Dry() { return Characters::For(getPluginConfig().Character.GetValue()).manner == Characters::Manner::Dry; }
constexpr char const* kPretty[2][4] = {{"hehe, so pretty~", "hm~ hmm~ so sparkly", "ooh, i love our tree~", "hehe, there! perfect~"},
                                       {"hm. looks good.", "hm. not bad at all.", "hm... better.", "heh. it's kind of nice."}};
constexpr char const* kYou[2][4] = {{"hehe, it jingles~", "ooh, pretty~!", "hehe, again, again!", "hm? hehe~"},
                                    {"hm. nice sound.", "hm? having fun?", "heh.", "hm. careful with it."}};
float YawTo(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }
void Pleased(Actor& a, float seconds) {
  if (Dry()) a.Face(Rng::Chance(0.5f) ? Expression::Smug : Expression::Joy, Rng::Range(0.4f, 0.55f), seconds);
  else a.Face(Expression::Joy, Rng::Range(0.75f, 0.95f), seconds);
}

class TreeVisit : public Intention {
 public:
  char const* Id() const override { return "tree"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    V3 foot;
    if (on) return 1.4f;
    if (w.context != GameContext::Menu || w.posture != Posture::Standing || w.busyMoving || a.HoldingHands() || !ChristmasTree::Where(foot)) return 0;
    auto& m = a.Feel();
    return std::max(0.0f, 0.10f + 0.20f * m.boredom + 0.10f * m.valence + 0.06f * m.affection - 0.15f * Tiredness(m.energy));
  }
  void Begin(Actor& a) override {
    on = true, phase = Phase::Walk, t = 0, bauble = -1, done = fixes = false, tries = 0, reactAt = -1;
    if (!ChristmasTree::Where(foot)) return;
    stand = TreePlay::StandAt(foot);
    a.WalkTo(stand, YawTo(stand, flat(foot)));
    bauble = ChristmasTree::NearestBauble(TreePlay::FixNear(foot, stand));
    fixes = Rng::Chance(0.75f);
    if (fixes) ChristmasTree::HangCrooked(bauble);
    step = "going to the tree";
  }
  Status Tick(Actor& a, float dt) override {
    t += dt;
    if (a.Now().context != GameContext::Menu || !ChristmasTree::Where(foot)) return Status::Done;
    V3 at;
    if (ChristmasTree::WantsAnswer() && (phase == Phase::Admire || phase == Phase::Speak)) {
      ChristmasTree::Answered();
      if (ChristmasTree::LastTouch(at)) a.LookAt(at, 0.9f);
      Pleased(a, 2.2f);
      reactAt = t + 0.9f, next = std::max(next, t + 2.2f);
    }
    if (reactAt >= 0 && t >= reactAt) reactAt = -1, a.LookAtPlayer(1.2f);
    switch (phase) {
      case Phase::Walk:
        if (a.Moving() && t < 15) return Status::Running;
        if (float off = len(flat(sub(a.Position(), stand))); off > 0.45f) {
          if (t < 15 && ++tries <= 3) {
            a.WalkTo(stand, YawTo(stand, flat(foot)));
            return Status::Running;
          }
          return Status::Done;
        }
        Next(Phase::Admire, "looking at the tree");
        looks = 0, next = 0;
        return Status::Running;
      case Phase::Admire: {
        if (t >= next) {
          float stay = Rng::Range(0.8f, 1.5f);
          if (looks == 0) a.LookAt(ChristmasTree::StarAt(), stay), a.HeadTilt(-4, Rng::Jitter(7), stay);
          else a.LookAt(add(foot, v3(Rng::Jitter(0.2f), Rng::Range(0.7f, 1.65f), Rng::Jitter(0.2f))), stay), a.HeadTilt(0, Rng::Jitter(8), stay);
          if (looks == 1) Pleased(a, 2.5f);
          next = t + stay;
          if (++looks > (fixes ? 3 : 4)) {
            if (fixes) Next(Phase::Fix, "adjusting a bauble"), right = Hand(a);
            else Speak(a);
          }
        }
        return Status::Running;
      }
      case Phase::Fix: {
        if (!ChristmasTree::BaubleAt(bauble, at)) return Status::Done;
        if (t <= dt) a.LookAt(at, 2.6f), a.HeadTilt(5, right ? -8.0f : 8.0f, 2.2f);
        float w, turning;
        V3 hand = TreePlay::FixAt(t, at, norm(flat(sub(a.Position(), at))), w, turning);
        if (w > 0.001f) a.TouchWith(right, hand, w);
        a.Upper({.bow = 5 * w, .twist = (right ? -6.0f : 6.0f) * w});
        if (t > TreePlay::kFixedAt && !done) {
          done = true;
          ChristmasTree::SetRight(bauble, true);
          Journal::Event("tree_bauble", {Journal::F("bauble", bauble)});
        }
        if (t > TreePlay::kFixFor) Speak(a);
        return Status::Running;
      }
      case Phase::Speak:
        if (t > 1.0f && t - dt <= 1.0f && ChristmasTree::BaubleAt(bauble, at)) a.LookAt(at, 0.8f);
        return t < 2.4f ? Status::Running : Status::Done;
    }
    return Status::Done;
  }
  void End(Actor& a) override {
    on = false;
    if (!done && fixes) ChristmasTree::SetRight(bauble, false);
    a.HeadTilt(0, 0, 0);
    if (phase == Phase::Walk && a.Moving()) a.WalkTo(a.Position(), YawTo(a.Position(), a.PlayerHead()));
  }
  float Cooldown() const override { return 330; }

 private:
  enum class Phase { Walk, Admire, Fix, Speak };
  void Next(Phase p, char const* what) { phase = p, t = 0, reactAt = -1, step = what; }
  bool Hand(Actor& a) const {
    V3 at;
    if (!ChristmasTree::BaubleAt(bauble, at)) return true;
    V3 f = norm(flat(sub(foot, a.Position())));
    return dot(flat(sub(at, a.Position())), v3(f.z, 0, -f.x)) >= 0;
  }
  void Speak(Actor& a) {
    Next(Phase::Speak, "speaking");
    Pleased(a, 2.4f);
    if (a.Now().sinceLookedAt < 3) a.LookAtPlayer(1.0f);
    int i = Rng::RangeInt(0, 3);
    if (!done && i == 3) i = 0;
    if (Rng::Chance(0.85f)) a.Say(kPretty[Dry()][i]);
  }
  Phase phase = Phase::Walk;
  bool on = false;
  float t = 0, next = 0, reactAt = -1;
  int looks = 0, bauble = -1, tries = 0;
  bool fixes = false, done = false, right = true;
  V3 foot{0, 0, 0}, stand{0, 0, 0};
};
PALSABER_INTENTION(TreeVisit);

class TreeTouch : public Intention {
 public:
  char const* Id() const override { return "tree-touch"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    V3 foot;
    if (!ChristmasTree::WantsAnswer() || w.context != GameContext::Menu || w.busyMoving || a.Lying() || a.HoldingHands() || !ChristmasTree::Where(foot)) return 0;
    return len(flat(sub(a.Position(), foot))) < 3.2f ? 2.0f : 0;
  }
  void Begin(Actor& a) override {
    t = 0, said = false;
    ChristmasTree::Answered();
    V3 at;
    if (ChristmasTree::LastTouch(at)) a.LookAt(at, 1.1f);
    a.HeadTilt(0, Rng::Chance(0.5f) ? 7.0f : -7.0f, 1.2f);
    step = "player at the tree";
  }
  Status Tick(Actor& a, float dt) override {
    t += dt;
    if (t > 0.45f && t - dt <= 0.45f) Pleased(a, 2.4f);
    if (t > 1.1f && !said) {
      said = true;
      a.LookAtPlayer(1.6f);
      if (Rng::Chance(0.8f)) a.Say(kYou[Dry()][Rng::RangeInt(0, 3)]);
    }
    return t < 2.7f ? Status::Running : Status::Done;
  }
  void End(Actor& a) override { a.HeadTilt(0, 0, 0); }
  float Cooldown() const override { return 20; }

 private:
  float t = 0;
  bool said = false;
};
PALSABER_INTENTION(TreeTouch);
}
}
