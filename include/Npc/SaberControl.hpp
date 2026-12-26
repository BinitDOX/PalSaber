#pragma once
#include "UnityEngine/Quaternion.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/Vector3.hpp"

namespace PalSaber::SaberControl {
enum class Owner : int {
  None = -1,
  Player = 0,
  Companion = 1,
  Flying = 2,
  OnFloor = 3,
  Returning = 4,
};
const char* ToString(Owner o);

struct Settings {
  float catchRadius = 0.30f;
  float floorTimeout = 6.0f;
  float flightTimeout = 5.0f;
  float returnDuration = 0.35f;
  float gravity = 9.81f;
  float floorY = 0.0f;
  float teleportDistance = 0.5f;
  float companionTimeout = 0.5f;
};
Settings& Config();

void InstallHooks();

Owner State(int hand);
bool Owned(int hand);
bool CanTake(int hand);
const char* WhyNotTake(int hand, bool evenAsleep = false);

bool Take(int hand, bool evenAsleep = false);
bool CatchTriickThrow(int hand);
void SetPose(int hand, UnityEngine::Vector3 pos, UnityEngine::Quaternion rot);
bool Throw(int hand, UnityEngine::Vector3 from, UnityEngine::Vector3 velocity, UnityEngine::Vector3 angularVelocity);
void Release(int hand, bool instant = false);
void ReleaseAll();

bool SaberPose(int hand, UnityEngine::Vector3* pos, UnityEngine::Quaternion* rot);
bool PlayerHandPose(int hand, UnityEngine::Vector3* pos, UnityEngine::Quaternion* rot);
float BladeLength(int hand);
int HeldInHand(int hand);
void ReturnPaused(int hand, UnityEngine::Transform* yourHand, float realDt);
UnityEngine::Vector3 BallisticVelocity(UnityEngine::Vector3 from, UnityEngine::Vector3 to, float flightTime);
bool OneSaber();
}
