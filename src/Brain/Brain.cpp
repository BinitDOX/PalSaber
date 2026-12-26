#include "Brain/Brain.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "Brain/Activities.hpp"
#include "Brain/FirstMeeting.hpp"
#include "Brain/Personality.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
std::vector<IntentionFactory>& IntentionRegistry() {
  static std::vector<IntentionFactory> r;
  return r;
}

void Brain::Init() {
  all.clear();
  for (auto f : IntentionRegistry()) all.push_back(f());
  current = ending = nullptr;
}

std::string Brain::CurrentId() const { return current ? current->Id() : "none"; }

void Brain::ForceNext(std::string const& id) { forced = id; }

void Brain::Abort(Actor& actor) {
  call = {}, ending = nullptr;
  if (!current) return;
  actor.ResetLook(current->Id());
  Guard(std::string("End ") + current->Id(), [&] { current->End(actor); });
  actor.LoopOwnerGone();
  current->lastEnded = lastTime;
  current = nullptr;
}

void Brain::Finish(Actor& actor, float time) {
  if (!current) return;
  actor.ResetLook(current->Id());
  Guard(std::string("End ") + current->Id(), [&] { current->End(actor); });
  actor.LoopOwnerGone();
  current->lastEnded = time;
  current = nullptr;
}

void Brain::Start(Actor& actor, Intention* next, float time) {
  Finish(actor, time);
  current = next;
  startedAt = time;
  reconsiderTimer = Rng::Range(2.5f, 5.0f);
  current->step.clear();
  bool ok = false;
  Guard(std::string("Begin ") + current->Id(), [&] {
    current->Begin(actor);
    ok = true;
  });
  if (!ok) Finish(actor, time);
}

void Brain::YouCall(YourCall const& c) {
  if (Calls("hand-saber") && std::string_view(c.answer) != "hand-saber") return ((void)0);
  if (!call.answer) callFor = 0;
  call = c;
}

LeaveIt Brain::ForYou(Actor const& a) const {
  LeaveIt l = LeaveIt::Now;
  if (current) Guard(std::string("ForYou ") + current->Id(), [&] { l = current->ForYou(a); });
  return l;
}

bool Brain::AnswerCall(Actor& actor, float dt, float time) {
  constexpr float kAtMost = 12;
  callFor += dt;
  if (call.still && !call.still(actor)) return call = {}, ending = nullptr, false;
  std::string at = CurrentId();
  LeaveIt l = ForYou(actor);
  if (l == LeaveIt::Soon && callFor > kAtMost) l = LeaveIt::Now, WARN("Call: {}: {} not finished after {:.0f} s: stopped", call.what, at, kAtMost);
  if (l == LeaveIt::Soon) {
    if (ending == current) return false;
    ending = current;
    actor.Nudge(call.what);
    actor.LookAtPlayer(2.5f);
    actor.Face(Expression::Joy, 0.5f, 2);
    actor.FaceMicro(MicroKind::BrowFlash);
    if (!call.said) {
      static char const* const lines[] = {"oh! one sec~", "ooh, wait wait~", "ah, just a moment~"};
      static int last = -1;
      int k = Rng::RangeInt(0, 2);
      actor.Say(lines[last = k == last ? (k + 1) % 3 : k]);
    }
    Guard("WrapUp " + at, [&] { current->WrapUp(actor); });
    return false;
  }
  YourCall c = call;
  call = {}, ending = nullptr;
  if (l == LeaveIt::Own) return ((void)0), false;
  if (l == LeaveIt::Busy) {
    if (c.busy) Guard("busy " + at, [&] { c.busy(actor, at.c_str()); });
    return false;
  }
  for (auto& i : all)
    if (std::string_view(i->Id()) == c.answer) {
      Finish(actor, time);
      actor.StopHere();
      Start(actor, i.get(), time);
      return true;
    }
  WARN("Call: {}: no intention '{}'", c.what, c.answer);
  return false;
}

