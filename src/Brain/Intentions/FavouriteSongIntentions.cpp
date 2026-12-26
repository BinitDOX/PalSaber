#include <algorithm>
#include <cmath>
#include <string>

#include "Core/PrivateLog.hpp"
#include "Brain/HumShare.hpp"
#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Core/Favourites.hpp"
#include "Core/Journal.hpp"
#include "Npc/VoiceLines.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;

constexpr char const* kOurSong[] = {"ooh, our song!", "ooh, our song! hehe", "ooh! our song!"};

class OurSong : public Intention {
 public:
  char const* Id() const override { return "our-song"; }
  float Utility(Actor const& a) const override {
    if (a.Now().context != GameContext::Menu) return 0;
    if (want && HumShare::Clock() - wantAt > 3) want = false;
    if (!want) {
      int rank;
      std::string name;
      if (!Favourites::TakePicked(rank, name)) return 0;
      float chance = std::clamp((rank == 0 ? 0.85f : rank == 1 ? 0.7f : 0.55f) + 0.3f * (a.Feel().affection - 0.5f), 0.25f, 0.95f);
      if (!Rng::Chance(chance)) {
        return 0;
      }
      want = true, wantRank = rank, wantName = name, wantAt = HumShare::Clock();
    }
    return a.Now().busyMoving ? 0 : 7;
  }
  Status Tick(Actor& a, float dt) override {
    t += dt;
    if (a.Now().context != GameContext::Menu) return Status::Done;
    if (t > 0.35f && !looked) looked = true, a.LookAtPlayer(1.6f), a.Face(Expression::Joy, 0.95f, 2.2f);
    if (t > 0.5f && !said) {
      said = true;
      a.Say(kOurSong[Rng::RangeInt(0, 2)]);
      if (stands && a.HasAnim("Cheer_Fist") && Rng::Chance(0.7f)) a.Once("Cheer_Fist", 0.2f);
    }
    if (!stands && t > 0.5f && t < 1.6f) a.HeadTilt(-6 * std::sin((t - 0.5f) * 9), 0, 0.15f);
    return t < 2.6f ? Status::Running : Status::Done;
  }
  void Begin(Actor& a) override {
    want = false, t = 0, looked = said = false;
    stands = a.Now().posture == Posture::Standing;
    a.LookAt(a.MenuScreens(), 0.5f);
    a.Face(Expression::Surprised, 0.8f, 0.5f);
    step = "favourite";
    Journal::Event("oursong", {Journal::F("name", wantName), Journal::F("rank", wantRank + 1)});
  }
  void End(Actor& a) override { a.HeadTilt(0, 0, 0); }
  float Cooldown() const override { return 20; }

 private:
  mutable bool want = false;
  mutable int wantRank = 0;
  mutable std::string wantName;
  mutable double wantAt = 0;
  float t = 0;
  bool looked = false, said = false, stands = true;
};
PALSABER_INTENTION(OurSong);

class HumFavourite : public Intention {
 public:
  char const* Id() const override { return "hum-favourite"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving || w.musicPlaying || HumShare::Recent("hum-favourite")) return 0;
    if (Favourites::Count() <= 0) return 0;
    auto const& m = a.Feel();
    float shy = CurrentPersonality().shyness;
    return std::max(0.0f, 0.015f + 0.06f * m.valence + 0.05f * m.affection - 0.04f * shy - 0.05f * Tiredness(m.energy));
  }
  void Begin(Actor& a) override {
    t = 0, extra = 0, lookAfter = false;
    HumShare::Hummed("hum-favourite");
    if (!Favourites::HumPick(name, bpm)) name.clear();
    length = Rng::Range(5, 8);
    rate = Favourites::SwayRate(bpm);
    a.Face(Rng::Chance(0.6f) ? Expression::Relaxed : Expression::Joy, 0.55f, length);
    if (Rng::Chance(0.45f)) a.CloseEyes(Rng::Range(1.2f, 2.2f));
    std::string line = "hm~ hmm~ \xE2\x99\xAA " + name;
    Voice::Sound s;
    if (name.empty() || !Voice::ForLine(line, s) || s != Voice::Sound::Hum) line = "hm~ hmm~ \xE2\x99\xAA";
    a.Say(line);
    step = name.empty() ? "humming" : "humming " + name;
    Journal::Event("hum", {Journal::F("name", name)});
  }
  Status Tick(Actor& a, float dt) override {
    t += dt;
    if (a.Now().musicPlaying) length = std::min(length, t + 0.8f);
    float ease = std::clamp(std::min(t / 0.8f, (length - t) / 0.8f), 0.0f, 1.0f);
    float ph = t * rate * 2 * (float)PI;
    a.HeadTilt(2.5f * ease * std::sin(2 * ph), 8 * ease * std::sin(ph), 0.2f);
    if (t >= length && !lookAfter) {
      lookAfter = true;
      if (!a.Now().musicPlaying && Rng::Chance(0.45f)) {
        a.HeadTilt(0, 0, 0);
        a.LookAtPlayer(1.6f);
        a.Face(Expression::Joy, 0.6f, 1.6f);
        extra = 1.4f;
      }
    }
    if (t >= length && extra > 0) {
      a.HeadTilt(0, 9 * std::min(1.0f, (t - length) / 0.4f), 0.2f);
      return t < length + extra ? Status::Running : Status::Done;
    }
    return t < length ? Status::Running : Status::Done;
  }
  void End(Actor& a) override { a.HeadTilt(0, 0, 0), extra = 0; }
  float Cooldown() const override { return 300; }

 private:
  float t = 0, length = 6, rate = 0.42f, bpm = 0, extra = 0;
  bool lookAfter = false;
  std::string name;
};
PALSABER_INTENTION(HumFavourite);
}
}
