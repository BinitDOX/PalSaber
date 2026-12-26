#pragma once
#include "UnityEngine/MonoBehaviour.hpp"
#include "custom-types/shared/macros.hpp"

DECLARE_CLASS_CODEGEN(PalSaber, JournalKeeper, UnityEngine::MonoBehaviour) {
  DECLARE_INSTANCE_METHOD(void, Update);
  DECLARE_INSTANCE_METHOD(void, OnApplicationPause, bool paused);
  DECLARE_INSTANCE_METHOD(void, OnApplicationQuit);
};