void Brain::Decide(Actor& actor, float time, float chaos, bool interrupting) {
  lastOptions.clear();
  auto const& persona = CurrentPersonality();
  for (auto& i : all) {
    if (i.get() == current && interrupting) continue;
    if (time - i->lastEnded < i->Cooldown()) continue;
    if (FirstMeeting::Skips(i->Id())) continue;
    float u = 0;
    Guard(std::string("Utility ") + i->Id(), [&] { u = i->Utility(actor); });
    if (u > 0) u *= persona.Weight(i->Id()) * Activities::UtilityScale(i->Id(), actor.Feel(), persona.mood);
    if (u > 0) lastOptions.push_back({i.get(), u, 0});
  }
  if (!forced.empty()) {
    for (auto& i : all)
      if (forced == i->Id()) {
        forced.clear();
        Start(actor, i.get(), time);
        return;
      }
    WARN("Intention '{}' not available in this build", forced);
    forced.clear();
    if (interrupting && current && !current->Interruptible()) return;
  }
  if (lastOptions.empty()) return;

  float temp = 0.05f + 0.55f * std::clamp(chaos, 0.0f, 1.0f);
  float maxU = 0;
  for (auto& o : lastOptions) maxU = std::max(maxU, o.utility);
  float sum = 0;
  for (auto& o : lastOptions) sum += (o.probability = std::exp((o.utility - maxU) / temp));
  for (auto& o : lastOptions) o.probability /= sum;
  std::sort(lastOptions.begin(), lastOptions.end(), [](auto& a, auto& b) { return a.probability > b.probability; });

  if (interrupting) {
    float currentU = 0;
    Guard("Utility current", [&] { currentU = current->Utility(actor); });
    if (currentU > 0) currentU *= persona.Weight(current->Id()) * Activities::UtilityScale(current->Id(), actor.Feel(), persona.mood);
    constexpr float kWalkingThere = 1.4f;
    if (actor.Now().busyMoving) currentU = std::max(currentU, kWalkingThere);
    float bar = currentU * 1.5f + 0.15f;
    if (lastOptions.front().utility < bar || (!woken && !Rng::Chance(0.5f))) return;
    float sumBetter = 0;
    for (auto& o : lastOptions)
      if (o.utility >= bar) sumBetter += o.probability;
    float r = Rng::Range(0.0f, sumBetter);
    for (auto& o : lastOptions) {
      if (o.utility < bar) continue;
      r -= o.probability;
      if (r <= 0) return Start(actor, o.intention, time);
    }
    return;
  }

  float r = Rng::Range(0.0f, 1.0f);
  for (auto& o : lastOptions) {
    r -= o.probability;
    if (r <= 0) {
      Start(actor, o.intention, time);
      return;
    }
  }
  Start(actor, lastOptions.back().intention, time);
}

void Brain::Tick(Actor& actor, float dt, float time, float chaos, char const* only) {
  lastTime = time;
  bool onlyForced = only != nullptr;
  attend = std::max(0.0f, attend - dt);
  auto mayStart = [&] { return !only || forced == only; };
  if (call.answer && !only && forced.empty() && AnswerCall(actor, dt, time)) return;
  if (!current) {
    if (onlyForced && !mayStart()) return;
    if (attend > 0 && forced.empty()) return;
    if ((idleRetry -= dt) > 0 && forced.empty() && !wake) return;
    wake = false;
    Decide(actor, time, chaos, false);
    if (!current) idleRetry = 0.4f;
    return;
  }
  Status s = Status::Done;
  Guard(std::string("Tick ") + current->Id(), [&] { s = current->Tick(actor, dt); });
  if (!current) return;
  if (s == Status::Done) {
    Finish(actor, time);
    if (call.answer && !only && forced.empty() && AnswerCall(actor, 0, time)) return;
    if (onlyForced && !mayStart()) return;
    if (attend > 0 && forced.empty()) return;
    Decide(actor, time, chaos, false);
    if (!current) idleRetry = 0.4f;
    return;
  }
  if (onlyForced && !mayStart()) return;
  if ((ending || attend > 0) && forced.empty()) return;
  reconsiderTimer -= dt;
  bool settled = time - startedAt > 4.0f;
  if ((reconsiderTimer <= 0 && settled) || !forced.empty() || wake) {
    woken = wake, wake = false;
    reconsiderTimer = Rng::Range(2.5f, 5.0f);
    if (current->Interruptible() || !forced.empty()) Decide(actor, time, chaos, true);
    woken = false;
  }
}

std::vector<std::pair<std::string, float>> Brain::LastChoices() const {
  std::vector<std::pair<std::string, float>> out;
  for (auto& o : lastOptions) out.push_back({o.intention->Id(), o.probability});
  return out;
}

}
