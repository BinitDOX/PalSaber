#include <algorithm>
#include <cmath>
#include <deque>
#include <utility>
#include <vector>

#include "Brain/Intention.hpp"
#include "Npc/Tips.hpp"
#include "Brain/Personality.hpp"
#include "Config.hpp"
#include "Core/Song.hpp"
#include "Npc/BusyParts.hpp"
#include "Npc/HandProps.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/NodShake.hpp"
#include "Npc/Content.hpp"
#include "Npc/PhotoWho.hpp"
#include "Npc/Photos.hpp"
#include "Npc/ShowWish.hpp"
#include "Npc/SitPose.hpp"
#include "Npc/SongShots.hpp"
#include "Npc/Video.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
using HandProps::Hold;
using HandProps::Kind;
constexpr float kInPocketOut = 0.60f, kInPocketIn = 0.80f;
constexpr float kAnswer = 11;
constexpr float kRegret = 2.8f;
constexpr float kLendFor = 80;

float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }
float lastPicture = -1e9f;
int shownId = 0;
std::deque<int> oldShown;
ShowWish showWish;

void ThinkOfShowing(Actor const& a) {
  auto const& w = a.Now();
  bool around = w.beingWatched || w.sinceLookedAt < 90;
  int undecided = Photos::Store().Undecided(), old = (int)Photos::Store().Old().size();
  if (!showWish.Update(Now(), w.context == GameContext::Menu, around, undecided, old)) return;
  auto r = showWish.Last();
  if (undecided || r.came != ShowWish::Kind::None)
    ((void)0);
}

bool PhoneReady(Actor const& a) {
  return HandProps::Available(Kind::Phone) && a.HasAnim("Phone_Out") && a.HasAnim("Phone_Loop") && a.HasAnim("Phone_In");
}
bool CanSitWithPhone(Actor const& a) {
  return a.Now().posture == Posture::Seated && a.HasAnim("Phone_Sit_Out") && a.HasAnim("Phone_Sit_Loop") && a.HasAnim("Phone_Sit_In") &&
         a.HasAnim("Sitting_Idle_Loop");
}
V3 You() {
  V3 at, fwd;
  Photos::YourHead(at, fwd);
  return add(at, v3(0, -0.3f, 0));
}
float YawTo(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }
template <size_t N>
char const* Pick(char const* const (&lines)[N]) {
  static int last = -1;
  int i = Rng::RangeInt(0, (int)N - 1);
  if (i == last) i = (i + 1) % (int)N;
  return lines[last = i];
}

