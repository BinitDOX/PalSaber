#include "Core/PrivateLog.hpp"
#include "main.hpp"

#include "Config.hpp"
#include "Npc/Tips.hpp"
#include "Core/Paths.hpp"
#include "Core/Memory.hpp"
#include "Core/SealedFiles.hpp"
#include "Core/Context.hpp"
#include "Utils/SafeHook.hpp"
#include "Npc/Content.hpp"
#include "Core/Music.hpp"
#include "Core/Song.hpp"
#include "Brain/FirstMeeting.hpp"
#include "Brain/HumShare.hpp"
#include "Core/Paths.hpp"
#include "Brain/SongEndHandBack.hpp"
#include "Core/LevelPicker.hpp"
#include "Brain/HardParts.hpp"
#include "Core/HerScores.hpp"
#include "Core/Favourites.hpp"
#include "Core/Journal.hpp"
#include "Core/Rhythm.hpp"
#include "Core/ScoreGuard.hpp"
#include "Npc/SaberControl.hpp"
#include "Npc/Companion.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/ChristmasTree.hpp"
#include "Npc/PhotoWall.hpp"
#include "Npc/SofaSeat.hpp"
#include "UI/UIManager.hpp"
#include "Updates/Source.hpp"
#include "bsml/shared/BSML.hpp"
#include "custom-types/shared/register.hpp"
#include "logging.hpp"

using namespace PalSaber;

SP_EXPORT_FUNC void setup(CModInfo& info) {
  info.id = MOD_ID;
  info.version = VERSION;
  modInfo.assign(info);
  Updates::AtSetup();
  if (Updates::StandsDown()) return;
  getPluginConfig().Init(modInfo);
}

SP_EXPORT_FUNC void late_load() {
  if (Updates::StandsDown()) {
    WARN("Faulty version, previous version restored for the next start: not started");
    return;
  }
  Updates::Starting();
  il2cpp_functions::Init();
  FirstMeeting::LookAtDisk(Paths::Data(), HumShare::Clock());
  try {
    BSML::Init();
    custom_types::Register::AutoRegister();

    Context::InstallHooks();
    Music::InstallHooks();
    Song::InstallHooks();
    LevelPicker::InstallHooks();
    ScoreGuard::InstallHooks();
    SaberControl::InstallHooks();
    MenuLaser::InstallHooks();
    Memory::Preload();
    Tips::Preload();
    HerScores::Init();
    HardParts::Install();
    Song::Subscribe([](Song::Event e, int) {
      bool keep = e == Song::Event::Finished && SongEndHandBack::Carrying();
      if ((e == Song::Event::Failed || e == Song::Event::Finished || e == Song::Event::Quit) && !keep) SaberControl::ReleaseAll();
      if (e == Song::Event::Started || e == Song::Event::Failed || e == Song::Event::Quit) SongEndHandBack::Clear();
    });
    Context::Subscribe([](GameContext prev, GameContext) {
      if (prev == GameContext::Song) SaberControl::ReleaseAll();
    });
    Song::Subscribe([](Song::Event e, int value) {
      if (auto c = Companion::Instance()) c->OnSongEvent((int)e, value);
    });
    Context::Subscribe([](GameContext, GameContext now) {
      if (now == GameContext::Menu) {
        Content::Preload();
        if (!Content::Ready()) {
          return Content::WhenReady([] {
            if (Context::Current() != GameContext::Menu) return;
            Companion::EnsureSpawned();
            if (auto c = Companion::Instance()) c->Refresh();
          });
        }
        Companion::EnsureSpawned();
      }
      if (auto c = Companion::Instance()) c->Refresh();
    });
    Journal::Install();
    Rhythm::Install();
    PhotoWall::Install();
    ChristmasTree::Install();
    Favourites::Install();
    SofaSeat::Install();
    SealedFiles::Start(Paths::Data(), "palsaber_dk_", false);
    UI::UIManager::Instance().Init();
    if (HookSafety::skipped) WARN("PalSaber: {} hook(s) not installed this launch: related features disabled", HookSafety::skipped);
    Updates::Started();
    SAY("PalSaber {} is ready", VERSION);
  } catch (std::exception const& e) {
    ERROR("PalSaber failed to initialise: {}", PrivateLog::Scrub(e.what()));
  } catch (...) {
    ERROR("PalSaber failed to initialise: unknown/managed exception");
  }
}
