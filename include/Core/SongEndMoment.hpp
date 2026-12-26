#pragma once
#include <cstdint>

namespace PalSaber::SongEndMoment {
enum class Who : uint8_t { Celebrate, PomPoms, FinallyBeat, Count };
constexpr int Strength(Who w) {
  return w == Who::Celebrate ? 1 : w == Who::PomPoms ? 2 : w == Who::FinallyBeat ? 4 : 0;
}
constexpr char const* Name(Who w) {
  return w == Who::Celebrate ? "companion dance" : w == Who::PomPoms ? "pom poms" : w == Who::FinallyBeat ? "finally beat" : "?";
}

class Book {
 public:
  void NewSong() { wants = 0; }
  void Want(Who w) { wants |= Bit(w); }
  void Drop(Who w) { wants &= ~Bit(w); }
  bool Wants(Who w) const { return wants & Bit(w); }
  bool Mine(Who w) const {
    if (!Wants(w)) return false;
    for (int i = 0; i < (int)Who::Count; i++)
      if (Wants((Who)i) && Strength((Who)i) > Strength(w)) return false;
    return true;
  }

 private:
  static uint32_t Bit(Who w) { return 1u << (int)w; }
  uint32_t wants = 0;
};

void Want(Who w);
void Drop(Who w);
bool Mine(Who w);
}