class Phone : public Intention {
 public:
  char const* Id() const override {
    switch (phase) {
      case Phase::Aim: return "take-photo";
      case Phase::Go: case Phase::Show: case Phase::Told: return "show-photo";
      case Phase::Lent: return "lend-phone";
      default: return "phone";
    }
  }
  float Utility(Actor const& a) const override {
    ThinkOfShowing(a);
    if (a.Now().context != GameContext::Menu || a.Now().busyMoving || a.Lying()) return 0;
    if (!PhoneReady(a) || HandProps::HandsBusy()) return 0;
    if (showWish.Due(Now()) != ShowWish::Kind::None || carried != Photos::Wish::None) return 3;
    if ((a.Now().posture != Posture::Standing && !CanSitWithPhone(a)) || Now() - lastOut < 150) return 0;
    auto& m = a.Feel();
    return 0.05f + 0.25f * m.boredom * (1 - m.arousal) + (a.Now().sinceLookedAt > 30 ? 0.08f : 0);
  }
  void Begin(Actor& a) override {
    phase = Phase::Done;
    calledAway = false;
    if (!PhoneReady(a) || a.Now().context != GameContext::Menu || a.Moving() || a.Lying()) return;
    seated = a.Now().posture != Posture::Standing && CanSitWithPhone(a) && showWish.Due(Now()) == ShowWish::Kind::None &&
             carried == Photos::Wish::None;
    if (a.Now().posture != Posture::Standing && !seated) {
      a.StandUp();
      phase = Phase::Rise;
      t = 0;
      step = "getting up with the phone";
      return;
    }
    TakeOut(a);
  }
  void TakeOut(Actor& a) {
    HandProps::Reserve(Kind::Phone);
    a.Loop(Clip('l'), 0.25f);
    a.Once(Clip('o'), 0.25f);
    phase = Phase::Out;
    t = 0;
    left = Rng::Range(12, 30);
    glance = Rng::Range(5, 11);
    smile = Rng::Range(3, 12);
    glancing = 0;
    nudges = a.Now().nudges;
    step = "taking out the phone";
    Plan(a);
  }
  Status Tick(Actor& a, float dt) override {
    float was = t;
    t += dt;
    if (phase == Phase::Rise) {
      if (a.Now().context != GameContext::Menu || t > 8) return carried = Photos::Wish::None, Status::Done;
      if (t > 0.3f && !a.Moving() && a.Now().posture == Posture::Standing) TakeOut(a);
      return Status::Running;
    }
    bool inHand = phase != Phase::Out && phase != Phase::In && phase != Phase::Done;
    if ((phase == Phase::Out || inHand) && HandProps::Active() != Kind::Phone) return Status::Done;
    if (inHand && a.Now().context != GameContext::Menu) {
      HandProps::Drop();
      return Status::Done;
    }
    if (seated) SitPose::Hold();
    if (calledAway && inHand) {
      calledAway = false;
      if (phase == Phase::Go) {
        a.StopHere();
        if (!old) shownId = 0;
        else if (!oldShown.empty()) oldShown.pop_back();
      }
      return PutAway(a);
    }
    if (inHand && phase != Phase::Aim) Photos::Offer();
    if (inHand && phase != Phase::Lent && Photos::Holder() >= 0) BeginLent(a);
    switch (phase) {
      case Phase::Out:
        if (was < kInPocketOut && t >= kInPocketOut) HandProps::Show(Kind::Phone);
        if (a.OnceDone()) {
          phase = Phase::Look;
          t = 0;
          step = "on the phone";
        }
        if (t > 0.9f) Read(a);
        return Status::Running;
      case Phase::Look: return TickLook(a, dt);
      case Phase::Aim: return TickAim(a);
      case Phase::Go: return TickGo(a);
      case Phase::Show: return TickShow(a, dt);
      case Phase::Told: return TickTold(a, dt);
      case Phase::Lent: return TickLent(a, dt);
      case Phase::In:
        if (was < kInPocketIn && t >= kInPocketIn) HandProps::PutAway();
        if (!a.OnceDone()) return Status::Running;
        phase = Phase::Done;
        return Status::Done;
      case Phase::Rise: case Phase::Done: break;
    }
    return Status::Done;
  }
  void End(Actor& a) override {
    if (phase == Phase::Lent) MenuLaser::GiveBackPointers();
    if (!handingOff) showWish.Missed(Now());
    handingOff = false;
    lastOut = Now();
    Photos::TakeBack();
    Photos::Store().Pin(0);
    Photos::Close();
    if (HandProps::Active() == Kind::Phone) HandProps::Drop();
    if (phase != Phase::Done && !a.Moving() && (a.Now().posture == Posture::Standing || seated)) a.Loop(Rest(), 0.3f);
    phase = Phase::Done;
    seated = false;
  }
  bool Interruptible() const override { return phase == Phase::Done; }
  LeaveIt ForYou(Actor const&) const override {
    if (phase == Phase::Done || phase == Phase::Rise) return LeaveIt::Now;
    if (phase == Phase::Lent || Photos::Holder() >= 0) return LeaveIt::Busy;
    return LeaveIt::Soon;
  }
  void WrapUp(Actor&) override { calledAway = true; }
  float Cooldown() const override { return 0; }

 private:
  enum class Phase { Rise, Out, Look, Aim, Go, Show, Told, Lent, In, Done };
  char const* Clip(char part) const {
    switch (part) {
      case 'o': return seated ? "Phone_Sit_Out" : "Phone_Out";
      case 'i': return seated ? "Phone_Sit_In" : "Phone_In";
      default: return seated ? "Phone_Sit_Loop" : "Phone_Loop";
    }
  }
  char const* Rest() const { return seated ? "Sitting_Idle_Loop" : "Idle_Loop"; }

