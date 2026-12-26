#pragma once
#include <string>

#include "Npc/Body.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::Confetti {
enum class Moment { None, YourFC, HerFail, HerClear, HerFC, JointFC, DuelTie, Milestone };
void Happened(Moment m);
inline void FullCombo(bool hers = false) { Happened(hers ? Moment::HerFC : Moment::YourFC); }
inline void HerResult(bool cleared, bool fullCombo) { Happened(!cleared ? Moment::HerFail : fullCombo ? Moment::HerFC : Moment::HerClear); }
Moment Waiting(float within);
Moment Take(float within);
void NotTogether();
bool JointNow();
Moment LastHers(float within);

void OfferYours(float seconds);
bool YoursOffered();
bool YoursOut();
bool ClaimsHand(int h);
bool HoldsYours(int h);
bool TakeYourPop(bool& atHer);
bool YourPopWaiting();
void HoldPopper();
bool PopperMouth(M::V3& at, M::V3& dir);
void Pop(M::V3 aim, bool more = false);
bool Falling();
void Clear();
void LateUpdate(Body& body, float floorY, bool handsBusy, M::V3 herHead, float dt);
}
