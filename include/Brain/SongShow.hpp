#pragma once
#include <string>

#include "Brain/Intention.hpp"
#include "Core/Song.hpp"

namespace PalSaber::SongShow {
enum class Show { PomPoms, WalkPast, Steal, Ask, None };
inline bool asked = false;
Show Planned(Actor const& a);
float StartAfter();
void Happened(Actor const& a, Show s, char const* what);
void GiveUp(Show s, std::string const& why);
void Waiting(Show s, std::string const& why);

float NextGap(Song::Now const& s, float after, float seconds, int colour);
constexpr float kStealGap = 1.4f;
constexpr float kStealGapLeft = 1.1f;
float Now(Show s);
int SaberOnHerSide(Actor const& a);
}