  void Plan(Actor& a) {
    auto wish = carried != Photos::Wish::None ? std::exchange(carried, Photos::Wish::None) : Photos::TakeWish();
    if (seated && (wish == Photos::Wish::Show || wish == Photos::Wish::Old)) {
      carried = wish;
      takeAt = 1e9f, showAt = 0;
      return;
    }
    auto const& m = a.Feel();
    takeAt = showAt = 1e9f;
    inARow = 0;
    browse = Rng::Range(1.5f, 4);
    if (wish == Photos::Wish::Take) takeAt = 1.5f;
    else if (wish == Photos::Wish::Show || wish == Photos::Wish::Old) showAt = 1.5f, showOld = wish == Photos::Wish::Old;
    else if (WantsToShow()) return;
    else {
      if (Photos::CanTake() && Now() - lastPicture > 240 && Rng::Chance(0.25f + 0.2f * m.affection + 0.15f * m.mischief)) takeAt = Rng::Range(3, 9);
      if (takeAt < 1e8f) left += 6;
    }
  }
  bool WantsToShow() {
    auto due = showWish.Due(Now());
    if (due == ShowWish::Kind::None) return false;
    showOld = due == ShowWish::Kind::Old;
    showAt = Rng::Range(2, 4.5f);
    left = std::max(left, showAt + 2);
    return true;
  }

  Status TickLook(Actor& a, float dt) {
    left -= dt, takeAt -= dt, showAt -= dt;
    ThinkOfShowing(a);
    if (showAt > 1e8f) WantsToShow();
    bool you = a.Now().nudges != nudges;
    if (left <= 0 || you) {
      if (you) {
        a.LookAtPlayer(3);
        a.Face(Expression::Surprised, 0.4f, 0.8f);
      }
      return PutAway(a);
    }
    if (seated && showAt < 1e8f) return handingOff = true, PutAway(a);
    if (takeAt <= 0) {
      takeAt = 1e9f;
      float d = len(flat(sub(a.PlayerHead(), a.Position())));
      if (Photos::CanTake() && d > 0.7f && d < 4.5f && (!seated || a.FacesPlayer())) return BeginAim(a);
    }
    if (showAt <= 0) {
      showAt = 1e9f;
      if (int id = showOld ? OldToShow() : ToShow()) return BeginGo(a, id, showOld);
      showWish.Missed(Now());
    }
    if ((browse -= dt) <= 0) {
      browse = Rng::Range(2.2f, 5.5f);
      Swipe();
    }
    if ((smile -= dt) <= 0) {
      smile = Rng::Range(8, 18);
      if (Rng::Chance(0.6f)) a.Face(Rng::Chance(0.75f) ? Expression::Joy : Expression::Surprised, 0.5f, 2);
      if (Rng::Chance(0.25f)) a.Say("hehe");
    }
    if ((glance -= dt) <= 0) {
      glance = Rng::Range(6, 14);
      glancing = Rng::Range(0.9f, 1.8f);
      a.LookAtPlayer(glancing);
    }
    if ((glancing -= dt) <= 0) Read(a);
    return Status::Running;
  }
  static void Swipe() {
    auto all = Photos::Store().List();
    if (all.empty()) return;
    int n = (int)all.size(), at = n;
    for (int i = 0; i < n; i++)
      if (all[i].id == Photos::Opened()) at = i;
    at = Rng::Chance(0.15f) ? Rng::RangeInt(0, n - 1) : (at + n - 1) % n;
    Photos::Open(all[at].id);
  }
  static int ToShow() {
    int best = 0, again = 0;
    for (auto& i : Photos::Store().List()) {
      if (i.kept) continue;
      if (i.id == shownId) again = i.id;
      else if (!best || best != Photos::Opened()) best = i.id;
    }
    return best ? best : again;
  }
  static int OldToShow() {
    auto all = Photos::Store().Old();
    if (all.empty()) return 0;
    while (oldShown.size() > std::min<size_t>(6, all.size() - 1)) oldShown.pop_front();
    std::erase_if(all, [](int id) { return std::find(oldShown.begin(), oldShown.end(), id) != oldShown.end(); });
    return all.empty() ? 0 : all[Rng::RangeInt(0, (int)all.size() - 1)];
  }
  Status PutAway(Actor& a) {
    a.Loop(Rest(), 0.25f);
    a.Once(Clip('i'), 0.25f);
    phase = Phase::In;
    t = 0;
    step = "putting the phone away";
    return Status::Running;
  }
  Status BackToLook(Actor& a, float more) {
    a.Loop(Clip('l'), 0.4f);
    phase = Phase::Look;
    t = 0;
    left = std::max(more, showAt < 1e8f ? showAt + 2 : 0);
    browse = std::max(browse, 2.5f);
    nudges = a.Now().nudges;
    step = "on the phone";
    return Status::Running;
  }

