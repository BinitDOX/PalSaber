#include "Npc/Companion/State.hpp"
#include "Npc/ChristmasTree.hpp"
#include "Npc/MenuBlocks.hpp"

namespace PalSaber {

bool CompanionState::ChairClear(Spot const& s) { return MenuBlocks::Gap(SeatSpace::Chair(s.pos, s.yaw), MenuBlocks::Now()) >= MenuBlocks::kChairGap; }
Spot CompanionState::ClearSeatSpot(float side) {
  Spot s = RandomSeatSpot(side);
  for (int i = 0; i < 24 && !ChairClear(s); i++) s = RandomSeatSpot(side);
  return s;
}

void CompanionState::PlaceSeats() {
  auto gap = [](Spot const& s) { return MenuBlocks::Gap(SeatSpace::Sofa(s.pos, s.yaw), MenuBlocks::Now()); };
  float side = Rng::Chance(0.5f) ? 1.0f : -1.0f;
  sofa = SofaSpot(-side);
  if (gap(sofa) < MenuBlocks::kSofaGap)
    if (Spot other = SofaSpot(side); gap(other) > gap(sofa)) side = -side, sofa = other;
  seat = ClearSeatSpot(side);
}

void CompanionState::UpdateSeats(float dt) {
  if (world.context == GameContext::Menu && sofaGo) {
    if (TreeUp() != treeInRoom) SeatObstacles();
    ChristmasTree::Wait(!treeInRoom && !TreePlaceFree());
  }
  if (motion.Seats().empty()) {
    inSeatFor = 0, steppingOut = false;
    return;
  }
  V3 at = Position();
  if ((seatLogIn -= dt) <= 0) {
    seatLogIn = 0.5f;
    std::string doing = brain.CurrentId();
    Posture now = motion.CurrentPosture();
    if (float d = SeatSpace::Clear(motion.Seats(), at); d < 0.35f && now == Posture::Standing && !motion.Busy() && (doing != seatDoing || now != seatPosture))
      ((void)0);
    if (!motion.Busy()) seatDoing = doing, seatPosture = now;
  }

  if (steppingOut) {
    if (motion.Busy()) return;
    steppingOut = false;
    if (world.context != GameContext::Menu || !Rng::Chance(0.6f)) return;
    Face(Rng::Chance(0.6f) ? Expression::Shy : Expression::Joy, Rng::Range(0.4f, 0.6f), Rng::Range(1.2f, 2.0f));
    gaze.LookAtPlayer(Rng::Range(0.9f, 1.6f));
    HeadTilt(Rng::Range(2, 6), Rng::Chance(0.5f) ? 7.0f : -7.0f, 0.9f);
    if (Rng::Chance(0.4f)) Voice::Play(Rng::Chance(0.5f) ? Voice::Sound::Hm : Voice::Sound::Giggle);
    return;
  }
  bool hers = !FloorSit::Active() && !SaberPlayDriver::Active() && !Catch::StepsBody() && holdingWith < 0 && pendingHold < 0;
  if ((seatRetry -= dt) > 0) return;
  if (!hers || !motion.StandsInSeat()) {
    inSeatFor = 0;
    return;
  }
  bool first = inSeatFor <= 0;
  inSeatFor += dt;
  if (first) {
    float d = SeatSpace::Clear(motion.Seats(), at);
    bool inSofa = false, inTree = false;
    for (auto& s : motion.Seats())
      if (s.sofa && SeatSpace::Clear(s, at) <= d) inSofa = true;
      else if (s.round && SeatSpace::Clear(s, at) <= d) inTree = true;
    WARN("Seats: companion inside {} ({:.2f} m from its edge, at {:.2f}, {:.2f}; chair {:.2f}, {:.2f} yaw {:.0f}; sofa {:.2f}, {:.2f} yaw {:.0f}): last move {}, activity {}: relocating",
         inSofa ? "the sofa" : inTree ? "the Christmas tree" : "the chair", d, at.x, at.z, seat.pos.x, seat.pos.z, seat.yaw, sofa.pos.x, sofa.pos.z, sofa.yaw, motion.LastMove(), brain.CurrentId());
    seatNotice = Rng::Range(0.3f, 0.55f);
    V3 down = add(at, rot(self->get_rotation(), v3(Rng::Chance(0.5f) ? 0.25f : -0.25f, 0.4f, 0.35f)));
    gaze.LookAt(down, seatNotice + 0.35f);
    HeadTilt(9, Rng::Jitter(6), seatNotice);
    if (!faceHeld) Face(Expression::Surprised, 0.35f, 0.5f);
  }
  if (inSeatFor < seatNotice) return;
  if (KeepsPlaySpot("a step out of a seat")) return;
  float speed = Rng::Chance(0.45f) ? Rng::Range(1.3f, 1.45f) : Rng::Range(0.75f, 1.0f);
  motion.StepOut(speed);
  world.sinceLastMove = 0;
  steppingOut = motion.Busy();
  inSeatFor = 0;
  if (!steppingOut) seatRetry = 10, WARN("Seats: no free position nearby: companion not moved");
}
}
