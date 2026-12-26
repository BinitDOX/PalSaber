#include "Core/PrivateLog.hpp"
#include "Npc/Companion/State.hpp"
#include "Core/Characters.hpp"
#include "Npc/Snack.hpp"

#include "Brain/ComboHype.hpp"

namespace PalSaber {

bool CompanionState::WantsToReact(float base) {
  if (reactCooldown > 0 || GestureAnswers::sulking) return false;
  float attention = motion.Busy() ? 0.4f : (brain.CurrentId() == "watch" ? 1.0f : 0.7f);
  float p = base * CurrentPersonality().reactToPlay * (0.45f + 0.5f * mood.arousal + 0.25f * (mood.affection - 0.5f)) * attention *
            (1.0f - 0.4f * Tiredness(mood.energy));
  if (!Rng::Chance(std::clamp(p, 0.0f, 0.95f))) return false;
  reactCooldown = Rng::Range(5, 12);
  return true;
}

void CompanionState::OnSongEvent(Song::Event e, int value) {
  using E = Song::Event;
  if (e == E::Started || e == E::Finished || e == E::Failed || e == E::Quit) SaberPlayDriver::MapOver(), comboShakeIn = -1;
  switch (e) {
    case E::Started:
      songWatched = songPlayed = songNotes = songMetres = 0;
      spotAge = 0;
      HighFive::SongStarted();
      Rivalry::SongStarted();
      milestone = 0;
      recentMisses = 0;
      busyFor = 0;
      world.lastResult = World::Result::None;
      world.lastSongFailed = false;
      break;
    case E::Cut: {
      if (value < milestone) milestone = 0;
      bool passed = false, huge = false;
      int count = 0;
      int notes = MapNotes();
      for (int next = Voice::NextMilestone(milestone); value >= next; next = Voice::NextMilestone(next)) {
        milestone = next, passed = true, huge |= next % 250 == 0;
        if (ComboHype::Counts(next, notes)) count = next;
      }
      float countChance = std::clamp((0.5f + 0.3f * mood.arousal) * CurrentPersonality().reactToPlay, 0.3f, 0.9f);
      if (count && MayHype() && ComboHype::WillCount(countChance, comboCountAgo, Rng::Range(0.0f, 0.999f))) {
        CountCombo(count);
      } else if (huge && !GestureAnswers::sulking) {
        cheerCooldown = Rng::Range(5, 8);
        Cheer(1, Voice::Moment::Huge);
      } else if (passed && WantsToCheer(value >= 100 ? 1.0f : 0.8f)) {
        Cheer(value >= 200 ? 1.0f : 0.7f, value >= 100 ? Voice::Moment::Milestone : Voice::Moment::Some);
      }
      break;
    }
    case E::Miss:
      busyMissed = true;
      recentMisses += 1;
      if (recentMisses >= 3) {
        recentMisses = 0;
        if (!WantsToReact(0.6f)) break;
        Face(Rng::Chance(0.3f) ? Expression::Scared : Expression::Surprised, 0.9f, 1.2f);
        Say(Rng::Chance(0.5f) ? "ah-" : "careful!");
      }
      break;
    case E::BombHit:
      if (!WantsToReact(0.5f)) break;
      Face(Rng::Chance(0.5f) ? Expression::Scared : Expression::Surprised, 1, 1.2f);
      Say("eek");
      break;
    case E::ComboBreak:
      if (ComboHype::LongBreak(value, MapNotes()) && MayHype() && Rng::Chance(std::min(0.9f, 0.6f + 0.3f * CurrentPersonality().reactToPlay))) {
        ComboBroke(value);
      } else if (value >= 50 && WantsToReact(std::min(0.9f, 0.3f + value / 300.0f))) {
        Face(value >= 150 && Rng::Chance(0.4f) ? Expression::Scared : Expression::Sad, 0.7f, 1.5f);
        Say("aww");
      }
      milestone = 0;
      break;
    case E::Failed:
      Singing::Stop();
      SongEffort("failed");
      world.lastSongFailed = true;
      world.lastResult = World::Result::Failed;
      world.songEndCount++;
      world.sinceSongEnded = 0;
      mood.On(Feel::SongFailed, personality);
      Face(Expression::Sad, 0.9f, 4);
      Say("...");
      HighFive::SongEnded(*this, false);
      break;
    case E::Finished: {
      Singing::Stop();
      SongEffort("cleared");
      auto s = Song::Current();
      if (s.misses == 0 && s.cuts > 0) {
        int herNotes = 0;
        bool herClean = true;
        for (int c : {0, 1}) {
          auto p = Song::CompanionStats(c);
          herNotes += p.good + p.bad + p.missed;
          herClean = herClean && p.bad + p.missed == 0;
        }
        bool joint = herNotes > 0 && herClean;
        Confetti::Happened(joint ? Confetti::Moment::JointFC : Confetti::Moment::YourFC);
      }
      HighFive::SongEnded(*this, true);
      CompareScores();
      world.lastSongFailed = false;
      world.lastResult = World::Result::Cleared;
      world.songEndCount++;
      world.sinceSongEnded = 0;
      bool fc = s.misses == 0 && s.cuts > 0;
      mood.On(fc ? Feel::FullCombo : Feel::SongCleared, personality);
      Cheer(fc ? 1.0f : 0.6f);
      auto remark = HerScores::Remark();
      Say(!remark.empty() ? remark : fc ? "full combo!!" : "nice!");
      break;
    }
    case E::Quit:
      Singing::Stop();
      SongEffort("quit");
      if (world.lastResult == World::Result::Failed && world.sinceSongEnded < 2) break;
      world.sinceSongEnded = 0;
      world.lastSongFailed = false;
      world.lastResult = World::Result::Quit;
      HighFive::SongEnded(*this, false);
      world.songEndCount++;
      break;
    default:
      break;
  }
}

void CompanionState::CountHerPlaying(float dt) {
  float cut = 0;
  for (int c : {0, 1}) {
    auto p = Song::CompanionStats(c);
    cut += p.good + p.bad;
  }
  if (Duel::SideBySide()) cut = std::max(cut, (float)Duel::HerScore().hits);
  songNotes = std::max(songNotes, cut);
  auto root = body ? body->Root() : nullptr;
  if (!root || dt <= 0) return;
  V3 feet = root->get_position();
  for (int h : {0, 1}) {
    V3 wrist;
    Q frame;
    float palm = 0;
    if (!body->HandFrame(h == 1, wrist, frame, palm)) {
      songHandKnown[h] = false;
      continue;
    }
    V3 at = sub(wrist, feet);
    float went = len(sub(at, songHand[h]));
    if (songHandKnown[h] && went > 0.3f * dt && went < 15 * dt) songMetres += went;
    songHand[h] = at, songHandKnown[h] = true;
  }
}

void CompanionState::SongEffort(char const* how) {
  if (songWatched + songPlayed < 5) return void(songWatched = songPlayed = songNotes = songMetres = 0);
  float was = mood.energy, cost = mood.SongCost(songWatched, songNotes, songMetres, personality);
  songWatched = songPlayed = songNotes = songMetres = 0;
}

void CompanionState::CompareScores() {
  auto tally = RivalTally();
  if (!Rivalry::SongCleared(tally)) return;
  memory.rivals[RivalKey()] = tally;
  saveTimer = 0;
}

Rivalry::Tally CompanionState::RivalTally() const {
  auto it = memory.rivals.find(RivalKey());
  return it == memory.rivals.end() ? Rivalry::Tally{} : it->second;
}

bool CompanionState::WantsToCheer(float base) {
  if (cheerCooldown > 0 || GestureAnswers::sulking || !Rng::Chance(std::min(0.95f, base * (0.75f + 0.3f * mood.arousal)))) return false;
  cheerCooldown = Rng::Range(5, 8);
  return true;
}

void CompanionState::UpdatePlayUrge(float dt) {
  bool map = PlayingNow() && Song::Current().active, plays = SaberPlayDriver::Dancing() >= 0;
  if (world.context == GameContext::Song && !map) return;
  if (plays && !playedLast) mood.play = std::max(0.0f, mood.play - PlayUrge::kGotOne);
  if (plays != playedLast) ((void)0);
  playedLast = plays;
  mood.play = PlayUrge::Tick(mood.play, dt, map, plays, CurrentPersonality().wantsToPlay, mood.energy, 0.0f);
}

void CompanionState::UpdatePassage(float dt) {
  cheerCooldown -= dt;
  UpdateComboHype(dt);
  if (!PlayingNow() || !Song::Current().active) return;
  if (world.densityAhead >= 4.5f) {
    if (busyFor <= 0) busyMissed = false;
    busyFor += dt;
  } else if (world.densityAhead < 2.5f && busyFor > 0) {
    if (busyFor >= 6 && !busyMissed && WantsToCheer(1)) Cheer(0.8f, Voice::Moment::Some);
    busyFor = 0;
  }
}

void CompanionState::Cheer(float strength, Voice::Moment words, std::string const* say) {
  if (Spectator::Tense()) return;
  if (Singing::Now()) return mood.On(Feel::Cheered, personality, strength);
  Face(Expression::Joy, std::min(1.0f, 0.6f + 0.4f * strength), 2);
  if (Rng::Chance(0.35f + 0.3f * strength)) face.Micro(MicroKind::BrowFlash, 0.8f + 0.2f * strength);
  bool playing = SaberPlayDriver::ArmBusy();
  PomPoms::Boost(strength);
  if (HandProps::Active() != HandProps::Kind::None) playing = true;
  if (FloorSit::Active()) playing = true;
  bool seated = world.posture == Posture::Seated;
  if (!playing && Spectator::Cheer(strength, words == Voice::Moment::Huge)) playing = true;
  if (!playing && !motion.Busy() && waveTime < 0) {
    waveTime = 0;
    waveLength = 0.9f + 0.6f * strength;
  }
  if (!playing && !seated && strength > 0.8f && !motion.Busy() && HasAnim("Yes")) Once("Yes", 0.2f);
  if (say) {
    Say(*say);
    mood.On(Feel::Cheered, personality, strength);
    return;
  }
  Voice::Cheer(words);
  static char const* const cheers[] = {"go go!", "nice!", "haha!", "whoa!", "let's go!", "yay!", "yeah!"};
  static int lastCheer = -1;
  int line = Rng::RangeInt(0, strength >= 0.95f ? 6 : 4);
  if (line == lastCheer) line = (line + 1) % 5;
  Say(cheers[lastCheer = line]);
  mood.On(Feel::Cheered, personality, strength);
}

int CompanionState::MapNotes() const {
  auto s = Song::Current();
  if (!s.active || s.length <= 0) return 400;
  int n = (int)std::lround(Song::Density(0, s.length) * s.length);
  return n > 0 ? n : 400;
}
bool CompanionState::MayHype() const {
  auto s = Song::Current();
  return s.active && !s.replay && !Spectator::Tense() && !Spectator::CloseCall() && !Singing::Now() &&
         !SaberPlayDriver::Active() && !Duel::SideBySide() && !GestureAnswers::sulking;
}
void CompanionState::CountCombo(int combo, bool test) {
  comboCountAgo = 0;
  cheerCooldown = Rng::Range(5, 8);
  std::string line = ComboHype::CountLine(combo);
  Cheer(combo >= 200 ? 1.0f : 0.8f, Voice::Moment::Milestone, &line);
}
void CompanionState::ComboBroke(int broken, bool test) {
  Face(Rng::Chance(0.5f) ? Expression::Scared : Expression::Sad, 0.85f, 1.0f);
  Say(ComboHype::WinceLine(Rng::RangeInt(0, 99), comboWince));
  comboShakeIn = ComboHype::kShakeOffAfter;
  reactCooldown = std::max(reactCooldown, 3.0f);
}
void CompanionState::UpdateComboHype(float dt) {
  comboCountAgo += dt;
  if (comboShakeIn < 0 || (comboShakeIn -= dt) > 0) return;
  comboShakeIn = -1;
  if (!MayHype()) return;
  ShakeHead(0.9f);
  Face(Expression::Joy, 0.6f, 2.0f);
  Say(ComboHype::ShakeOffLine(Rng::RangeInt(0, 99), comboShake));
}

void CompanionState::UpdatePointing(float dt) {
  pointFresh -= dt;
  bool armsBusy = holdingWith >= 0 || patHeadLeft > 0 || beckonBackW > 0.01f;
  for (int r = 0; r < 2; r++) {
    bool right = r == 1;
    float want = pointFresh > 0 && right == pointRight && beckonBackW <= 0.01f ? pointWant : 0;
    pointNow[r] += (want - pointNow[r]) * damp(8, dt);
    V3 shoulder;
    if (pointNow[r] > 0.01f && body && !armsBusy && body->ShoulderPosition(right, shoulder))
      body->ApplyReach(right, add(shoulder, mul(norm(sub(pointTarget, shoulder)), 0.5f)), pointNow[r] * (1 - MenuHandles::Holding(right)));
    bool taken = armsBusy || waveTime >= 0 || HighFive::ArmBusy() || HandOver::ArmBusy() || SaberPlayDriver::ArmBusy();
    MenuHandles::Aim(right, pointTarget, taken ? 0 : pointNow[r]);
  }
}

void CompanionState::DrawPointing() {
  float weight = pointNow[pointRight ? 1 : 0];
  V3 hand{0, 0, 0};
  bool hasHand = false;
  if (weight > 0.01f && body) {
    hasHand = body->HandPosition(pointRight, hand);
    if (!hasHand) {
      hand = add(body->HeadPivot()->get_position(), v3(0, -0.35f, 0));
      hasHand = true;
    }
  }
  V3 front;
  float lined;
  if (hasHand && MenuHandles::Front(pointRight, front, lined)) return MenuLaser::Draw(true, front, pointTarget, weight * lined, 0, pointRight);
  MenuLaser::Draw(hasHand, hand, pointTarget, weight, 0.06f, pointRight);
}

void CompanionState::UpdateMovedHands(float dt) {
  bool taken = SaberPlayDriver::ArmBusy() || HandOver::ArmBusy() || HighFive::ArmBusy() || holdingWith >= 0 || waveTime >= 0 || thumbTime >= 0;
  V3 l, r;
  if (!body->ShoulderPosition(false, l) || !body->ShoulderPosition(true, r)) return;
  V3 mid = lerp(l, r, 0.5f), right = norm(flat(sub(r, l))), ahead = v3(-right.z, 0, right.x);
  for (int i : {0, 1}) {
    auto& h = movedHand[i];
    h.fresh -= dt;
    h.now += ((h.fresh > 0 && !taken ? h.want : 0) - h.now) * damp(taken ? 18 : 12, dt);
    if (h.now <= 0.01f) {
      h.at = h.to;
      continue;
    }
    h.at = lerp(h.at, h.to, damp(11, dt));
    V3 target = add(mid, add(add(mul(right, h.at.x), v3(0, h.at.y, 0)), mul(ahead, h.at.z)));
    if (i == 1 && upperNow.toMouth > 0.005f) {
      V3 lips, wrist;
      Q face;
      if (body->Lips(lips, face) && Snack::WristAt(lips, face, wrist)) {
        V3 o = upperNow.atMouth;
        target = lerp(target, add(wrist, add(add(mul(right, o.x), v3(0, o.y, 0)), mul(ahead, o.z))), upperNow.toMouth);
      }
    }
    body->ApplyReach(i == 1, target, h.now);
    if (h.fist > 0) body->ThumbHand(i == 1, h.now * h.fist);
    else if (h.fist < 0) body->HandShape(i == 1, Rps::Rock, h.now * std::min(1.0f, -h.fist));
  }
}

void CompanionState::UpdateHoldOut(bool right, float dt) {
  auto& h = holdOut[right ? 1 : 0];
  h.fresh -= dt;
  bool taken = SaberPlayDriver::ArmBusy() || HandOver::ArmBusy() || HighFive::ArmBusy() || holdingWith >= 0;
  h.now += ((h.fresh > 0 && !taken ? h.want : 0) - h.now) * damp(taken ? 18 : 10, dt);
  V3 at, other;
  if (h.now <= 0.01f || !body->ShoulderPosition(right, at) || !body->ShoulderPosition(!right, other)) return;
  V3 way = flat(sub(h.to, at)), out = norm(flat(sub(at, other))), up = v3(0, 1, 0);
  way = len(way) > 0.05f ? norm(way) : rot(self->get_rotation(), v3(0, 0, 1));
  float arm;
  arm = body->ArmReach(right, arm) ? std::max(0.3f, arm - 0.055f) : 0.41f;
  float breathe = 0.01f * std::sin(time * 2.1f);
  V3 target = add(at, add(add(mul(way, 0.80f * arm), mul(out, 0.05f * arm)), mul(up, -0.42f * arm + breathe)));
  body->ApplyReachBent(right, target, add(mul(up, -1), mul(out, 0.35f)), h.now);
  body->FacePalm(right, norm(add(up, mul(way, 0.25f))), norm(add(way, mul(up, -0.15f))), h.now);
  body->OpenHand(right, h.now, 0.6f);
}

bool CompanionState::HeadPatHer(HeadPat::Her& her, V3 fwd) {
  if (!body || !self) return false;
  V3 root = self->get_position();
  V3 f = flat(rot(self->get_rotation(), v3(0, 0, 1)));
  f = len(f) > 0.05f ? norm(f) : fwd;
  V3 r = v3(f.z, 0, -f.x);
  for (int i : {0, 1}) {
    V3 s;
    if (!body->ShoulderPosition(i == 1, s)) return false;
    V3 rel = sub(s, root);
    her.shoulder[i] = v3(dot(rel, r), rel.y, dot(rel, f));
    float reach = 0;
    her.reach[i] = body->ArmReach(i == 1, reach) ? reach : 0.45f;
  }
  V3 hips;
  if (body->HipsPosition(hips)) her.hips = std::max(0.3f, hips.y - root.y - 0.02f);
  if (auto h = body->HeadPivot()) {
    V3 rel = sub(h->get_position(), root);
    auto e = Characters::For(body->Model() ? face.ModelKey() : "").eyes;
    her.eyes = v3(dot(rel, r), rel.y + e.y, dot(rel, f) + e.z);
  }
  return true;
}

float CompanionState::PrepareHeadPat() {
  if (!self) return 0.38f;
  V3 root = self->get_position(), head = lastPlayerHead;
  V3 fwd = flat(sub(head, root));
  fwd = len(fwd) > 0.05f ? norm(fwd) : flat(rot(self->get_rotation(), v3(0, 0, 1)));
  HeadPat::Her her;
  if (!HeadPatHer(her, fwd)) return 0.38f;
  float side = dot(sub(head, root), flat(rot(self->get_rotation(), v3(1, 0, 0))));
  patHand = PatHand(side);
  bool wantHead = HeadPat::WantHead(patForce, patLast, patStreak, Rng::Range(0.0f, 1.0f));
  patWant = wantHead ? 0 : 1, patWantBy = time + 8;
  auto fit = HeadPat::Choose(wantHead, her, patHand == 1, head.y - root.y, 0.38f, false);
  return fit.stand;
}

int CompanionState::PatHand(float side) const {
  int h = std::abs(side) > 0.05f ? (side > 0 ? 1 : 0) : (Rng::Chance(0.5f) ? 1 : 0);
  if (MenuHandles::Holding(h == 1) > 0.01f && MenuHandles::Holding(h != 1) <= 0.01f) h = 1 - h;
  return h;
}

void CompanionState::UpdateHeadPat(float dt, V3 playerHead) {
  if (patHeadLeft <= 0 || !body) return;
  V3 root = self->get_position();
  V3 fwd = flat(sub(playerHead, root));
  fwd = len(fwd) > 0.05f ? norm(fwd) : flat(rot(self->get_rotation(), v3(0, 0, 1)));
  V3 right = v3(fwd.z, 0, -fwd.x);
  if (!patStarted) {
    if (motion.Busy() && (patHeadTime += dt) < 1.5f) return;
    patStarted = true, patHeadTime = 0;
    HeadPat::Her her;
    if (!HeadPatHer(her, fwd)) return void(patHeadLeft = 0);
    if (patHand < 0) {
      float side = dot(sub(playerHead, root), flat(rot(self->get_rotation(), v3(1, 0, 0))));
      patHand = PatHand(side);
    }
    if (MenuHandles::Holding(patHand == 1) > 0.01f) {
      if (MenuHandles::Holding(patHand != 1) > 0.01f) {
        patHeadLeft = 0, patHand = -1;
        return;
      }
      patHand = 1 - patHand;
    }
    bool wantHead = patWant >= 0 ? patWant == 0 : HeadPat::WantHead(patForce, patLast, patStreak, Rng::Range(0.0f, 1.0f));
    patWant = -1;
    float d = len(flat(sub(playerHead, root))), eyeUp = playerHead.y - root.y;
    auto fit = HeadPat::Choose(wantHead, her, patHand == 1, eyeUp, d, true);
    if (!fit.ok) {
      patHeadLeft = 0, patHand = -1;
      return;
    }
    int kind = fit.spot == HeadPat::Spot::Shoulder ? 1 : 0;
    patStreak = kind == patLast ? patStreak + 1 : 1, patLast = kind;
    patPlan = HeadPat::Make(patSeconds, (uint32_t)Rng::Range(0.0f, 1e6f), fit);
  }
  patHeadLeft -= dt;
  patHeadTime += dt;
  bool rh = patHand == 1;
  auto p = HeadPat::At(patPlan, patHeadTime);
  float cut = std::clamp(patHeadLeft / 0.15f, 0.0f, 1.0f);
  float w = p.weight * cut;
  float legs = std::clamp(patHeadLeft / 0.3f, 0.0f, 1.0f);
  if ((p.rise > 0.01f || p.crouch > 0.002f) && motion.CurrentPosture() == Posture::Standing && !motion.Busy()) {
    Body::PlayPose pose;
    pose.weight = legs;
    pose.crouch = (p.crouch - HeadPat::kRise * p.rise) * legs;
    pose.heel[0] = pose.heel[1] = p.rise;
    body->ApplyPlayPose(pose, dt);
  }
  if (p.bend > 0.1f) body->ApplyFullBow((p.bend + p.lean) * cut, 0);
  else if (p.lean > 0.1f) body->ApplyBow(p.lean * cut);
  if (p.shrug > 0.01f) {
    Body::StretchBack b;
    b.lift[rh ? 1 : 0] = HeadPat::kShrug * p.shrug * cut;
    body->ApplyStretchBack(b);
  }
  auto frame = HeadPat::Contact(patPlan.fit.spot, playerHead, fwd, right, rh, patPlan.fit.sideUp);
  auto hand = HeadPat::Place(frame, p);
  body->ApplyReachBent(rh, hand.target, frame.elbow, w);
  body->FacePalm(rh, hand.palm, hand.fingers, w);
  body->OpenHand(rh, w, p.relaxed);
  float nod = p.nod - 0.85f * p.bend * cut;
  if (std::abs(p.tilt) > 0.1f || std::abs(nod) > 0.1f) HeadTilt(nod, p.tilt, 0.1f);
  if (patHeadLeft <= 0) patHand = -1;
}

void CompanionState::OnBeckon(int outcome) {
  if (outcome == 0 && world.context == GameContext::Menu) {
    if (holdingWith >= 0) StopHolding(false);
    pendingHold = -1;
    brain.Abort(*this);
  }
  bool herPick = world.context == GameContext::Menu && brain.CurrentId() == "pick-song" && brain.ForYou(*this) == LeaveIt::Now && !Duel::Armed();
  if (world.context != GameContext::Menu || holdingWith >= 0 || pendingHold >= 0 || (MenuLaser::PointersTaken() && !herPick)) {
    return;
  }
  std::string cur = brain.CurrentId();
  if (cur == "come-here") {
    return;
  }
  if (outcome < 0 && (waveTime >= 0 || time - lastBeckonAt < beckonGap)) {
    return;
  }
  lastBeckonAt = time;
  beckonGap = Rng::Range(6.0f, 10.0f);
  auto const& persona = CurrentPersonality();
  gaze.LookAtPlayer(1.5f);
  if (outcome < 0) {
    bool withYours = cur == "hand-saber" && HandOver::InHerHand() >= 0 && !HandOver::HasPending() && motion.CurrentPosture() == Posture::Standing;
    LeaveIt leave = withYours ? LeaveIt::Now : brain.ForYou(*this);
    bool free = SmallThing(cur) || leave == LeaveIt::Now || leave == LeaveIt::Soon;
    if (len(flat(sub(self->get_position(), lastPlayerHead))) < 1.0f && !motion.Lying()) {
      bool stays = free && !withYours && !FloorSit::Active() && cur != "rest-with-you";
      Face(Expression::Joy, 0.6f, 1.5f);
      HeadTilt(0, Rng::Chance(0.5f) ? 10.0f : -10.0f, 1.2f);
      Say("I'm right here~");
      if (stays) brain.YouCall({"a beckon", "come-here", nullptr, [](Actor const& a) { return a.Now().context == GameContext::Menu; }, true});
      return;
    }
    if (motion.Lying()) {
      return;
    }
    if (!free) {
      Face(Expression::Relaxed, 0.4f, 1.5f);
      Say(Rng::Chance(0.5f) ? "hm?" : "busy~");
      return;
    }
    float come = (0.35f + 0.45f * mood.affection + 0.25f * (mood.valence - 0.5f) + 0.1f * mood.arousal -
                  0.25f * Tiredness(mood.energy)) *
                 persona.Weight("come-here");
    if (Rng::Chance(std::clamp(come, 0.1f, 0.95f))) {
      outcome = 0;
    } else {
      float w[3] = {0.4f + 0.6f * mood.valence, 0.15f + (mood.valence < 0.4f ? 0.9f : 0.0f),
                    0.2f + 1.2f * mood.mischief};
      float r = Rng::Range(0, w[0] + w[1] + w[2]);
      outcome = r < w[0] ? 1 : r < w[0] + w[1] ? 2 : 3;
    }
  }
  static char const* const answers[] = {"comes", "head shake", "pout", "you come here!"};
  switch (outcome) {
    case 0:
      if (cur == "hand-saber") brain.ForceNext("come-here");
      else brain.YouCall({"a beckon", "come-here",
                     [](Actor& a, char const*) { a.Face(Expression::Relaxed, 0.4f, 1.5f), a.Say(Rng::Chance(0.5f) ? "hm?" : "busy~"); },
                     [](Actor const& a) { return a.Now().context == GameContext::Menu; }, true});
      Face(Expression::Joy, 0.6f, 1.5f);
      Say(Rng::Chance(0.5f) ? "coming~" : "okay!");
      break;
    case 1:
      ShakeHead(Rng::Range(0.8f, 1.1f));
      Face(Expression::Joy, 0.6f, 1.8f);
      Say(Rng::Chance(0.5f) ? "nope~" : "mm-mm~");
      break;
    case 2:
      Face(Expression::Angry, 0.55f, 2.2f);
      HeadTilt(-3, Rng::Chance(0.5f) ? 8.0f : -8.0f, 1.8f);
      Say("mou...");
      mood.On(Feel::BeckonedWhileGrumpy, personality);
      break;
    default: {
      Face(Expression::Joy, 0.7f, 2.2f);
      Say("you come here!");
      bool armsFree = patHeadLeft <= 0 && waveTime < 0 && pointFresh <= 0 && pointNow[0] < 0.01f &&
                      pointNow[1] < 0.01f && !SaberPlayDriver::ArmBusy() && !HandOver::ArmBusy() &&
                      stare.Active() == StareReactor::Kind::None;
      if (armsFree && body && !motion.Busy() && motion.CurrentPosture() == Posture::Seated &&
          motion.HasAnim("Beckon_Seated")) {
        Once("Beckon_Seated", 0.3f);
      } else if (armsFree && body) {
        beckonBackTime = 0;
        beckonBackCurlT = 0;
        beckonBackLength = Rng::Range(1.4f, 1.9f);
        beckonBackRight = Rng::Chance(0.7f);
      }
      break;
    }
  }
}
}
