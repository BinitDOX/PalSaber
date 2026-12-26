#include "Core/Music.hpp"

#include "Core/Favourites.hpp"

#include "GlobalNamespace/BeatmapLevel.hpp"
#include "GlobalNamespace/LevelCollectionTableView.hpp"
#include "GlobalNamespace/LevelCollectionViewController.hpp"
#include "GlobalNamespace/SongPreviewPlayer.hpp"
#include "System/Action.hpp"
#include "UnityEngine/AudioClip.hpp"
#include "UnityEngine/AudioSource.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Guard.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "Core/Tempo.hpp"
#include "Core/SongName.hpp"
#include "logging.hpp"
#include "main.hpp"
#include "Utils/SafeHook.hpp"

namespace PalSaber::Music {
namespace {
bool preview = false;
float selectedBpm = 0, previewBpm = 0;
Song::Title selectedTitle, previewTitle;
int previews = 0;
float previewStartSongTime = 0;
float previewStartedAt = 0;
SafePtrUnity<GlobalNamespace::SongPreviewPlayer> player;
float audibleCheckedAt = -100;
bool audible = false;

bool Audible() {
  float now = UnityEngine::Time::get_realtimeSinceStartup();
  if (now - audibleCheckedAt < 0.25f) return audible;
  audibleCheckedAt = now;
  audible = false;
  PalSaber::Guard("Music audible", [] {
    if (!player || !player->get_isActiveAndEnabled() || player->_isActiveChannelPaused) return;
    auto controllers = player->_audioSourceControllers;
    int ch = player->_activeChannel;
    if (!controllers || ch < 0 || ch >= (int)controllers.size() || !controllers[ch]) return;
    auto source = controllers[ch]->audioSource;
    if (!source || !source->get_isPlaying() || source->get_volume() < 0.02f) return;
    auto clip = source->get_clip();
    auto fallback = player->_defaultAudioClip;
    if (!clip || (fallback && clip.unsafePtr() == fallback.unsafePtr())) return;
    audible = true;
  });
  return audible;
}
}

Song::Title const& Name() { return previewTitle; }
int Which() { return previews; }
UnityEngine::AudioSource* Source() {
  if (!preview || !Audible()) return nullptr;
  auto controllers = player->_audioSourceControllers;
  int ch = player->_activeChannel;
  return controllers && ch >= 0 && ch < (int)controllers.size() && controllers[ch] ? controllers[ch]->audioSource.unsafePtr() : nullptr;
}

Now Current() {
  Now n;
  n.preview = preview && Audible();
  n.bpm = n.preview ? previewBpm : 0;
  if (n.preview && previewBpm > 0) {
    float songTime = previewStartSongTime + (UnityEngine::Time::get_time() - previewStartedAt);
    n.beat = songTime * previewBpm / 60.0f;
  }
  return n;
}
}

MAKE_HOOK_MATCH_NO_CATCH(PalSaber_LevelSelected, &GlobalNamespace::LevelCollectionViewController::HandleLevelCollectionTableViewDidSelectLevel,
                void, GlobalNamespace::LevelCollectionViewController* self, GlobalNamespace::LevelCollectionTableView* table,
                GlobalNamespace::BeatmapLevel* level) {
  PalSaber_LevelSelected(self, table, level);
  PalSaber::Favourites::OnSelected(level);
  PalSaber::Guard("Music level selected", [&] {
    if (!level) return;
    namespace M = PalSaber::Music;
    M::selectedBpm = PalSaber::Tempo::Known(level->beatsPerMinute);
    M::selectedTitle = {};
    if (level->songName) M::selectedTitle.name = PalSaber::SongName::Cut(static_cast<std::string>(level->songName));
    if (level->songSubName) M::selectedTitle.sub = PalSaber::SongName::Cut(static_cast<std::string>(level->songSubName));
    if (level->songAuthorName) M::selectedTitle.artist = PalSaber::SongName::Cut(static_cast<std::string>(level->songAuthorName));
  });
}

MAKE_HOOK_MATCH_NO_CATCH(PalSaber_PreviewCrossfadeTo,
                static_cast<void (GlobalNamespace::SongPreviewPlayer::*)(UnityEngine::AudioClip*, float, float, float, bool,
                                                                         System::Action*)>(
                    &GlobalNamespace::SongPreviewPlayer::CrossfadeTo),
                void, GlobalNamespace::SongPreviewPlayer* self, UnityEngine::AudioClip* clip, float volume, float startTime,
                float duration, bool isDefault, System::Action* onFadeOut) {
  PalSaber_PreviewCrossfadeTo(self, clip, volume, startTime, duration, isDefault, onFadeOut);
  PalSaber::Guard("Music preview", [&] {
    namespace M = PalSaber::Music;
    M::player = self;
    M::preview = !isDefault;
    if (M::preview) {
      M::previewBpm = M::selectedBpm;
      M::previewTitle = M::selectedTitle;
      M::previews++;
      M::previewStartSongTime = PalSaber::Tempo::SaneTime(startTime) ? startTime : 0;
      M::previewStartedAt = UnityEngine::Time::get_time();
    }
  });
}

MAKE_HOOK_MATCH_NO_CATCH(PalSaber_PreviewToDefault, &GlobalNamespace::SongPreviewPlayer::CrossfadeToDefault, void,
                GlobalNamespace::SongPreviewPlayer* self) {
  PalSaber_PreviewToDefault(self);
  PalSaber::Music::preview = false;
}

void PalSaber::Music::InstallHooks() {
  PALSABER_INSTALL_HOOK(Logger, PalSaber_LevelSelected);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_PreviewCrossfadeTo);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_PreviewToDefault);
}
