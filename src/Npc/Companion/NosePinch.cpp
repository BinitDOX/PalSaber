#include "Core/PrivateLog.hpp"
#include "Npc/Companion/State.hpp"
#include "Npc/HeadShape.hpp"
#include "Npc/PlayerInput.hpp"

namespace PalSaber {
namespace {
namespace NP = NosePinch;

struct Words {
  char const* k[2][3][3];
};
constexpr Words kMuffled = {{{{"nn~!", "mmnh!", "nnngh~!"}, {"nn~!", "mmnh!", "nnngh~!"}, {"nngh!", "mmph!", "hnn!"}},
                             {{"...really?", "...seriously?", "...okay."}, {"...really?", "...excuse me?", "...how mature."}, {"...really?", "...seriously?", "...okay."}}}};
constexpr Words kFreed = {{{{"pwah! hey~!", "hey~!", "my nose~!"}, {"pwah! hey~!", "hey~!", "my nose~!"}, {"pwah! hey!", "hey, hey!", "whoa, my nose!"}},
                           {{"okay. enough.", "hey.", "you done?"}, {"okay. enough.", "rude.", "are you done?"}, {"okay. enough.", "hey.", "you done?"}}}};
constexpr Words kGiggle = {{{{"hehe~ my nose!", "ehehe... that tickles~", "hehe, hey~"}, {"hehe~ my nose!", "ehehe... that tickles~", "hehe, hey~"}, {"haha, my nose!", "haha, that tickles!", "hehe, hey!"}},
                            {{"heh. cute.", "...happy now?", "very funny."}, {"heh. cute.", "...happy now?", "very funny."}, {"heh. cute.", "...happy now?", "very funny."}}}};
constexpr Words kPout = {{{{"hmph, my nose...", "hmph. meanie~", "hmph, that was mine"}, {"mou~", "hmph, my nose...", "mou, meanie~"}, {"hmph, my nose...", "hmph. not fair!", "hmph, come on"}},
                          {{"...why.", "was that necessary?", "tch."}, {"...why.", "was that necessary?", "hmph."}, {"...why.", "was that necessary?", "tch."}}}};
constexpr Words kSulk = {{{{"enough~!", "no more~!", "off limits~!"}, {"enough~!", "no more~!", "off limits~!"}, {"enough!", "no more!", "off limits!"}},
                          {{"enough.", "that's it. no more.", "off limits."}, {"enough.", "that's it. no more.", "off limits."}, {"enough.", "that's it. no more.", "off limits."}}}};
constexpr Words kAgain = {{{{"mm~ again?", "one more~?", "hehe, again?"}, {"mm~ again?", "one more~?", "hehe, again?"}, {"hehe, again?", "one more?", "go on~"}},
                           {{"...well?", "...go on.", "hm. again?"}, {"...well?", "...go on.", "hm. again?"}, {"...well?", "...go on.", "hm. again?"}}}};
constexpr Words kBoop = {{{{"boop~!", "got yours~", "hehe, boop!"}, {"boop~!", "got yours~", "hehe, boop!"}, {"boop!", "got yours!", "haha, boop!"}},
                          {{"boop.", "now we're even.", "got yours."}, {"boop.", "now we're even.", "got yours."}, {"boop.", "now we're even.", "got yours."}}}};
void PlayOne(std::initializer_list<Voice::Sound> sounds) {
  for (auto s : sounds)
    if (Voice::Play(s)) return;
}
}

char const* CompanionState::NoseTaken() const {
  if (world.context != GameContext::Menu) return "not in the menu";
  if (holdingWith >= 0 || pendingHold >= 0) return "holding hands";
  if (patWith >= 0) return "being patted";
  if (patHeadLeft > 0) return "patting player";
  if (motion.Busy() && !motion.Lying()) return "moving";
  if (GameHands::Taken() || Catch::Playing()) return "game active";
  if (HighFive::ArmBusy()) return "high five";
  if (HandOver::HasPending() || HandOver::ArmBusy() || MenuHandles::AnyHers() || SaberPlayDriver::Active()) return "a saber hand-over";
  if (pointFresh > 0 || MenuLaser::PointersTaken()) return "pointing";
  std::string cur = brain.CurrentId();
  for (char const* id : {"rps", "play-catch", "high-five", "hand-saber", "ask-saber", "steal-saber", "solo-", "duel-", "hide-seek", "console", "pick-song", "greet", "meet"})
    if (cur.rfind(id, 0) == 0) return "current action not interruptible";
  return nullptr;
}

V3 CompanionState::NoseTip(Q& look) const {
  auto h = body->HeadPivot();
  V3 at = h->get_position(), lips, eyes;
  if (!body->Lips(lips, look)) look = h->get_rotation();
  bool known = body->Eyes(eyes);
  return add(at, rot(look, NP::Tip(known, known ? dot(sub(eyes, at), rot(look, v3(0, 1, 0))) : 0, pat.HeadTopUp())));
}

bool CompanionState::NoseHand(int i, bool found, bool faked, V3 grip, V3 along, bool gripDown) {
  auto& n = nose;
  bool trig = false;
  if (found && !faked) {
    trig = PlayerInput::Trigger(i);
  }
  bool down = gripDown || trig, pressed = down && !n.downWas[i];
  n.downWas[i] = down;
  if (world.context != GameContext::Menu || (!down && !n.on[i] && n.with != i)) n.mine[i] = false;
  if (n.mine[i] && !faked) MenuLaser::BlockClicks(i);
  if (world.context != GameContext::Menu || !found) {
    if (n.with == i) NoseLetGo("controller lost");
    return n.on[i] = false;
  }
  Q look;
  V3 tip = NoseTip(look), fwd = rot(look, v3(0, 0, 1));
  if (n.with == i) {
    n.off = rot(inv(gaze.BodyRotation()), sub(grip, n.from));
    n.grip = grip, n.along = along;
    if (!n.pinch.Held()) n.with = -1;
    else if (!down) NoseLetGo("let go");
    else if (len(n.off) > NP::kSlip) NoseLetGo("hand slipped off");
    return true;
  }
  float d = NP::Distance(grip, along, tip, fwd);
  bool was = n.on[i];
  n.on[i] = d < (was ? NP::kOff : NP::kOn);
  if (!n.on[i]) {
    if (pressed && d < 0.12f) ((void)0);
    return false;
  }
  n.grip = grip, n.along = along;
  char const* why = NoseTaken();
  if (why) {
    if (pressed) ((void)0);
    return n.on[i] = false;
  }
  if (!down || pressed) n.mine[i] = true;
  if (!was) {
    if (!faked) HandHaptics::Tap(i, false);
  }
  if (!pressed) return true;
  if (motion.Lying()) {
    if (!faked) HandHaptics::Tap(i, true);
    Jolt(-9, 4);
    FaceMicro(MicroKind::BrowFlash, 1);
    Voice::Play(Voice::Sound::Snort);
    Nudge("a nose pinch");
    return true;
  }
  if (n.pinch.Guarding()) {
    HeadTilt(-3, Rng::Chance(0.5f) ? 9.0f : -9.0f, 0.8f);
    ShakeHead(0.7f);
    FaceMicro(MicroKind::Frown, 1);
    if (n.hint < 0) n.hint = 3, Say("nope~!");
    return true;
  }
  if (n.pinch.Held()) return true;
  n.with = i, n.fake = faked, n.from = grip, n.off = v3(0, 0, 0);
  NP::Feeling f;
  f.fond = mood.affection, f.valence = mood.valence, f.mischief = mood.mischief, f.shy = CurrentPersonality().shyness, f.pranks = CurrentPersonality().pranks;
  V3 sh;
  float arm;
  f.nearYou = FacesPlayer() && body->ShoulderPosition(true, sh) && body->ArmReach(true, arm) &&
              len(sub(lastPlayerHead, sh)) < arm + NP::kStop + 0.02f && len(flat(sub(lastPlayerHead, tip))) > 0.20f;
  V3 right = rot(gaze.BodyRotation(), v3(1, 0, 0));
  float side = dot(sub(grip, tip), right);
  bool rh = std::abs(side) > 0.03f ? side > 0 : Rng::Chance(0.5f);
  if (HandProps::Active() != HandProps::Kind::None) brain.Abort(*this);
  n.pinch.Seed((uint32_t)Rng::Range(0.0f, 1e6f));
  n.who = Characters::For(body->Model() ? face.ModelKey() : "");
  n.pinch.Start(n.who.manner, f, rh);
  mood.On(Feel::NosePinched, personality);
  Nudge("a nose pinch");
  return true;
}

void CompanionState::NoseLetGo(char const* why) {
  if (nose.with < 0) return;
  float t = nose.pinch.t;
  bool held = nose.pinch.Held();
  if (held) nose.pinch.LetGo();
  if (!nose.fake) HandHaptics::Release(nose.with, false);
  nose.with = -1;
  if (held) ((void)0);
}

void CompanionState::UpdateNose(float dt, V3 playerHead) {
  auto& n = nose;
  auto& p = n.pinch;
  n.hint -= dt;
  bool busy = p.Busy();
  char const* stop = !busy && !p.Guarding() ? nullptr
                     : world.context != GameContext::Menu ? "not in the menu"
                     : holdingWith >= 0 || pendingHold >= 0 ? "holding hands"
                     : patWith >= 0                       ? "a pat"
                     : HighFive::ArmBusy()                ? "a high five"
                     : HandOver::HasPending() || HandOver::ArmBusy() ? "a saber hand-over"
                     : GameHands::Taken() || Catch::Playing() ? "a game"
                     : motion.Lying()                     ? "lying down"
                                                          : nullptr;
  if (stop) {
    NoseLetGo(stop);
    p.Drop();
  }
  auto cue = p.Step(dt, n.with >= 0 ? n.off : v3(0, 0, 0));
  if (cue != NP::Cue::None) NoseCue(cue);
  auto const& o = p.Now();
  if (n.with >= 0 && !n.fake) HandHaptics::Squeeze(n.with, 0.18f + 0.30f * p.Pull());

  if (n.step > 0) {
    bool on = motion.Busy() && motion.CurrentPosture() == Posture::Standing && !motion.Lying();
    n.step = std::clamp(n.step + (on ? 7.0f : body->PlayFeetHome() ? -4.0f : 0.0f) * dt, 0.0f, 1.0f);
    if ((n.stepFor += dt) > 2.5f || SaberPlayDriver::Active()) n.step = 0;
    Body::PlayPose pose;
    pose.weight = n.step, pose.leaving = !on;
    body->ApplyPlayPose(pose, dt);
    if (n.step <= 0) n.stepFor = 0;
  }
  n.low = n.step <= 0 && o.crouch > 0.002f && motion.CurrentPosture() == Posture::Standing && !motion.Busy() && !SaberPlayDriver::Active();
  if (n.low) {
    Body::PlayPose pose;
    pose.weight = std::min(1.0f, o.crouch / 0.03f), pose.crouch = o.crouch;
    body->ApplyPlayPose(pose, dt);
  }
  if (o.bend > 0.1f) body->ApplyFullBow(o.bend, 0);
  if (std::abs(o.back) + std::abs(o.side) + std::abs(o.twist) + std::abs(o.lift) > 0.15f) {
    Body::StretchBack b;
    b.back = o.back, b.side = o.side, b.twist = o.twist, b.lift[0] = b.lift[1] = o.lift;
    b.hang = o.lift > 0.1f;
    body->ApplyStretchBack(b);
  }
  bool rh = p.handRight;
  float w = std::min(1.0f, o.swat + o.rub + o.guard + o.boop);
  if (w < 0.01f) return void(n.armW = 0);
  if (!busy && (SaberPlayDriver::ArmBusy() || waveTime >= 0 || patHeadLeft > 0 || pointFresh > 0 || movedHand[rh].now > 0.01f || holdOut[rh].now > 0.01f ||
                gameHands.fresh > 0 || no.t >= 0 || thumbTime >= 0 || beckonBackW > 0.01f || HandProps::Active() != HandProps::Kind::None || motion.Busy()))
    return void(n.armW = 0);
  n.armW = w;
  Q hr;
  NP::Her her;
  her.nose = NoseTip(hr);
  her.faceFwd = rot(hr, v3(0, 0, 1)), her.faceUp = rot(hr, v3(0, 1, 0)), her.faceRight = rot(hr, v3(1, 0, 0));
  her.right = rot(gaze.BodyRotation(), v3(1, 0, 0));
  V3 wrist, shoulder;
  Q frame;
  if (!body->HandFrame(rh, wrist, frame, her.palm)) her.palm = 0.07f;
  if (!body->FingerLength(rh, her.finger)) her.finger = 2 * her.palm;
  if (float reach; body->ArmReach(rh, reach)) her.arm = std::max(0.2f, reach - her.palm);
  if (!body->ShoulderPosition(rh, shoulder)) return void(n.armW = 0);
  auto to = NP::ArmFor(o, her, n.grip, n.along, shoulder, playerHead, rh, w);
  body->ApplyReachBent(rh, to.wrist, to.elbow, w);
  body->FacePalm(rh, to.palm, to.fingers, w);
  body->OpenHand(rh, std::max({o.swat, o.rub, o.guard}), o.rub > o.swat ? 0.55f : o.swat > o.guard ? 0.2f : 0.35f);
  if (o.boop > 0.01f) body->HandShape(rh, Rps::CountShape(1), o.boop);
}

void CompanionState::NoseCue(NP::Cue cue) {
  using C = NP::Cue;
  using S = Voice::Sound;
  auto& p = nose.pinch;
  bool dry = nose.who.manner == Characters::Manner::Dry;
  auto say = [&](Words const& w, int& last) { Say(w.k[dry][(int)nose.who.style][p.Differ(last, 3)]); };
  static int lastStart = -1, lastPuff = -1, lastFree = -1, lastGiggle = -1, lastPout = -1, lastSulk = -1, lastLean = -1, lastBoop = -1;
  switch (cue) {
    case C::Start:
      LookAtPlayer(5);
      if (dry) {
        Face(Expression::HalfLidded, 0.55f, 5);
        FaceMicro(MicroKind::BrowFlash, 0.8f);
      } else if (p.Eyes() == 1) {
        Face(Expression::Scared, 0.59f, 5);
      } else {
        Face(Expression::Scrunch, 1, 5);
      }
      break;
    case C::Muffled:
      if (dry) PlayOne({S::NosePinch, S::Hm, S::Sigh});
      else PlayOne({S::NosePinch, S::Effort, S::Hm});
      if (dry) {
        FacePart(FaceChannel::Brows, Expression::Disgusted, 0.8f, 3);
        say(kMuffled, lastStart);
      } else {
        Face(Expression::Scrunch, 1, 5);
        say(kMuffled, lastStart);
      }
      break;
    case C::Puff:
      if (dry) {
        Face(Expression::Disgusted, 0.75f, 4);
      } else {
        Face(Expression::Pout, 1, 4);
        if (p.Differ(lastPuff, 2)) FacePart(FaceChannel::Eyes, Expression::Scrunch, 1, 1.2f);
        else FaceMicro(MicroKind::Frown, 1);
      }
      break;
    case C::HandUp:
      if (!dry) FaceMicro(MicroKind::Squint, 1);
      break;
    case C::WindUp:
      Face(dry ? Expression::Disgusted : Expression::Scrunch, 1, 1.2f);
      break;
    case C::BreakFree: {
      PlayOne({S::NoseFree, S::Ouch, S::Gasp});
      Face(dry ? Expression::Angry : Expression::Scrunch, dry ? 0.6f : 1.0f, 0.8f);
      say(kFreed, lastFree);
      V3 back = rot(gaze.BodyRotation(), v3(0, 0, -1)), at = self->get_position();
      V3 to = add(at, mul(norm(flat(back)), dry ? 0.14f : Rng::Range(0.18f, 0.27f)));
      if (motion.CurrentPosture() == Posture::Standing && !motion.Busy() && !FloorSit::Active() && SeatSpace::Clear(motion.Seats(), to) > SeatSpace::kStand)
        StepToSpot(to, Yaw(), 0.4f, 0.75f), nose.step = std::max(nose.step, 0.01f);
      break;
    }
    case C::Giggle:
      PlayOne({S::NoseGiggle, S::Giggle, S::Laugh});
      Face(dry ? Expression::Smug : Rng::Chance(CurrentPersonality().shyness) ? Expression::Shy : Expression::Joy, dry ? 0.8f : 0.9f, 3.2f);
      say(kGiggle, lastGiggle);
      LookAtPlayer(3);
      break;
    case C::Pout:
      PlayOne({S::Pout});
      Face(dry ? Expression::HalfLidded : Expression::Pout, dry ? 0.55f : 1.0f, 3);
      say(kPout, lastPout);
      LookAtPlayer(2.5f);
      break;
    case C::Sulk: {
      PlayOne({S::NoseSulk, S::Pout, S::Ouch});
      Face(dry ? Expression::Angry : Expression::Pout, 1, 6);
      if (!dry) FacePart(FaceChannel::Brows, Expression::Angry, 1, 5);
      say(kSulk, lastSulk);
      mood.On(Feel::NoseEnough, personality);
      break;
    }
    case C::LeanIn: {
      LookAtPlayer(3);
      Face(Expression::Joy, 0.8f, 2.5f);
      CloseEyes(1.3f);
      say(kAgain, lastLean);
      PlayOne({S::Hm, S::Giggle});
      break;
    }
    case C::BoopWind: {
      V3 root = self->get_position(), you = flat(sub(lastPlayerHead, root)), wrist;
      Q frame;
      float arm, palm, finger;
      p.boop = {};
      HeadPat::Her her;
      if (len(you) > 0.05f && HeadPatHer(her, norm(you)) && body->ArmReach(p.handRight, arm) && body->HandFrame(p.handRight, wrist, frame, palm)) {
        if (!body->FingerLength(p.handRight, finger)) finger = 2 * palm;
        bool stands = motion.CurrentPosture() == Posture::Standing && !motion.Busy() && !FloorSit::Active();
        p.boop = NP::PlanBoop(her, p.handRight, lastPlayerHead.y - root.y, len(you), finger, std::max(0.2f, arm - palm), stands);
      }
      LookAtPlayer(3);
      Face(Expression::Smug, 1, 1.5f);
      break;
    }
    case C::Boop: {
      PlayOne({S::Boop, S::Giggle, S::Laugh});
      Face(dry ? Expression::Smug : Expression::Joy, 1, 2.5f);
      say(kBoop, lastBoop);
      HandHaptics::Tap(0, false), HandHaptics::Tap(1, false);
      break;
    }
    case C::Done:
    case C::None:
      break;
  }
}

}
