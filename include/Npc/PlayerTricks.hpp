#pragma once
namespace PalSaber::PlayerTricks {
struct Now {
  int all = 0;
  int lasting = 0;
  float perMinute = 0;
  float since = 1e9f;
};
Now Get();
}