  Status BeginAim(Actor& a) {
    phase = Phase::Aim;
    t = 0;
    shot = false;
    a.Loop(Rest(), 0.35f);
    if (!seated && !a.FacesPlayer()) a.WalkTo(a.Position(), YawTo(a.Position(), a.PlayerHead()));
    if (Rng::Chance(0.5f)) {
      static char const* const lines[] = {"hold still~", "say cheese!", "don't look..."};
      a.Say(Pick(lines));
    }
    step = "taking a picture of player";
    return Status::Running;
  }
  Status TickAim(Actor& a) {
    if (a.Moving()) return t = 0, Status::Running;
    if (t < (shot ? 0.5f : 4.0f)) HandProps::HoldPhone(Hold::Aim, You());
    a.LookAtPlayer(0.3f);
    if (!shot && t > 1.1f) {
      if (!Photos::Shoot()) {
        return BackToLook(a, 5);
      }
      shot = true;
      t = 0;
      lastPicture = Now();
      a.Face(Rng::Chance(0.5f) ? Expression::Joy : Expression::Smug, 0.6f, 2);
      return Status::Running;
    }
    if (!shot || t < 0.6f) return Status::Running;
    if (showWish.Due(Now()) == ShowWish::Kind::None) showWish.Roll(Now(), Photos::Store().Undecided(), 0);
    std::string const& who = getPluginConfig().Character.GetValue();
    PhotoWho::Said forLine;
    if (Rng::Chance(0.15f)) {
      auto installed = Content::Characters();
      forLine = PhotoWho::ForLine(PhotoWho::OtherKnown(Photos::Store().Tags(), who, installed), who, installed, Rng::RangeInt(0, 99));
    }
    if (!forLine.empty()) a.SayWithSound(forLine.text, (int)forLine.sound), ((void)0);
    else if (Rng::Chance(0.4f)) a.Say("hehe");
    return BackToLook(a, Rng::Range(6, 10));
  }

