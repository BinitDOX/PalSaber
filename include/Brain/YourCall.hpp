#pragma once
namespace PalSaber {
class Actor;
enum class LeaveIt { Now, Soon, Busy, Own };

struct YourCall {
  char const* what = nullptr;
  char const* answer = nullptr;
  void (*busy)(Actor& a, char const* with) = nullptr;
  bool (*still)(Actor const& a) = nullptr;
  bool said = false;
};
}
