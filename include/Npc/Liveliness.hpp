#pragma once
#include <memory>
#include <vector>

#include "Brain/Intention.hpp"

namespace PalSaber {
class WatchMove {
 public:
  enum class Size { Small, Medium, Big };
  virtual ~WatchMove() = default;
  virtual char const* Id() const = 0;
  virtual Size Kind() const { return Size::Small; }
  virtual float Cooldown() const { return 45; }
  virtual float Weight(Actor const& a, float level) const = 0;
  virtual float Urge(Actor const& a) const { return 0; }
  virtual void Begin(Actor& a) = 0;
  virtual Status Tick(Actor& a, float dt) = 0;
  virtual void End(Actor& a) {}

  float lastEnded = -1e9f;
};

namespace Liveliness {
constexpr int kBigCombo = 100;

void Tick(Actor const& a, float dt);
float Level();
bool Due(float urge);
bool Allows(WatchMove const& m);
void Began(WatchMove const& m);
void Ended(WatchMove& m);
bool AllowsCheer();
void Cheered();
void Breathe();
void Force(char const* id);
int MapSerial();
bool Forced(char const* id);

using MoveFactory = std::unique_ptr<WatchMove> (*)();
std::vector<MoveFactory>& Registry();
}

#define PALSABER_WATCH_MOVE(Type)                                                                                    \
  static bool palsaber_watch_move_##Type = (::PalSaber::Liveliness::Registry().push_back(                           \
                                                []() -> std::unique_ptr<::PalSaber::WatchMove> { return std::make_unique<Type>(); }), \
                                            true)
}
