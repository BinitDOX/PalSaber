#include "Brain/Activities.hpp"

#include <algorithm>
#include <cstring>

#include "Brain/Tired.hpp"

namespace PalSaber::Activities {
namespace {
constexpr float kStand = 0.0002f, kSit = 0.0012f, kNap = 0.004f;
constexpr Row kRows[] = {
    {"stand-idle", {kStand, 0, 0, 0}, None},
    {"watch", {kStand * 0.5f, 0, 0, 0}, None},
    {"watch-sit", {kSit * 0.5f, 0, 0, 0}, None},
    {"sit-idle", {kSit, 0, 0, 0}, Rest},
    {"sit-floor", {kSit, 0, 0, 0.00003f}, Rest},
    {"snack", {kSit * 1.5f, 0, 0, 0}, Rest},
    {"stretch", {kStand, 0, 0, 0}, None},
    {"photo-wall", {kStand, 0, 0, 0}, None},
    {"look-back", {kStand, 0, 0, 0}, None},
    {"fidgeting", {kStand, 0, 0, 0}, None},
    {"watching the saber", {kStand, 0, 0, 0}, None},
    {"hum-favourite", {kStand, 0, 0, 0}, None},
    {"remind", {kStand, 0, 0, 0}, None},
    {"phone", {kSit, -0.002f, 0, 0}, Rest},
    {"read-screens", {kStand, -0.001f, 0, 0}, None},
    {"show-video", {kStand, -0.002f, 0, 0}, None},
    {"go-sit", {0, 0, 0, 0}, Rest},
    {"rest-with-you", {kSit, 0, 0, 0.00003f}, Rest},
    {"break-time", {kSit, 0, 0, 0}, SeeksYou},
    {"nap", {kNap, 0, -0.002f, 0}, Rest | Deep},
    {"yawn", {kStand, 0, 0, 0}, None},
    {"hum", {kStand, 0, 0, 0}, None},
    {"hum-sway", {kStand, 0, 0, 0}, None},
    {"wander", {-0.0003f, 0, 0, 0}, None},
    {"reposition", {-0.0003f, 0, 0, 0}, None},
    {"stand-up", {-0.0003f, 0, 0, 0}, None},
    {"move-chair", {-0.0008f, 0, 0, 0}, None},
    {"explore-menu", {-0.0002f, -0.002f, 0, 0}, None},
    {"console", {-0.0002f, 0, 0, 0}, SeeksYou},
    {"come-here", {-0.0003f, 0, 0, 0}, None},
    {"high-five", {-0.0003f, 0, 0.002f, 0}, SeeksYou},
    {"behind-you", {-0.0003f, 0, 0, 0}, SeeksYou},
    {"walk-together", {-0.0003f, -0.002f, 0, 0.00003f}, None},
    {"walk-past", {-0.0004f, 0, 0.001f, 0}, None},
    {"pick-song", {-0.0002f, 0, 0, 0}, None},
    {"browse-songs", {-0.0002f, -0.002f, 0, 0}, None},
    {"read-song", {-0.0001f, -0.001f, 0, 0.0005f}, None},
    {"song-coach", {-0.0001f, -0.001f, 0, 0.0005f}, None},
    {"dance", {-0.0006f, -0.003f, 0.003f, 0}, None},
    {"celebrate", {-0.0006f, -0.002f, 0.003f, 0}, None},
    {"pom-poms", {-0.0008f, -0.002f, 0.002f, 0}, None},
    {"sing", {-0.0003f, -0.002f, 0.001f, 0}, None},
    {"popper", {-0.0003f, 0, 0.002f, 0}, None},
    {"play-catch", {-0.0005f, -0.003f, 0.002f, 0.00005f}, Play},
    {"rps", {-0.0002f, -0.003f, 0.002f, 0.00003f}, Play},
    {"hide-seek", {-0.0005f, -0.003f, 0.002f, 0.00003f}, Play},
    {"hide-seek-run", {-0.0008f, -0.003f, 0.002f, 0}, None},
    {"hide-seek-hiding", {kStand, -0.002f, 0, 0}, None},
    {"hide-seek-sneak", {-0.0003f, -0.003f, 0.002f, 0}, None},
    {"ask-saber", {0, 0, 0, 0}, Play},
    {"steal-saber", {-0.0003f, -0.002f, 0.002f, 0}, Play},
    {"solo-ask", {0, 0, 0, 0}, Play},
    {"solo-show", {-0.0002f, -0.002f, 0.001f, 0}, None},
    {"duel-challenge", {0, 0, 0, 0}, Play},
    {"duel-play", {-0.0002f, -0.002f, 0.002f, 0}, None},
};
constexpr Row kNothing = {"", {}, None};

char const* lastId = nullptr;
Row const* lastRow = &kNothing;
}

Row const& For(char const* id) {
  if (!id) return kNothing;
  if (id == lastId) return *lastRow;
  lastId = id;
  lastRow = &kNothing;
  for (auto const& r : kRows)
    if (std::strcmp(r.id, id) == 0) lastRow = &r;
  return *lastRow;
}

float UtilityScale(char const* id, Mood const& m, Personality const& p) {
  uint8_t f = For(id).flags;
  if (f == None) return 1;
  float s = 1;
  if (f & Play) s *= 1 - TiredRefusal(m.energy);
  if (f & SeeksYou) s *= std::clamp(1 + (p.sociability - 0.6f), 0.5f, 1.5f);
  if (f & Rest) s *= 1 + 2.5f * Tired::RestWish();
  return s;
}
}