  Status BeginGo(Actor& a, int id, bool isOld) {
    phase = Phase::Go;
    t = 0;
    gone = false;
    showing = id, old = isOld;
    if (old) oldShown.push_back(id);
    else shownId = id;
    Photos::Store().Pin(id);
    Photos::Open(id);
    V3 you = flat(a.PlayerHead()), d = flat(sub(a.Position(), you));
    float dist = len(d);
    d = dist > 0.1f ? norm(d) : v3(1, 0, 0.3f);
    if (dist > 1.0f || dist < 0.65f) a.WalkTo(add(you, mul(d, 0.8f)), YawTo(d, v3(0, 0, 0)));
    else if (!a.FacesPlayer()) a.WalkTo(a.Position(), YawTo(d, v3(0, 0, 0)));
    a.LookAtPlayer(2);
    a.Face(Expression::Joy, 0.6f, 2.5f);
    static char const* const lines[] = {"hey, look at this one~", "look, look!", "is this you? hehe"};
    static char const* const olds[] = {"remember this one?", "look what I found!", "aww, look, an old one~"};
    static char const* const more[] = {"and this one?", "wait, one more~", "ooh, and this!"};
    std::string const& now = getPluginConfig().Character.GetValue();
    auto tag = Photos::Store().Who(id);
    auto whose = PhotoWho::Of(tag, now);
    bool other = whose == PhotoWho::Whose::Other || whose == PhotoWho::Whose::OtherWithYou;
    PhotoWho::Said line;
    if (other || (old && whose == PhotoWho::Whose::Unknown))
      line = PhotoWho::Line(tag, now, Content::Characters(), other && Rng::Chance(PhotoWho::kChance), Rng::RangeInt(0, 99));
    else line.text = line.voice = old ? Pick(olds) : inARow > 0 ? Pick(more) : Pick(lines);
    line.sound != PhotoWho::S::Count ? a.SayWithSound(line.text, (int)line.sound) : a.Say(line.text);
    step = "coming to show a picture";
    return Status::Running;
  }
  Status TickGo(Actor& a) {
    if (a.Moving() && t < 14) return Status::Running;
    seen = false;
    if (len(flat(sub(a.PlayerHead(), a.Position()))) > 1.5f) {
      a.Loop("Idle_Loop", 0.3f);
      return PutAway(a);
    }
    phase = Phase::Show;
    t = 0;
    head.Reset();
    noteAt = -9;
    a.Loop("Idle_Loop", 0.3f);
    step = "showing a picture";
    return Status::Running;
  }
  Status TickShow(Actor& a, float dt) {
    if (!Photos::Store().Has(showing)) return PutAway(a);
    if (Photos::Opened() != showing) {
      Photos::Open(showing);
      if (t > 4) return ((void)0), Leave(a);
      head.Reset();
      return HandProps::HoldPhone(Hold::Show, a.PlayerHead()), Status::Running;
    }
    if (!seen) {
      seen = true;
      showWish.Shown(Now(), old);
    }
    V3 at, fwd;
    Photos::YourHead(at, fwd);
    HandProps::HoldPhone(Hold::Show, at);
    if (std::fmod(t, 4.5f) < 1.2f && t > 2) Read(a);
    else a.LookAtPlayer(0.4f);
    if (old) return TickOld(a, at, fwd, dt);
    if (t > 3.5f && t - dt <= 3.5f) {
      static char const* const lines[] = {"shall I keep it?", "what do you think?", "good one?"};
      a.Say(Pick(lines));
      a.HeadTilt(0, Rng::Chance(0.5f) ? 9.0f : -9.0f, 1.6f);
    }
    auto answer = t > 0.9f ? Answer(at, fwd, dt) : NodShake::Answer::None;
    if (answer == NodShake::Answer::Yes) return Keep(a);
    if (answer == NodShake::Answer::No) {
      phase = Phase::Told;
      t = 0;
      head.Reset();
      a.Face(Expression::Surprised, 0.5f, 1.2f);
      a.Say("no? delete it?");
      return Status::Running;
    }
    float d = len(flat(sub(at, a.Position())));
    if (t < kAnswer + Tips::ExtraWaitFor("ask:keep-photo") && d < 1.8f) return Status::Running;
    a.Face(Expression::Relaxed, 0.4f, 2);
    a.Say("okay, later~");
    showWish.Unanswered(Now());
    return Leave(a);
  }
  Status TickOld(Actor& a, V3 at, V3 fwd, float dt) {
    auto answer = t > 0.9f ? Answer(at, fwd, dt) : NodShake::Answer::None;
    if (answer == NodShake::Answer::None) {
      if (t < 7 && len(flat(sub(at, a.Position()))) < 1.8f) return Status::Running;
      a.Face(Expression::Relaxed, 0.5f, 2);
      a.Say("hehe~");
      return Leave(a);
    }
    bool yes = answer == NodShake::Answer::Yes;
    static char const* const fond[] = {"me too~", "that was fun!", "we should make more"};
    static char const* const no[] = {"haha, no? I like it!", "too late, it's mine~", "hehe, you look funny there"};
    a.Face(yes ? Expression::Joy : Expression::Smug, 0.8f, 2.5f);
    a.Say(yes ? Pick(fond) : Pick(no));
    auto& m = a.Feel();
    if (yes) m.valence = clamp01(m.valence + 0.03f), m.affection = clamp01(m.affection + 0.003f);
    phase = Phase::Told;
    gone = true;
    t = 0;
    return Status::Running;
  }
  Status TickTold(Actor& a, float dt) {
    V3 at, fwd;
    Photos::YourHead(at, fwd);
    HandProps::HoldPhone(Hold::Show, at);
    a.LookAtPlayer(0.4f);
    if (!gone) {
      if (Answer(at, fwd, dt) == NodShake::Answer::Yes) return Keep(a);
      if (t < kRegret) return Status::Running;
      gone = true;
      t = 0;
      if (Photos::Opened() != showing || !Photos::Store().Delete(showing)) return Leave(a);
      Photos::Show(Photos::Mark::Deleted);
      auto& m = a.Feel();
      if (Rng::Chance(std::clamp(0.2f + 0.6f * m.valence + 0.2f * m.mischief, 0.0f, 0.85f))) {
        a.Face(Expression::Joy, 0.7f, 2.2f);
        static char const* const lines[] = {"haha, okay, gone!", "haha, it was a bit silly", "hehe, we'll make a better one"};
        a.Say(Pick(lines));
      } else {
        a.Face(Expression::Angry, 0.35f, 2.2f);
        static char const* const lines[] = {"mou... I liked it", "hmph. gone", "aww... okay"};
        a.Say(Pick(lines));
        m.valence = clamp01(m.valence - 0.02f);
      }
      return Status::Running;
    }
    if (t < 1.6f) return Status::Running;
    if (!old && ++inARow < 3 && Rng::Chance(ShowWish::Chance(Photos::Store().Undecided())))
      if (int id = ToShow()) return BeginGo(a, id, false);
    return Leave(a);
  }
  Status Keep(Actor& a) {
    Photos::Store().Keep(showing);
    Photos::Show(Photos::Mark::Kept);
    a.Face(Expression::Joy, 0.9f, 3);
    a.FaceMicro(MicroKind::BrowFlash, 1);
    static char const* const lines[] = {"yay! I'm keeping it", "hehe, it's a good one", "nice~ saved!"};
    a.Say(Pick(lines));
    a.HeadTilt(0, Rng::Chance(0.5f) ? 10.0f : -10.0f, 1.5f);
    auto& m = a.Feel();
    m.valence = clamp01(m.valence + 0.05f), m.affection = clamp01(m.affection + 0.006f);
    phase = Phase::Told;
    gone = true;
    t = -0.4f;
    return Status::Running;
  }
  Status Leave(Actor& a) {
    gone = false;
    Photos::Store().Pin(0);
    return BackToLook(a, Rng::Range(3, 6));
  }
  NodShake::Answer Answer(V3 at, V3 fwd, float dt) {
    V3 phone;
    if (!HandProps::PhonePosition(phone)) return NodShake::Answer::None;
    auto answer = head.Update(fwd, sub(phone, at), dt);
    if (!head.Note().empty() && t - noteAt > 2) noteAt = t, ((void)0);
    if (answer != NodShake::Answer::None) Tips::Hook(answer == NodShake::Answer::Yes ? "answer:yes" : "answer:no");
    return answer;
  }

