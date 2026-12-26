#pragma once
#include "Npc/Body.hpp"
#include "Npc/VideoClip.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::Video {
ClipStore& Store();
bool CanFilm();

void Start();
void Selfie(bool on);
bool Filming();
float Filmed();
void Stop(char const* why);

bool Play(int id);
int Playing();
float Length();
int Loops();
enum class Mark { None, Kept, Deleted };
void Show(Mark m);
void Close();

void LateUpdate(Body& body, UnityEngine::Transform* phone, bool shown, float floorY, float dt);

}
