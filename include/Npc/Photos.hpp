#pragma once
#include <string>

#include "Npc/PhotoStore.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::Photos {
void Preload(UnityEngine::Transform* phone);
bool CanTake();
PhotoStore& Store();
void YourHead(M::V3& at, M::V3& forward);
void HerHead(M::V3 at);

bool Shoot();
bool Shooting();
bool QuietFor(float seconds);
void WarmUp(M::V3 from);
bool WarmUpScenery(M::V3 from);
int LastTaken();

void Open(int id);
int Opened();
void Close();
enum class Mark { None, Kept, Deleted };
void Show(Mark m);

void Offer();
bool Offered();
int Holder();
bool Near(int hand);
bool Selfie();
void TakeBack();
int Shots();
bool Full();
bool HeldPose(M::V3& at, M::Q& turn);

void LateUpdate(UnityEngine::Transform* phone, bool shown, float floorY, float dt);

enum class Wish { None, Take, Show, Old };
Wish TakeWish();
}
