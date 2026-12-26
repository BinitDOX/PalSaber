#pragma once
#include "Brain/Intention.hpp"
#include "Npc/RivalryScore.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::Rivalry {
struct Result {
  Side you, her;
  Outcome outcome = Outcome::None;
  Tally tally;
};
void SongStarted();
void Feeling(float mischief, float affection);
bool SongCleared(Tally& tally);
bool WillCompare();
bool Waiting(Actor const& a);
bool ThisSong();
bool Take(Result& out);

void ShowCard(Result const& r, M::V3 playerHead, M::V3 her);
M::V3 CardPosition();
void Update(bool inMenu);
void Destroy();
}
