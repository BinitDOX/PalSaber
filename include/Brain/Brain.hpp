#pragma once
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Brain/Intention.hpp"

namespace PalSaber {
class Brain {
 public:
  void Init();
  void Tick(Actor& actor, float dt, float time, float chaos, char const* only = nullptr);
  void ForceNext(std::string const& id);
  void Wake() { wake = true; }
  void YouCall(YourCall const& c);
  LeaveIt ForYou(Actor const& a) const;
  bool HasForced() const { return !forced.empty(); }
  bool Calls(char const* answer) const { return call.answer && std::string_view(call.answer) == answer; }
  void Attend(float seconds) { attend = seconds; }
  void Abort(Actor& actor);
  std::string CurrentId() const;
  bool Droppable() const { return !current || current->Interruptible(); }
  char const* CurrentName() const { return current ? current->Id() : nullptr; }
  std::string CurrentStep() const { return current ? current->step : ""; }
  std::vector<std::pair<std::string, float>> LastChoices() const;

 private:
  struct Option {
    Intention* intention;
    float utility, probability;
  };
  void Decide(Actor& actor, float time, float chaos, bool interrupting);
  void Start(Actor& actor, Intention* next, float time);
  bool AnswerCall(Actor& actor, float dt, float time);
  void Finish(Actor& actor, float time);

  std::vector<std::unique_ptr<Intention>> all;
  Intention* current = nullptr;
  float reconsiderTimer = 0;
  float startedAt = 0;
  float lastTime = 0;
  float idleRetry = 0;
  std::string forced;
  bool wake = false, woken = false;
  YourCall call;
  float callFor = 0, attend = 0;
  Intention* ending = nullptr;
  std::vector<Option> lastOptions;
};
}
