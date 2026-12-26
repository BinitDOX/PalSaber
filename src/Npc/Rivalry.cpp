#include "Core/PrivateLog.hpp"
#include "Npc/Rivalry.hpp"

#include <algorithm>
#include <cmath>

#include "Config.hpp"
#include "Core/Song.hpp"
#include "HMUI/CurvedTextMeshPro.hpp"
#include "Npc/Content.hpp"
#include "Npc/MenuLaser.hpp"
#include "Utils/Rng.hpp"
#include "TMPro/FontStyles.hpp"
#include "TMPro/TextAlignmentOptions.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/Vector2.hpp"
#include "VRUIControls/VRGraphicRaycaster.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "bsml/shared/BSML-Lite.hpp"
#include "bsml/shared/BSML/FloatingScreen/FloatingScreen.hpp"
#include "logging.hpp"

namespace PalSaber::Rivalry {
using namespace M;
namespace {
constexpr float kCardSeconds = 7.5f;
constexpr float kWidth = 44, kHeight = 17, kFont = 3.7f;
constexpr float kScale = 0.45f;

Result next;
constexpr bool debug = false;
bool waiting = false, thisSong = false;
bool rolled = false, wants = false;
int since = 2;
float mischief = 0.35f, affection = 0.5f;
SafePtrUnity<UnityEngine::GameObject> screen;
SafePtrUnity<UnityEngine::Component> label;
float hideAt = -1;
V3 cardAt{0, 0, 0};

Outcome Standing(Side& you, Side& her) {
  auto s = Song::Current();
  if (s.multiplayer || s.replay) return Outcome::None;
  you = {s.cuts, s.misses};
  her = {};
  for (int c = 0; c < 2; c++) {
    auto p = Song::CompanionStats(c);
    her.hit += p.good - p.earlyGood, her.lost += p.bad + p.missed - p.earlyLost;
  }
  return Compare(you, her);
}

char const* Name(Outcome o) {
  return o == Outcome::You ? "player wins" : o == Outcome::Her ? "companion wins" : o == Outcome::Draw ? "a draw" : "no comparison";
}
}

void SongStarted() {
  waiting = thisSong = rolled = false;
}
void Feeling(float m, float a) { mischief = m, affection = a; }

static bool Wants(Side you, Side her, Outcome o) {
  if (o == Outcome::None) return false;
  if (!rolled) {
    float p = ChanceToCompare(you, her, o, since, mischief, affection);
    rolled = true;
    wants = Rng::Chance(p);
  }
  return wants;
}

bool SongCleared(Tally& tally) {
  waiting = thisSong = false;
  Result r;
  r.outcome = Standing(r.you, r.her);
  if (r.her.Total() > 0)
    ((void)0);
  if (r.outcome == Outcome::None) return false;
  Count(tally, r.outcome);
  r.tally = tally;
  next = r;
  waiting = thisSong = Wants(r.you, r.her, r.outcome);
  since = waiting ? 0 : since + 1;
  return true;
}

bool WillCompare() {
  Side you, her;
  Outcome o = Standing(you, her);
  return Wants(you, her, o);
}

bool Waiting(Actor const& a) {
  auto const& w = a.Now();
  return waiting && w.context == GameContext::Menu && (debug || w.sinceSongEnded < 25) && !MenuLaser::PointersTaken();
}
bool ThisSong() { return thisSong; }
bool Take(Result& out) {
  if (!waiting) return false;
  waiting = false;
  out = next;
  return true;
}

void ShowCard(Result const& r, V3 playerHead, V3 her) {
  V3 to = flat(sub(her, playerHead));
  float bearing = CardBearing(std::atan2(to.x, to.z) * RAD) * DEG, far = std::clamp(len(to), 0.8f, 1.4f);
  cardAt = add(playerHead, v3(std::sin(bearing) * far, -0.05f, std::cos(bearing) * far));
  if (!screen) {
    auto fs = BSML::Lite::CreateFloatingScreen({kWidth, kHeight}, cardAt, v3(0, 0, 0), 0, true, false);
    UnityEngine::Object::DontDestroyOnLoad(fs->get_gameObject());
    screen = fs->get_gameObject();
    auto t = BSML::Lite::CreateText(fs->get_transform(), "", TMPro::FontStyles::Normal, kFont, {0, 0},
                                     {kWidth - 7, kHeight - 4});
    fs->get_transform()->set_localScale(mul(fs->get_transform()->get_localScale(), kScale));
    t->set_alignment(TMPro::TextAlignmentOptions::Left);
    t->set_richText(true);
    t->set_enableWordWrapping(false);
    label = t;
    if (auto ray = fs->get_gameObject()->GetComponent<VRUIControls::VRGraphicRaycaster*>()) ray->set_enabled(false);
  }
  if (label)
    reinterpret_cast<HMUI::CurvedTextMeshPro*>(label.ptr())
        ->set_text(Card(r.you, r.her, r.outcome, Content::DisplayName(getPluginConfig().Character.GetValue()), r.tally));
  auto t = screen->get_transform();
  t->set_position(cardAt);
  t->set_rotation(look(flat(sub(cardAt, playerHead))));
  screen->SetActive(true);
  hideAt = UnityEngine::Time::get_realtimeSinceStartup() + kCardSeconds;
}
V3 CardPosition() { return cardAt; }

void Update(bool inMenu) {
  if (hideAt < 0 || (inMenu && UnityEngine::Time::get_realtimeSinceStartup() < hideAt)) return;
  hideAt = -1;
  if (screen) screen->SetActive(false);
}
void Destroy() {
  if (screen) UnityEngine::Object::Destroy(screen.ptr());
  screen = nullptr;
  label = nullptr;
  hideAt = -1;
}
}