  void BeginLent(Actor& a) {
    Photos::Store().Pin(0);
    gone = false;
    phase = Phase::Lent;
    t = 0;
    poseLeft = 0.6f, shots = 0, askedFor = landed = v3(0, -9, 0), sent = false;
    wasSelfie = false;
    if (!a.Moving()) a.Loop(Rest(), 0.35f);
    a.Face(Expression::Surprised, 0.5f, 1);
    static char const* const lines[] = {"ooh, a picture of me?", "okay, make me look good!", "wait, let me pose~"};
    a.Say(Pick(lines));
    step = "posing for a photo";
  }
  Status TickLent(Actor& a, float dt) {
    if (Photos::Holder() < 0) {
      MenuLaser::GiveBackPointers();
      a.LookAtPlayer(2);
      a.Face(Expression::Joy, 0.8f, 2.5f);
      if (shots > 0) {
        Photos::Open(Photos::LastTaken());
        static char const* const lines[] = {"let me see! ooh~", "hehe, show me!", "thanks~"};
        a.Say(Pick(lines));
      }
      return BackToLook(a, Rng::Range(6, 10));
    }
    MenuLaser::TakePointers();
    V3 phone;
    HandProps::PhonePosition(phone);
    a.LookAt(phone, 0.3f);
    if (Photos::Full()) a.Say("it's full! we have to delete some first"), a.Face(Expression::Surprised, 0.6f, 1.5f);
    bool selfie = Photos::Selfie();
    if (selfie != wasSelfie) {
      wasSelfie = selfie;
      poseLeft = std::min(poseLeft, 0.3f);
      if (selfie) a.Say("a selfie! wait for me~");
    }
    if (selfie && !seated && !a.Moving() && (settle -= dt) <= 0) {
      settle = 1.2f;
      V3 at, fwd;
      Photos::YourHead(at, fwd);
      V3 away = flat(sub(at, phone));
      away = len(away) > 0.1f ? norm(away) : mul(norm(flat(fwd)), -1);
      V3 side = v3(away.z, 0, -away.x), d = flat(sub(a.Position(), at));
      float s = dot(d, side) >= 0 ? 1.0f : -1.0f;
      V3 spot = add(flat(at), add(mul(away, 0.22f), mul(side, 0.46f * s)));
      if (sent) landed = a.Position(), sent = false;
      if (len(flat(sub(spot, a.Position()))) > 0.35f && (len(flat(sub(spot, askedFor))) > 0.15f || len(flat(sub(landed, a.Position()))) > 0.15f))
        a.WalkTo(spot, YawTo(spot, phone)), askedFor = spot, sent = true;
    }
    bool snap = Photos::Shots() != shots;
    shots = Photos::Shots();
    if (a.Moving()) return Status::Running;
    if ((poseLeft -= dt) <= 0 || snap) NextPose(a);
    HandProps::Pose(pose, phone);
    if (t > kLendFor) {
      a.Say("okay, can I have it back~?");
      Photos::TakeBack();
    }
    return Status::Running;
  }
  void NextPose(Actor& a) {
    auto const& m = a.Feel();
    auto const& p = CurrentPersonality();
    float shy = p.shyness, w[HandProps::kPoses] = {0.5f + 0.5f * m.affection, 0.8f, 0.2f + 0.9f * m.arousal * m.valence, 0.15f + 1.2f * shy,
                                                   0.2f + 0.6f * m.mischief, 0.3f + 0.4f * m.mischief};
    w[pose] = 0;
    float sum = 0;
    for (float x : w) sum += x;
    float r = Rng::Range(0.0f, sum);
    int k = 0;
    while (k < HandProps::kPoses - 1 && r >= w[k]) r -= w[k++];
    pose = k;
    poseLeft = Rng::Range(3.0f, 5.5f);
    Expression faces[] = {Expression::Joy, Expression::Joy, Expression::Joy, Expression::Shy, Expression::Smug, Rng::Chance(0.5f) ? Expression::Wink : Expression::Smug};
    a.Face(faces[pose], pose == 2 ? 1.0f : 0.75f, poseLeft + 0.5f);
    a.HeadTilt(0, pose == 4 ? 0.0f : (Rng::Chance(0.5f) ? 1.0f : -1.0f) * Rng::Range(5, 12), poseLeft);
    if (Rng::Chance(0.15f)) a.Say("hehe");
  }

