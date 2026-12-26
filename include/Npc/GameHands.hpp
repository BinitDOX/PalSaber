#pragma once
namespace PalSaber::GameHands {
inline char const*& Slot() {
  static char const* game = nullptr;
  return game;
}
inline bool& OnlyGestures() {
  static bool only = false;
  return only;
}
inline void Set(char const* game, bool onlyGestures = false) { Slot() = game, OnlyGestures() = game && onlyGestures; }
inline char const* Taken() { return Slot(); }
inline char const* TakenForOffers() { return OnlyGestures() ? nullptr : Slot(); }
}
