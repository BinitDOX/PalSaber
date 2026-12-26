#pragma once
#include <string>

#include "UnityEngine/MonoBehaviour.hpp"
#include "custom-types/shared/macros.hpp"

namespace PalSaber {
struct CompanionState;
struct YourCall;
}

DECLARE_CLASS_CODEGEN(PalSaber, Companion, UnityEngine::MonoBehaviour) {
  DECLARE_INSTANCE_METHOD(void, Awake);
  DECLARE_INSTANCE_METHOD(void, Update);
  DECLARE_INSTANCE_METHOD(void, LateUpdate);
  DECLARE_INSTANCE_METHOD(void, OnDestroy);

 public:
  static void EnsureSpawned();
  static Companion* Instance();
  void Refresh();
  void TakeMemory();
  void RetakeMemory();
  void ForceIntention(std::string const& id);
  bool CallWaits(char const* answer);
  void Attend(float seconds);
  void WakeBrain();
  void YouCall(PalSaber::YourCall const& call);
  bool Palm(bool right, UnityEngine::Vector3& out);
  std::string CurrentIntention();
  void OnSongEvent(int event, int value);
  bool WhereSheStands(UnityEngine::Vector3& feet, UnityEngine::Vector3& head, UnityEngine::Quaternion& facing);

 private:
  PalSaber::CompanionState* state;
};