  static void Read(Actor& a) {
    V3 at;
    if (HandProps::PhonePosition(at)) a.LookAt(at, 0.3f);
  }

  Phase phase = Phase::Done;
  float t = 0, left = 0, glance = 0, glancing = 0, smile = 0, browse = 3, takeAt = 0, showAt = 0;
  int nudges = 0;
  bool shot = false, gone = false, old = false, showOld = false, seen = false;
  int showing = 0, inARow = 0;
  static inline float lastOut = -1e9f;
  NodShake head;
  float noteAt = -9;
  int pose = 0, shots = 0;
  float poseLeft = 0, settle = 0;
  V3 askedFor{0, -9, 0}, landed{0, -9, 0};
  bool sent = false;
  bool wasSelfie = false;
  bool calledAway = false;
  bool seated = false;
  bool handingOff = false;
  static inline Photos::Wish carried = Photos::Wish::None;
};
PALSABER_INTENTION(Phone);

class PhotoInSong : public Intention {
 public:
  char const* Id() const override { return "photo-song"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Song || w.posture != Posture::Standing || w.busyMoving) return 0;
    if (!PhoneReady(a) || HandProps::HandsBusy() || HandProps::Active() != Kind::None || !Photos::CanTake()) return 0;
    auto s = Song::Current();
    if (!s.active || s.paused) return 0;
    if (s.length != length || s.time < lastTime - 1) NewMap(a, s);
    lastTime = s.time;
    if (s.time < from || s.time > s.length - 15 || Now() - lastPicture < 150) return 0;
    return busy.BusyWithin(s.time + 3 * s.songSpeed, s.time + 7.5f * s.songSpeed) ? 2.5f : 0;
  }
  void NewMap(Actor const& a, Song::Now const& s) const {
    length = s.length;
    missed = 0;
    busy.Plan([](float a, float b) { return Song::Density(a, b); }, s.length);
    auto const& m = a.Feel();
    float chance = std::clamp(0.25f + 0.2f * m.affection + 0.2f * m.mischief, 0.0f, 0.65f);
    bool will = SongShots::ForMap(Song::Which(), chance, Video::CanFilm()) == SongShots::Kind::Photo;
    from = will ? Rng::Range(6, std::max(7.0f, 0.5f * s.length)) : 1e9f;
    if (will && Song::TimeToNextNote(s.time) > 1.2f * s.songSpeed) Photos::WarmUpScenery(add(a.Position(), v3(0, 1.35f, 0)));
    if (will) ((void)0);
    else ((void)0);
  }
  void Begin(Actor& a) override {
    phase = Phase::Done;
    if (!PhoneReady(a) || a.Now().context != GameContext::Song || a.Now().posture != Posture::Standing || a.Moving()) return;
    HandProps::Reserve(Kind::Phone);
    a.Loop("Idle_Loop", 0.25f);
    a.Once("Phone_Out", 0.25f);
    phase = Phase::Out;
    t = waited = 0;
    shot = false;
    from = 1e9f;
    step = "taking out the phone";
  }
  Status Tick(Actor& a, float dt) override {
    float was = t;
    t += dt;
    if (phase != Phase::In && phase != Phase::Done && HandProps::Active() != Kind::Phone) return Status::Done;
    switch (phase) {
      case Phase::Out:
        if (was < kInPocketOut && t >= kInPocketOut) HandProps::Show(Kind::Phone);
        if (t > 1.0f) HandProps::HoldPhone(Hold::Aim, You());
        if (!a.OnceDone()) return Status::Running;
        phase = Phase::Aim;
        t = 0;
        step = "taking a picture of player";
        return Status::Running;
      case Phase::Aim: {
        auto const& w = a.Now();
        HandProps::HoldPhone(Hold::Aim, You());
        a.LookAtPlayer(0.4f);
        if (shot) {
          if (t < 0.5f) return Status::Running;
          return PutAway(a);
        }
        auto s = Song::Current();
        bool now = busy.Busy(s.time);
        if (now) waited += dt;
        float gap = BusyParts::Gap(waited);
        if (t > 0.6f && now && Photos::QuietFor(gap) && Photos::Shoot()) {
          shot = true;
          t = 0;
          lastPicture = Now();
          a.Face(Expression::Joy, 0.6f, 2.5f);
        } else if (t > 9 || w.context != GameContext::Song) {
          from = ++missed < 2 ? s.time + 20 : 1e9f;
          return PutAway(a);
        }
        return Status::Running;
      }
      case Phase::In:
        if (was < kInPocketIn && t >= kInPocketIn) HandProps::PutAway();
        if (!a.OnceDone()) return Status::Running;
        phase = Phase::Done;
        return Status::Done;
      case Phase::Done: break;
    }
    return Status::Done;
  }
  void End(Actor& a) override {
    if (HandProps::Active() == Kind::Phone) HandProps::Drop();
    Photos::Close();
    phase = Phase::Done;
  }
  bool Interruptible() const override { return phase == Phase::Done; }
  float Cooldown() const override { return 5; }

 private:
  enum class Phase { Out, Aim, In, Done };
  Status PutAway(Actor& a) {
    a.Once("Phone_In", 0.3f);
    phase = Phase::In;
    t = 0;
    step = "putting the phone away";
    return Status::Running;
  }
  Phase phase = Phase::Done;
  float t = 0, waited = 0;
  bool shot = false;
  mutable BusyParts busy;
  mutable int missed = 0;
  mutable float length = -1, lastTime = 0, from = 1e9f;
};
PALSABER_INTENTION(PhotoInSong);
}
}
