#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <string>

#include "Npc/RivalryScore.hpp"

namespace PalSaber {
struct Memory {
  float affection = 0.5f;
  int pats = 0;
  int bestRally = 0;
  int64_t lastSeen = 0;
  int64_t firstMet = 0;
  int sessions = 0;
  std::map<std::string, Rivalry::Tally> rivals;

  static void Preload();
  static Memory Load();
  static bool Ready();
  static bool Stale();
  void Save(bool wait = false) const;
  static std::string MergeOnto(std::string const& stored, Memory const& now, Memory const& begun, bool hug, std::set<std::string> const& hellos);
  static void AddChanges(Memory& onto, Memory const& now, Memory const& begun);
  static Memory Retake(Memory const& current);
  static int64_t AwaySeconds();
  static int64_t FirstMet();
  static int SessionsBefore();
  static bool FirstMetGuessed();
  static bool HuggedLastTime();
  static void GreetingHug(bool hugged);
  static bool Met(std::string const& model);
  static bool MetAnybody();
  static void SetMet(std::string const& model);
  static bool TakeSaveSoon();
};
}
