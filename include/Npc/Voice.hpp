#pragma once
#include <string>

#include "Npc/VoiceLines.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::Voice {
void SetCharacter(std::string const& model);
bool Play(Sound s, int take = 0);
bool Has(Sound s);
bool Busy();
float Into(Sound s);
int Words(Sound s, float* starts, int most);
void Cut(Sound s);
enum class Moment { None, Some, Milestone, Huge };
bool Cheer(Moment m);
void ForWords(Sound s, bool small, int take = 0);
void OnWords(void (*fn)(char const* words));
void OfFace(Sound s);
bool PlayForLine(Sound s, int take = 0);
enum class Place { Menu, Map };
void Tick(UnityEngine::Transform* owner, M::V3 mouth, Place place);
void Stop();
}
