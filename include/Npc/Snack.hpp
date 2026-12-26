#pragma once
#include "Npc/Body.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::Snack {
enum class Kind { Donut, Chips, Cookie, RiceBall, Count };
char const* Name(Kind k);
char const* Piece(Kind k);

void Start(Kind k);
void Hold(Kind k);
bool InHerHand();
bool WristAt(M::V3 lips, M::Q face, M::V3& wrist);
bool Position(M::V3& at);
void Bite();
int BitesLeft();
void Offer();
bool Offering();
bool ReachingFor(int hand);
int Holder();
bool Near(int hand);
bool Eaten();
void MayFeed();
bool Fed();
bool Thrown();
bool ThrownFast();
void Clear();
void LateUpdate(Body& body, float floorY, bool handsBusy, float dt);
}
