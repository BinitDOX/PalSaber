#include "Brain/NiceTrick.hpp"

#include "Interop/TriickSaber.hpp"
#include "Npc/Companion/State.hpp"
#include "Npc/DuelPlay.hpp"
#include "Npc/PlayerTricks.hpp"
#include "Npc/RpsPump.hpp"
#include "Npc/TrickFollow.hpp"

namespace PalSaber {
namespace {
namespace NT = NiceTrick;
NT::Watch yours[2];
NT::Pace pace;
NT::Rate rate;
PlayerTricks::Now count;
int song = -1, lastLine[3] = {-1, -1, -1};
float own = -1, ownTry = 0;
constexpr float kShows = 8;

bool AskTrick(float within) { return Duel::SideBySide() ? DuelPlay::AskTrick(within) : SaberPlayDriver::AskTrick(within); }

int FreeArm() {
  if (Duel::SideBySide()) return -1;
  int arm = -1;
  for (int s : {0, 1}) {
    auto p = SaberPlayDriver::State(s);
    if (p == SaberPlayDriver::Phase::Playing) {
      if (arm >= 0) return -1;
      arm = SaberPlayDriver::RightArm(s) ? 0 : 1;
    } else if (p != SaberPlayDriver::Phase::Idle && p != SaberPlayDriver::Phase::Failed) {
      return -1;
    }
  }
  return arm;
}
}

PlayerTricks::Now PlayerTricks::Get() { return count; }

void CompanionState::UpdateNiceTrick(float dt) {
  auto s = Song::Current();
  if (!s.active || s.replay || !Interop::TriickSaber::Available()) {
    own = -1, count = {};
    for (auto& w : yours) w = {};
    return;
  }
  if (Song::Which() != song) {
    if (pace.Tricks()) ((void)0);
    song = Song::Which(), own = -1, count = {}, rate = {}, pace.NewSong();
    for (auto& w : yours) w = {};
  }
  if (s.paused || dt <= 0) return;
  pace.Tick(dt), rate.Tick(dt), count.since += dt;
  bool plays = SaberPlayDriver::Active() || Duel::SideBySide();
  bool calm = !Voice::Busy() && !Spectator::Tense() && !Spectator::CloseCall() && !Singing::Now() && !GestureAnswers::sulking && s.length - s.time > 4;
  bool may = calm && saidTimer < 2;
  if (own >= 0) {
    if ((own += dt) > NT::kOwnWithin || !plays) own = -1;
    else if (calm && own >= NT::kOwnAfter && (ownTry -= dt) <= 0) {
      ownTry = 0.7f;
      if (AskTrick(kShows)) {
        own = -1, may = false;
        char const* line = NT::Say(NT::Line::Own, NT::Kind::None, Rng::RangeInt(0, 99), lastLine[2]);
        Voice::Play(Voice::Sound::CheckThis);
        Say(line);
        Face(Expression::Smug, 0.7f, 2.0f);
      }
    }
  }
  using Interop::TriickSaber::Hand;
  using Interop::TriickSaber::SaberState;
  for (int h : {0, 1}) {
    auto state = Interop::TriickSaber::State((Hand)h);
    bool gone = state == SaberState::None || state == SaberState::Claimed || SaberControl::State(h) != SaberControl::Owner::Player, any = false;
    NT::Trick k;
    bool lasted = yours[h].Step(Interop::TriickSaber::Spinning((Hand)h), state == SaberState::Thrown || state == SaberState::Returning, gone, dt, k, &any);
    if (any) count.all++, count.since = 0, rate.Add();
    if (!lasted) continue;
    count.lasting++;
    YouDidATrick();
    float chance = pace.Chance(k, CurrentPersonality().reactToPlay);
    pace.Seen();
    if (chance <= 0 || !may || own >= 0 || !Rng::Chance(chance)) continue;
    pace.Said(Rng::Range(0.0f, 1.0f));
    may = false;
    auto kind = k.big ? NT::Line::Big : NT::Line::Praise;
    char const* line = NT::Say(kind, k.kind, Rng::RangeInt(0, 99), lastLine[(int)kind]);
    if (plays) own = 0, ownTry = 0;
    char const* shows = "face";
    if (int arm = plays ? FreeArm() : -1; arm >= 0 && !HighFive::ArmBusy() && patWith < 0 && HandProps::Active() == HandProps::Kind::None) {
      trickCheer = 0, trickCheerRight = arm == 1, trickThumb = !k.big && Rng::Chance(0.35f);
      shows = trickThumb ? "thumbs up with the free hand" : "fist pump with the free hand";
    } else if (!plays && Spectator::Trick(k.big)) {
      shows = "full-body cheer";
    } else if (!plays) {
      PomPoms::Boost(0.8f);
      if (HandProps::Active() == HandProps::Kind::PomPoms) shows = "pom poms";
      else if (HandProps::Active() == HandProps::Kind::None && !FloorSit::Active() && !motion.Busy() && waveTime < 0)
        waveTime = 0, waveLength = 1.4f, shows = "a fist pump";
    }
    Voice::Play(Voice::Sound::NiceTrick);
    Say(line);
    Face(k.big ? Expression::Surprised : Expression::Joy, k.big ? 0.9f : 0.9f, k.big ? 0.8f : 2.2f);
    if (k.big) FacePart(FaceChannel::Mouth, Expression::Joy, 0.8f, 2.4f);
    FaceMicro(MicroKind::BrowFlash, 1);
    if (!plays || world.calmAhead > 0.9f) LookAtPlayer(plays ? 0.8f : 2.2f);
    cheerCooldown = std::max(cheerCooldown, 5.0f);
  }
  count.perMinute = rate.PerMinute();
}

void CompanionState::UpdateTrickCheer(float dt, V3 playerHead) {
  if (trickCheer < 0 || !body) return;
  trickCheer += dt;
  int arm = FreeArm();
  bool ok = arm == (trickCheerRight ? 1 : 0) && !HighFive::ArmBusy() && patWith < 0 && !Song::Current().paused;
  trickCheerFade = std::clamp(trickCheerFade + (ok ? dt : -dt) / 0.2f, 0.0f, 1.0f);
  if (trickCheer > (trickThumb ? 1.7f : NT::kPump) || (!ok && trickCheerFade <= 0)) return void(trickCheer = -1);
  if (trickThumb) return ThumbUp::LateUpdate(*body, playerHead, trickCheerRight, trickCheer, 0.75f, smoothstep(trickCheerFade));
  V3 at, other;
  if (!body->ShoulderPosition(trickCheerRight, at) || !body->ShoulderPosition(!trickCheerRight, other)) return;
  auto f = NT::PumpAt(trickCheer);
  V3 out = norm(flat(sub(at, other))), front = trickCheerRight ? v3(-out.z, 0, out.x) : v3(out.z, 0, -out.x);
  float w = f.weight * smoothstep(trickCheerFade);
  body->ApplyReachBent(trickCheerRight, add(at, add(add(mul(front, f.ahead), mul(out, 0.07f)), v3(0, f.up, 0))), norm(add(v3(0, -1, 0), mul(out, 0.5f))), w);
  body->HandShape(trickCheerRight, Rps::Rock, w);
}
}
