#include "Core/PrivateLog.hpp"
#include "Npc/Companion.hpp"

#include "Brain/FirstMeeting.hpp"
#include "Npc/PlayerInput.hpp"
#include "Npc/Snack.hpp"
#include "Npc/Tips.hpp"
#include "Npc/ChristmasTree.hpp"
#include "Npc/TreeShape.hpp"

#include <chrono>
#include <sstream>
#include "Npc/Companion/State.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/SongEndSpot.hpp"
#include "Brain/SongEndHandBack.hpp"
#include "Npc/GameHands.hpp"
#include "Npc/DuelLane.hpp"
#include "Npc/Duel.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Npc/Stretch.hpp"
#include "Core/SealedFiles.hpp"
#include "Brain/SongRestore.hpp"
#include "Brain/YourCall.hpp"

#include "Core/Rhythm.hpp"

DEFINE_TYPE(PalSaber, Companion);

namespace PalSaber {

namespace {
SafePtrUnity<UnityEngine::GameObject> instanceGo;
float pumpedAt = -1e9f;
}

float Rps::SincePump() { return UnityEngine::Time::get_realtimeSinceStartup() - pumpedAt; }

void CompanionState::PlaceChair() {
  if (!chair) {
    UnityEngine::GameObject* go = nullptr;
    if (auto prefab = Content::Prop("chair")) go = UnityEngine::Object::Instantiate(prefab);
    if (!go) {
      go = UnityEngine::GameObject::CreatePrimitive(UnityEngine::PrimitiveType::Cube);
      if (auto col = go->GetComponent<UnityEngine::Collider*>()) UnityEngine::Object::DestroyImmediate(col);
      go->get_transform()->set_localScale(v3(0.46f, 0.475f, 0.46f));
    }
    go->set_name("PalSaberChair");
    UnityEngine::Object::DontDestroyOnLoad(go);
    chair = go;
  }
  auto t = chair->get_transform();
  t->set_position(seat.pos);
  t->set_rotation(euler(0, seat.yaw, 0));
  if (!sofaGo)
    if (auto prefab = Content::Prop("sofa")) {
      auto go = UnityEngine::Object::Instantiate(prefab);
      go->set_name("PalSaberSofa");
      UnityEngine::Object::DontDestroyOnLoad(go);
      sofaGo = go;
    }
  if (sofaGo) {
    sofaGo->get_transform()->set_position(sofa.pos);
    sofaGo->get_transform()->set_rotation(euler(0, sofa.yaw, 0));
    ChristmasTree::BesideSofa(sofaGo.ptr());
    if (!treeInRoom) ChristmasTree::Wait(!TreePlaceFree());
  }
  SeatObstacles();
}

void CompanionState::SeatObstacles() {
  Q r = euler(0, seat.yaw, 0);
  auto at = [&](V3 local) { return add(seat.pos, rot(r, local)); };
  std::vector<SpringBones::Box> boxes{{at(v3(0, 0.76f, -0.21f)), r, v3(0.23f, 0.30f, 0.02f)},
                                      {at(v3(0, 0.45f, 0)), r, v3(0.23f, 0.025f, 0.23f)}};
  bool sofaHere = sofaGo && Context::Current() != GameContext::Song;
  if (sofaHere) {
    Q sr = euler(0, sofa.yaw, 0);
    auto box = [&](V3 c, V3 half) { boxes.push_back({add(sofa.pos, rot(sr, c)), sr, half}); };
    box(v3(0, 0.2375f, -0.165f), v3(0.90f, 0.2375f, 0.405f));
    box(v3(0, 0.48f, -0.47f), v3(0.90f, 0.38f, 0.10f));
    box(v3(-0.83f, 0.315f, -0.16f), v3(0.085f, 0.315f, 0.41f));
    box(v3(0.83f, 0.315f, -0.16f), v3(0.085f, 0.315f, 0.41f));
    box(v3(-0.51f, 0.505f, -0.08f), v3(0.15f, 0.03f, 0.21f));
  }
  if (body) body->SetObstacles(std::move(boxes));
  std::vector<SeatSpace::Seat> seats;
  if (Context::Current() != GameContext::Song || songChair) seats.push_back(SeatSpace::Chair(seat.pos, seat.yaw));
  if (sofaHere) seats.push_back(SeatSpace::Sofa(sofa.pos, sofa.yaw));
  treeInRoom = TreeUp();
  if (treeInRoom) seats.push_back(SeatSpace::Tree(TreeShape::Spot(sofa.pos.x)));
  motion.SetSeats(std::move(seats));
}
bool CompanionState::TreeUp() const { return sofaGo && Context::Current() == GameContext::Menu && ChristmasTree::Wanted() && (treeInRoom || TreePlaceFree()); }
bool CompanionState::TreePlaceFree() const {
  return SeatSpace::Clear(SeatSpace::Tree(TreeShape::Spot(sofa.pos.x)), seat.pos) > 0.35f;
}

void CompanionState::ResetInteractions() {
  if (holdingWith >= 0) {
    holdingWith = -1;
    if (body) body->SetSpeed(1);
  }
  holdingSecond = -1, bothW = 0, easeOutW[0] = easeOutW[1] = 0;
  held = false;
  hasResume = false, resumeIn = 0;
  pendingHold = -1;
  patWith = -1;
  nose.pinch.Stop(), nose.with = -1, nose.armW = nose.step = nose.stepFor = 0, nose.low = false;
  patRollWant = patPitchWant = 0;
  HighFive::Drop();
  Catch::Clear();
  HighFive::Ask(-1);
  askFive.Reset();
  askedHand = -1;
  askCool = 0;
  waveLater = -1;
  HandHaptics::StopAll();
  patHeadLeft = 0;
  waveTime = -1;
  beckonBackTime = -1;
  beckonBackW = 0;
  bowTime = -1;
  stare.Cancel(face);
  tiltGame.Stop();
  brain.Abort(*this);
  FloorSit::Drop(), callLeft = 0;
  HandProps::Clear();
  MusicNotes::Clear();
}

void CompanionState::Spawn() {
  ResetLook("the scene changed");
  bool slept = motion.Lying();
  ResetInteractions();
  placedFor = Context::Current();
  if (placedFor == GameContext::Song) {
    motion.SetMinRadius(2.0f);
    if (chair) chair->SetActive(false);
    if (sofaGo) sofaGo->SetActive(false);
    if (body) body->SetObstacles({});
    motion.SetSeats({});
    SpectatorSpot::Look(self);
    spotWide = Song::Current().customGeometry;
    spotAge = 0;
    spotBad = false;
    Spot spot = SpectatorSpot::Pick();
    if (SoloShow::Hers()) {
      V3 you = v3(0, 0, 0);
      PlayerInput::Head(you);
      if (SoloShow::CentreClear(you)) {
        spot.pos = SoloShow::Spot(you);
        spot.yaw = 0;
      } else {
        spot.pos = SoloShow::WaitSpot(you);
        spot.yaw = std::atan2(you.x - spot.pos.x, you.z - spot.pos.z) * RAD;
      }
      SoloShow::PlacedBeside(!SoloShow::CentreClear(you));
    } else if (Duel::SideBySideStarting()) {
      spot.pos = DuelLane::Origin(DuelLane::ChosenSide()), spot.yaw = DuelLane::Yaw();
    } else if (int hand = HandOver::StartsMapWith(); hand >= 0) {
      spot.pos = v3((hand == 0 ? -1.0f : 1.0f) * HandOver::kPlayX, 0, HandOver::kPlayZ);
      spot.yaw = 0;
    }
    motion.PlaceStanding(spot);
    if (slept) {
      Face(Expression::Sleepy, 0.75f, 7);
      Say("mm... a song?");
    }
    world.sinceLastMove = 0;
    placed = true;
    V3 head = v3(0, 0, 0);
    PlayerInput::Head(head);
    return;
  }
  Dress();
  motion.SetMinRadius(0.5f);
  PlaceSeats();
  PlaceChair();
  if (chair) chair->SetActive(true);
  if (sofaGo) sofaGo->SetActive(true);
  float since = UnityEngine::Time::get_realtimeSinceStartup() - carriedAt;
  float away = len(carryFromSong);
  carriedAt = -100;
  if (since < 30 && away > 0.3f && away < 4.0f && !slept) {
    V3 head = lastPlayerHead;
    PlayerInput::Head(head);
    V3 p = add(flat(head), SongEndSpot::Nearest(carryFromSong, v3(0, 0, 0)));
    float ang = SongEndSpot::AngleFrom(p, flat(head));
    motion.SetYou(head, 0);
    if (SeatSpace::Clear(motion.Seats(), p) < SeatSpace::kStand) p = add(flat(head), Polar(ang, 0.9f));
    p = motion.Free({p, 0}).pos;
    V3 off = sub(p, flat(head));
    motion.PlaceStanding({p, FaceTowards(p, head)});
    world.sinceLastMove = 0;
    placed = true;
    SongEndHandBack::PlacedBeside();
    return;
  }
  if (Rng::Chance(0.55f)) motion.PlaceSeated(sofaGo && Rng::Chance(0.35f) ? SofaSeat() : seat);
  else motion.PlaceStanding(FreeStandSpot());
  world.sinceLastMove = 0;
  placed = true;
}

void CompanionState::Dress() {
  if (spawnStep == 1) return;
  auto f = Festive::Current();
  if (f == wearing || !body) return;
  if (!body->Root() || !body->Root()->get_gameObject()->get_activeInHierarchy()) return;
  wearing = f;
  Guard("Dress", [&] { body->Wear(f ? f->items : std::vector<WornItem>{}); });
  bool hat = false;
  if (f)
    for (auto& item : f->items) hat = hat || item.spot == "WearHead";
  pat.SetHead(body->Model() ? face.ModelKey() : "", hat);
}

void CompanionState::Rebuild() {
  using Clock = std::chrono::steady_clock;
  auto ms = [](Clock::time_point a, Clock::time_point b) { return std::chrono::duration<float, std::milli>(b - a).count(); };
  auto t0 = Clock::now();
  motion.Bind(self, nullptr);
  body.reset();
  body.reset(BuildBody(self, builtFor));
  motion.Bind(self, body.get());
  auto t1 = Clock::now();
  if (auto model = body->Model()) face.Build(model);
  auto t2 = Clock::now();
  Guard("Voice", [&] { Voice::SetCharacter(body->Model() ? face.ModelKey() : ""); });
  auto t3 = Clock::now();
  pat.CalibrateHeadTop(body->Model(), body->HeadPivot());
  pat.SetHead(body->Model() ? face.ModelKey() : "", false);
  wearing = nullptr;
  spawnStep = 1;
  if (chair) PlaceChair();
  placed = false;
  auto t4 = Clock::now();
}

void CompanionState::StepSpawn() {
  using Clock = std::chrono::steady_clock;
  int step = spawnStep;
  spawnStep = step >= 3 ? 0 : step + 1;
  auto t0 = Clock::now();
  if (step == 1) Dress();
  else if (step == 2) HandProps::Preload();
  else if (step == 3) MusicNotes::Preload();
}

void CompanionState::SetVisible(bool v) {
  if (body) body->SetVisible(v);
  if (!v || Context::Current() != GameContext::Song) songChair = false;
  if (chair) chair->SetActive(v && (Context::Current() != GameContext::Song || songChair));
  if (sofaGo) sofaGo->SetActive(v && Context::Current() != GameContext::Song);
  if (v && (!placed || placedFor != Context::Current())) Spawn();
  if (!v && placed) ResetInteractions();
  if (!v) placed = false;
}

void CompanionState::UpdateGroove(float dt) {
  if (!world.musicPlaying || world.bpm <= 0 || motion.Busy() || Spectator::Tense()) {
    grooveLeft = 0;
    grooveTimer = std::min(grooveTimer, 1.5f);
    return;
  }
  if (SaberPlayDriver::Dancing() > 0.35f) {
    if (grooveLeft <= 0) grooveAmp = Rng::Range(3.5f, 5.5f) * (0.7f + 0.5f * mood.arousal);
    grooveLeft = std::max(grooveLeft, 2.0f);
  }
  if (grooveLeft > 0) {
    grooveLeft -= dt;
    return;
  }
  grooveTimer -= dt;
  if (grooveTimer > 0) return;
  bool watching = world.context == GameContext::Song && SaberPlayDriver::Dancing() < 0;
  grooveTimer = watching ? Rng::Range(1, 2.5f) : Rng::Range(3, 7);
  float chance = 0.6f + 0.3f * mood.arousal * mood.valence + 0.1f * mood.energy - 0.25f * Tiredness(mood.energy) +
                 (world.context == GameContext::Song ? 0.1f : 0) + (watching ? 0.3f : 0);
  if (Rng::Chance(chance)) {
    grooveLeft = Rng::Range(8, 22);
    grooveAmp = Rng::Range(3.5f, 5.5f) * (0.7f + 0.5f * mood.arousal);
    mood.On(Feel::Groove, personality);
  }
}

Q CompanionState::HeadExtra(float dt) {
  tiltTimer -= dt;
  float wantPitch = tiltTimer > 0 ? tiltPitch : 0, wantRoll = tiltTimer > 0 ? tiltRoll : 0;
  if (grooveLeft > 0 && !grooveOn) grooveSway = Rng::Chance(0.35f);
  if (grooveLeft > 0 && !grooveOn && world.context == GameContext::Song)
    ((void)0);
  grooveOn = grooveLeft > 0;
  bool big = world.context == GameContext::Song && (brain.CurrentId() == "watch" || brain.CurrentId() == "watch-sit") && patWith < 0 &&
             SaberPlayDriver::Dancing() < 0;
  grooveBig += ((big ? 1.0f : 0.0f) - grooveBig) * damp(3, dt);
  float lean = 0;
  if (grooveLeft > 0 && tiltTimer <= 0) {
    float per = world.bpm > 110 ? 2.0f : 1.0f, amp = grooveAmp;
    if (float dance = SaberPlayDriver::Dancing(); dance >= 0)
      per = SaberPlayDriver::HalfTime() ? 2.0f : 1.0f, amp *= 0.4f + 1.0f * dance;
    float hz = world.bpm / 60 / per, bigger = 1 + 2.8f * grooveBig * std::clamp(1.5f / std::max(hz, 0.1f), 0.5f, 1.0f);
    amp *= bigger;
    float phase = 2 * PI * (world.beat / per + 0.06f);
    if (grooveSway) {
      wantRoll += 1.1f * amp * std::cos(0.5f * phase);
    } else {
      float nod = amp * (0.5f + 0.5f * std::cos(phase));
      lean = 0.3f * grooveBig * nod;
      wantPitch += nod - lean;
    }
  }
  float k = damp(grooveLeft > 0 ? 16.0f : 5.0f, dt);
  tiltPitchNow += (wantPitch - tiltPitchNow) * k;
  tiltRollNow += (wantRoll - tiltRollNow) * k;
  grooveLean += (lean - grooveLean) * k;
  float swayRoll = 0, swayYaw = 0;
  if (waveTime >= 0 && waveLength > 0) {
    float t = waveTime / waveLength;
    float w = smoothstep(std::min(t / 0.2f, (1 - t) / 0.25f));
    float swing = std::sin(waveTime * 2 * PI * 2.2f);
    swayRoll = w * (2.0f + 3.0f * swing);
    swayYaw = -w * 2.5f * swing;
  }
  float pk = damp(patWith >= 0 ? 7.0f : 4.0f, dt);
  patPitchNow += (patPitchWant - patPitchNow) * pk;
  patRollNow += (patRollWant - patRollNow) * pk;
  if ((restHeadCalled -= dt) <= 0) restHeadWant = 0;
  restHeadNow += ((tiltTimer > 0 || grooveLeft > 0 ? 0.0f : restHeadWant) - restHeadNow) * damp(2.5f, dt);
  StepUpper(dt);
  auto const& np = nose.pinch.Now();
  return euler(tiltPitchNow + patPitchNow + restHeadNow + upperNow.pitch + np.pitch, swayYaw + np.yaw, tiltRollNow + swayRoll + patRollNow + upperNow.roll + np.roll);
}

namespace {
Companion* cachedInstance = nullptr;
}

Companion* Companion::Instance() {
  if (!instanceGo) return nullptr;
  if (!cachedInstance) cachedInstance = instanceGo->GetComponent<Companion*>();
  return cachedInstance;
}

void Companion::EnsureSpawned() {
  if (instanceGo) return;
  auto go = UnityEngine::GameObject::New_ctor("PalSaber");
  UnityEngine::Object::DontDestroyOnLoad(go);
  instanceGo = go;
  go->AddComponent<Companion*>();
}

void Companion::Awake() {
  Guard("Companion::Awake", [&] {
    {
      state = new CompanionState();
      state->self = get_transform();
      state->brain.Init();
      if (Memory::Ready()) TakeMemory();
      state->Rebuild();
      Voice::OnWords([](char const* words) {
        if (auto c = Companion::Instance(); c && c->state) c->state->bubble.Show(words);
      });
    }
    Refresh();
  });
}

void Companion::TakeMemory() {
  state->memory = Memory::Load();
  state->memoryIn = true;
  state->memory.sessions++;
  Catch::SetBest(state->memory.bestRally);
  state->mood.affection = state->memory.affection;
  if (state->memory.sessions == 1 && Memory::AwaySeconds() != -3) state->mood.affection = SettledAffection(1);
  int64_t now = (int64_t)std::time(nullptr);
  if (state->memory.lastSeen > 0 && now - state->memory.lastSeen > 12 * 3600) state->mood.valence = 0.85f;
  state->memory.lastSeen = now;
  state->personality.affectionHome = SettledAffection(state->memory.sessions);
  if (FirstMeeting::Now().newPlayer) state->memory.affection = state->mood.affection, state->memory.Save();
}
void Companion::RetakeMemory() {
  state->memory.affection = state->mood.affection;
  state->memory = Memory::Retake(state->memory);
  state->memory.lastSeen = (int64_t)std::time(nullptr);
  state->mood.affection = state->memory.affection;
  state->memory.Save();
  Catch::SetBest(state->memory.bestRally);
  state->personality.affectionHome = SettledAffection(state->memory.sessions);
}

void Companion::OnDestroy() {
  if (cachedInstance == this) cachedInstance = nullptr;
  Guard("Companion::OnDestroy", [&] {
    if (!state) return;
    if (state->memoryIn) {
      state->memory.affection = state->mood.affection;
      state->memory.lastSeen = (int64_t)std::time(nullptr);
      state->memory.Save(true);
    }
    state->bubble.Destroy();
    Rivalry::Destroy();
    Tips::Destroy();
    if (state->chair) UnityEngine::Object::Destroy(state->chair.ptr());
    if (state->sofaGo) UnityEngine::Object::Destroy(state->sofaGo.ptr());
    state->brain.Abort(*state);
    RpsHand::Clear();
    HandHaptics::StopAll();
    delete state;
    state = nullptr;
  });
}

void Companion::Refresh() {
  Guard("Companion::Refresh", [&] {
    if (!state) return;
    auto& cfg = getPluginConfig();
    state->personality = CurrentPersonality().mood;
    state->personality.affectionHome = SettledAffection(state->memory.sessions);
    bool dead = !state->body || !state->body->Alive();
    if (dead || state->builtFor != cfg.Character.GetValue()) {
      if (dead) WARN("Companion: body missing, rebuilding");
      state->Rebuild();
    }
    auto ctx = Context::Current();
    bool show = cfg.Enabled.GetValue() &&
                (ctx == GameContext::Menu || (ctx == GameContext::Song && cfg.InSong.GetValue()));
    state->SetVisible(show);
    if (ctx == GameContext::Menu) state->Dress();
  });
}

void Companion::WakeBrain() {
  if (state) state->brain.Wake();
}
void Companion::YouCall(PalSaber::YourCall const& call) {
  if (!state) return;
  if ((state->held || state->patWith >= 0) && std::string_view(call.answer) == "hand-saber") return state->brain.ForceNext(call.answer);
  if (state->held || state->patWith >= 0) {
    if (call.busy) call.busy(*state, state->held ? "holding hands" : "a pat");
    return;
  }
  state->brain.YouCall(call);
}
bool Companion::CallWaits(char const* answer) { return state && state->brain.Calls(answer); }
void Companion::Attend(float seconds) {
  if (state) state->brain.Attend(seconds);
}
void Companion::ForceIntention(std::string const& id) {
  if (state) state->brain.ForceNext(id);
}

bool Companion::Palm(bool right, UnityEngine::Vector3& out) {
  V3 p;
  if (!state || !state->body || !state->body->Alive() || !state->body->PalmPosition(right, p)) return false;
  out = p;
  return true;
}

std::string Companion::CurrentIntention() { return state ? state->brain.CurrentId() : std::string(); }

void Companion::OnSongEvent(int event, int value) {
  Guard("Companion::OnSongEvent", [&] {
    if (state) state->OnSongEvent((Song::Event)event, value);
  });
}

bool Companion::WhereSheStands(UnityEngine::Vector3& feet, UnityEngine::Vector3& head, UnityEngine::Quaternion& facing) {
  if (!state || !state->body || !state->body->Alive()) return false;
  V3 hips;
  if (!state->body->HipsPosition(hips)) hips = get_transform()->get_position();
  feet = v3(hips.x, get_transform()->get_position().y, hips.z);
  head = state->body->HeadPivot()->get_position();
  facing = get_transform()->get_rotation();
  return true;
}

void Companion::Update() {
  Guard("Companion::Update", [&] {
    MenuLaser::Tick();
    if (!state) return;
    float dt = std::min(UnityEngine::Time::get_deltaTime(), 0.1f);
    Context::Poll(dt);
    DuelLane::Tick(dt);
    Exertion::Tick(std::min(UnityEngine::Time::get_unscaledDeltaTime(), 0.25f));
    SealedFiles::RunPending();
    if (!state->memoryIn && Memory::Ready()) TakeMemory();
    else if (state->memoryIn && Memory::Stale()) RetakeMemory();
    if (!state->body || !state->body->Alive()) return;
    auto root = state->body->Root();
    if (!root->get_gameObject()->get_activeInHierarchy()) return;

    auto& s = *state;
    s.body->BeforeAnimate(HandOver::PauseRealTime() ? UnityEngine::Time::get_unscaledDeltaTime() : UnityEngine::Time::get_deltaTime(),
                          UnityEngine::Time::get_unscaledDeltaTime());
    s.time += dt;
    s.UpdateWorld(dt);
    if (s.world.context == GameContext::Song) {
      auto song = Song::Current();
      if (song.active && song.rotating) {
        s.SetVisible(false);
        return;
      }
    }
    s.mood.Tick(dt, s.personality, s.world.nightFactor);
    if (float tired = 0; Exertion::TakeConcern(tired)) s.mood.On(Feel::PlayerTired, s.personality, tired);
    if (float ev = 0; Rhythm::TakeEvening(ev)) s.mood.On(Feel::Evening, s.personality, ev);
    {
      auto const& act = Activities::For(s.holdingWith >= 0 ? "walk-together" : s.brain.CurrentName());
      float ceiling = s.personality.EnergyCeiling(s.world.nightFactor);
      if (act.flags & Activities::Deep) ceiling = std::min(1.0f, ceiling + 0.15f);
      s.mood.Spend(act.effect, dt, ceiling);
      s.motion.SetTiredPace(0.8f + 0.2f * std::clamp((s.mood.energy - 0.1f) / 0.35f, 0.0f, 1.0f));
      bool tiredWalk = s.world.context == GameContext::Menu && !SaberPlayDriver::Active();
      if (s.body) s.body->SetWalkTired(tiredWalk ? std::clamp((0.35f - s.mood.energy) / 0.20f, 0.0f, 1.0f) : 0.0f);
      float heavy = std::min(1.0f, std::clamp((0.4f - s.mood.energy) / 0.3f, 0.0f, 1.0f) + 0.3f * s.world.nightFactor);
      if (s.body) s.body->SetHeavy(tiredWalk ? heavy : 0.0f);
      Tired::Tick(dt);
      if (s.world.context == GameContext::Song && !Song::Current().paused) {
        if (SaberPlayDriver::Active() || Duel::SideBySide()) s.songPlayed += dt, s.CountHerPlaying(dt);
        else s.songWatched += dt, s.songHandKnown[0] = s.songHandKnown[1] = false;
      } else {
        s.songHandKnown[0] = s.songHandKnown[1] = false;
      }
    }
    s.UpdatePlayUrge(dt);
    HerScores::Update(dt);
    SongRestore::Update(dt);
    Singing::Update(s, dt);
    if (s.songChair && Song::Which() != s.songChairWhich) s.ChairOutOfSong(), ((void)0);
    if (Spectator::Update(dt, s.brain.CurrentId() == "pom-poms" || s.brain.CurrentId() == "watch-sit")) s.brain.Wake();
    if (s.world.sinceLookedAt > 90) {
      s.ignoredTimer -= dt;
      if (s.ignoredTimer <= 0) {
        s.ignoredTimer = 60;
        s.mood.On(Feel::IgnoredAMinute, s.personality);
      }
    }
    if (!s.held) {
      bool waits = s.UpdateResume(dt);
      if (waits) {
      } else if ((s.patWith < 0 && !s.nose.pinch.Busy()) || s.PlayingNow() || HandOver::HasPending() || s.brain.CurrentId() == "hand-saber") {
        s.brain.Tick(s, dt, s.time, kChaos);
      }
      if (!s.endForRefusedWalk.empty()) {
        if (s.brain.CurrentId() == s.endForRefusedWalk) {
          s.brain.Abort(s);
        }
        s.endForRefusedWalk.clear();
      }
      bool front = HandOver::PassInFront();
      s.motion.SetYou(s.lastPlayerHead, s.world.context == GameContext::Song && !front ? 1.3f : 0, front);
      float mdt = HandOver::PauseRealTime() ? std::min(UnityEngine::Time::get_unscaledDeltaTime(), 0.1f) : dt;
      s.motion.Update(mdt);
      s.UpdateSeats(mdt);
      Spot moved;
      if (s.motion.PushedSeatMoved(moved)) {
        s.seat = moved;
        s.SeatObstacles();
      }
    } else if (s.world.context == GameContext::Menu && (HandOver::HasPending() || s.brain.CurrentId() == "hand-saber")) {
      s.brain.Tick(s, dt, s.time, kChaos, "hand-saber");
    }
    s.UpdateGroove(dt);
    s.UpdatePassage(dt);
    s.UpdateNiceTrick(dt);
    s.saidTimer -= dt;
    s.saveTimer -= dt;
    if (Memory::TakeSaveSoon()) s.saveTimer = 0;
    if (Catch::Best() > s.memory.bestRally && !Catch::Playing()) s.saveTimer = 0;
    if (s.saveTimer <= 0 && !Song::Current().active && s.memoryIn) {
      s.saveTimer = 60;
      s.memory.affection = s.mood.affection;
      s.memory.bestRally = Catch::Best();
      s.memory.lastSeen = (int64_t)std::time(nullptr);
      s.memory.Save();
    }
  });
}

void Companion::LateUpdate() {
  Guard("Companion::LateUpdate", [&] {
    if (!state) return;
    if (!state->body || !state->body->Alive()) {
      Rivalry::Update(false);
      Tips::Off();
      HandHaptics::StopAll();
      return;
    }
    if (state->spawnStep) state->StepSpawn();
    auto root = state->body->Root();
    auto& s = *state;
    bool visible = root->get_gameObject()->get_activeInHierarchy();
    float dt = std::min(UnityEngine::Time::get_deltaTime(), 0.1f);
    bool paused = s.world.context == GameContext::Song && Song::Current().paused;
    bool realTime = HandOver::PauseRealTime();
    s.body->RealTime(realTime);
    float bdt = realTime ? std::min(UnityEngine::Time::get_unscaledDeltaTime(), 0.1f) : dt;
    float pdt = paused ? std::min(UnityEngine::Time::get_unscaledDeltaTime(), 0.1f) : dt;

    V3 playerHead, playerFwd;
    Q playerRot{0, 0, 0, 1};
    {
      auto cam = UnityEngine::Camera::get_main();
      if (!cam) {
        HandHaptics::StopAll();
        return;
      }
      auto camT = cam->get_transform();
      playerHead = camT->get_position();
      playerFwd = camT->get_forward();
      playerRot = camT->get_rotation();
    }
    {
      bool still = s.world.context == GameContext::Menu && s.motion.CurrentPosture() == Posture::Seated && !s.motion.Busy() && !s.motion.Lying();
      bool armsFree = s.nose.armW <= 0 && s.holdingWith < 0 && s.pendingHold < 0 && s.patHeadLeft <= 0 && s.waveTime < 0 && s.beckonBackW <= 0.01f && s.pointFresh <= 0 &&
                      s.holdOut[0].now <= 0.01f && s.holdOut[1].now <= 0.01f && s.movedHand[0].now <= 0.01f && s.movedHand[1].now <= 0.01f &&
                      s.gameHands.fresh <= 0 && s.no.t < 0 && !HighFive::ArmBusy() && !Catch::ArmBusy() && !SaberPlayDriver::ArmBusy() && !HandOver::ArmBusy() &&
                      HandProps::Active() == HandProps::Kind::None;
      SitPose::LateUpdate(*s.body, still, armsFree, playerHead, playerFwd, pdt);
      FloorSit::LateUpdate(*s.body, s.self, pdt);
      if (s.world.context == GameContext::Menu && s.self) FloorSit::WatchYou(playerHead, playerFwd, s.self->get_position().y, pdt);
      else FloorSit::ForgetYou();
    }
    V3 headPos = s.body->HeadPivot()->get_position();
    {
      bool low = s.motion.CurrentPosture() == Posture::Seated || s.motion.Lying();
      V3 over = headPos;
      if (float top; s.bubble.Wanted() && s.body->WornTop(top) && top + 0.02f > headPos.y + 0.17f) over.y += top + 0.02f - (headPos.y + 0.17f);
      s.bubble.Update(visible && !Duel::SideBySide(), over, s.self ? s.self->get_position().y : 0.0f, low, playerHead, playerFwd,
                      s.world.context == GameContext::Song, dt);
    }
    Rivalry::Update(visible && s.world.context == GameContext::Menu);
    if (!visible) {
      HandHaptics::StopAll();
      Voice::Stop();
      Tips::Off();
      return;
    }
    {
      Tips::Frame tf;
      tf.head = playerHead, tf.forward = playerFwd, tf.her = headPos, tf.hasHer = true;
      tf.menu = s.world.context == GameContext::Menu, tf.song = s.world.context == GameContext::Song, tf.paused = paused;
      tf.intention = s.brain.CurrentId();
      tf.asking.rps = Rps::Asking();
      tf.gentle = FirstMeeting::Gentle();
      tf.calm = tf.menu && s.brain.ForYou(s) == LeaveIt::Now && s.world.sinceSongEnded > 20 && !HandOver::HasPending();
      V3 herFwd = flat(get_transform()->get_forward()), toYou = flat(sub(playerHead, headPos));
      tf.herToYou = len(herFwd) > 0.1f && len(toYou) > 0.1f ? std::acos(clamp(dot(norm(herFwd), norm(toYou)), -1.0f, 1.0f)) * RAD : 180;
      Tips::Update(tf);
    }

    V3 ahead;
    if (s.motion.LookAhead(ahead)) s.gaze.LookAhead(ahead, 0.25f);
    float slow = s.world.context == GameContext::Menu ? s.body->Slowed() : 1.0f, sdt = dt * slow, spdt = pdt * slow;
    Gaze::Input in{get_transform()->get_rotation(), headPos, playerHead, playerFwd, spdt};
    float up = 1 - smoothstep(s.motion.LieBlend());
    s.body->ApplyHead(slerp(euler(0, 0, 0), qmul(s.gaze.Update(in), s.HeadExtra(spdt)), up));
    s.WatchHead(pdt);
    {
      auto head = s.body->HeadPivot();
      V3 mouth = add(headPos, rot(qmul(s.gaze.BodyRotation(), s.gaze.HeadLocal()), v3(0, 0.03f, 0.09f)));
      bool map = s.world.context == GameContext::Song;
      if (head) Voice::Tick(s.self, mouth, map ? Voice::Place::Map : Voice::Place::Menu);
      HandProps::Mouth(mouth, qmul(s.gaze.BodyRotation(), s.gaze.HeadLocal()));
      MusicNotes::LateUpdate(headPos, playerHead, map, pdt);
    }
    if (s.gaze.ShiftedThisFrame() && Rng::Chance(0.5f)) s.blinker.Request();
    if (s.gaze.MutualGaze()) s.mood.On(Feel::EyeContact, s.personality, dt);
    auto calm = s.StareAllow(paused);
    if (!paused) s.UpdateTiltGame(playerRot, playerHead, headPos, calm, dt);
    if (s.tiltGame.Active()) calm.react = calm.gestures = calm.clips = calm.turn = false;
    s.stare.Update(s, s.gaze, s.face, s.body.get(), s.self, s.gaze.BeingWatched(), calm, pdt);
    s.lastPlayerHead = playerHead;
    if (s.placed && s.placedFor == GameContext::Song) {
      s.carryFromSong = flat(sub(s.Position(), playerHead));
      s.carriedAt = UnityEngine::Time::get_realtimeSinceStartup();
    }
    s.UpdateFace(pdt);
    if (s.face.EyesShifted() && Rng::Chance(0.3f)) s.blinker.Request();
    s.eyesShut -= pdt;
    s.eyesShutNow += ((s.eyesShut > 0 ? (s.motion.Lying() ? 1.0f : 0.85f) : 0.0f) - s.eyesShutNow) * damp(10, pdt);
    s.body->ApplyBlink(std::max(s.blinker.Update(pdt), s.eyesShutNow) * (1 - s.face.LidClosure()));
    s.body->ApplyBreath(s.breath.Update(pdt) * up);
    s.UpdateBow(dt);
    s.pat.Update(pdt);
    s.UpdatePat(pdt, headPos, paused);
    if (s.patWith >= 0 || s.patHeadLeft > 0 || s.nose.pinch.Held() || s.nose.pinch.Now().boop > 0.05f) HandOver::Touching();
    s.held = s.UpdateHolding(dt, s.pat.Grips());
    for (int c = 0; c < 2; c++) {
      HandOver::IgnoreGrip(c, s.patClaims[c] || HighFive::ArmBusy());
      if (HighFive::NearPalm(c) && !(c == s.askedHand && HighFive::Up())) s.pat.SetAtHead(c, true);
    }
    if (s.patWith >= 0) HandHaptics::Update(s.hapticNear, s.patNear, s.patFake ? -1 : s.patWith, 0, true, s.patRub.Level());
    else HandHaptics::Update(s.hapticNear, s.patNear, s.hapticFake ? -1 : s.holdingSecond >= 0 ? 2 : s.holdingWith, s.hapticTug);
    auto ballgame = s.CatchInput(playerHead, playerFwd, headPos);
    {
      V3 at = s.self->get_position();
      s.body->SetHop(s.hop.Step(s.motion.Dashing() && !paused, len(flat(sub(at, s.hopLast))), bdt));
      s.hopLast = at;
    }
    Catch::LateUpdate(s, *s.body, s.self, ballgame, dt);
    if (Catch::CallsHer()) {
      if (FloorSit::Active()) FloorSit::AskUp("a ball game");
      else s.brain.ForceNext("play-catch");
    }
    for (int c : {0, 1})
      if (Catch::Owns(c) || Snack::ReachingFor(c)) s.pat.SetAtHead(c, true);
    bool facingIt = dot(norm(playerFwd), norm(sub(headPos, playerHead))) > std::cos(35.0f * DEG);
    int invites = s.UpdateInvites(dt, playerHead, playerFwd);
    for (int c : {0, 1})
      if (invites >> c & 1) s.pat.Forget(c);
    if (invites) s.gestures.Quiet(0.2f);
    auto gesture = HandGestures::Kind::None;
    GameHands::Set(s.world.context == GameContext::Menu && (s.brain.CurrentId() == "rps" || s.rpsPump.Pumping()) ? "rock-paper-scissors"
                   : Tips::Aimed(0) || Tips::Aimed(1)                                                       ? "a tip card under the laser"
                                                                                                             : nullptr,
                   !(s.world.context == GameContext::Menu && (s.brain.CurrentId() == "rps" || s.rpsPump.Pumping())));
    bool gameHands = GameHands::Taken() != nullptr;
    if (s.world.context == GameContext::Menu) {
      HandGestures::Input gi;
      gi.head = playerHead, gi.forward = playerFwd, gi.herHead = headPos;
      gi.game = gameHands;
      for (int c : {0, 1})
        gi.busy[c] = Catch::Owns(c) || s.patClaims[c] || s.patWith == c || s.Holds(c) || s.pendingHold == c || HighFive::ArmBusy() ||
                     s.pat.AtHead(c) || s.pat.Waving(c);
      gesture = s.gestures.Update(gi, dt);
      if (Catch::Playing()) gesture = HandGestures::Kind::None;
      if (gameHands && gesture != HandGestures::Kind::None) {
        gesture = HandGestures::Kind::None;
      }
      bool fiveBusy[2];
      for (int c : {0, 1}) fiveBusy[c] = gi.busy[c] || gameHands || invites == 3 || Catch::Playing() || s.gestures.Shooing(c) || s.gestures.Clapping() || gesture != HandGestures::Kind::None;
      s.UpdateAskedFive(dt, playerHead, headPos, facingIt, fiveBusy);
      for (int c : {0, 1})
        if (gesture != HandGestures::Kind::None || s.gestures.Shooing(c) || s.gestures.Clapping())
          s.pat.Forget(c, gesture != HandGestures::Kind::None || s.gestures.Clapping());
    }
    else if (HighFive::ArmBusy()) {
      bool none[2] = {false, false};
      s.UpdateAskedFive(dt, playerHead, headPos, facingIt, none);
    }
    s.pat.SetPalmRule(s.world.context != GameContext::Song || paused);
    bool waved = s.pat.Waved(playerHead, playerFwd, headPos, dt), beckoned = s.pat.Beckoned(playerHead, playerFwd, headPos, dt);
    if (s.world.context == GameContext::Menu) Rps::YouSee(Rps::InView(playerHead, playerFwd, headPos));
    if (s.world.context == GameContext::Menu && !paused && s.holdingWith < 0) {
      Rps::Input ri;
      ri.head = playerHead, ri.forward = playerFwd, ri.her = headPos;
      std::string doing = s.brain.CurrentId();
      bool sabers = doing.starts_with("solo-") || doing == "hand-saber" || HandOver::HasPending() || MenuHandles::AnyHers();
      for (int h : {0, 1}) {
        if (auto k = PlayerHands::Get(h)) ri.has[h] = true, ri.hand[h] = k->get_position();
        bool ball = Rps::BallKeeps(Catch::Owns(h), Catch::OnlyNear(h), Catch::AsksYou());
        ri.busy[h] = ball || s.patClaims[h] || s.patWith == h || s.Holds(h) || s.pendingHold == h || s.pat.AtHead(h);
      }
      ri.asked = Rps::Asking();
      bool pumped = s.rpsPump.Update(ri, dt);
      if (!pumped && ri.asked && s.rpsPump.Note() && s.time - s.pumpNoteAt > 0.5f)
        s.pumpNoteAt = s.time, ((void)0);
      if (pumped) {
        float now = UnityEngine::Time::get_realtimeSinceStartup();
        pumpedAt = now;
        Rps::Blocks b;
        b.yourSaber = sabers;
        b.herOwn = Catch::Playing();
        bool inRps = doing == "rps";
        LeaveIt leave = inRps ? LeaveIt::Own : s.brain.ForYou(s);
        b.dropped = b.herOwn && !b.yourSaber && (leave == LeaveIt::Now || leave == LeaveIt::Soon);
        bool own = leave == LeaveIt::Own && !inRps;
        b.fixed = HighFive::ArmBusy() || (leave == LeaveIt::Busy && !b.herOwn) || own;
        b.onFloor = FloorSit::Active();
        auto answer = s.pumpAnswer.Pumped(b, now);
        waved = beckoned = false;
        if (answer == Rps::Answer::Play || answer == Rps::Answer::Up) {
          bool call = answer == Rps::Answer::Play && !inRps;
          if (call && b.dropped) Catch::GiveWay("rock-paper-scissors");
          Rps::YouPumped(s.rpsPump.fist, s.rpsPump.interval, call);
          s.Nudge("a pump");
          if (answer == Rps::Answer::Up) FloorSit::AskUp("rock paper scissors");
          else if (call)
            s.brain.YouCall({"a pump", "rps",
                             [](Actor& a, char const*) { Rps::CallOver(), a.LookAtPlayer(2), a.ShakeHead(1.0f), a.Face(Expression::Relaxed, 0.5f, 2), a.Say("not now~"); },
                             [](Actor const& a) { return a.Now().context == GameContext::Menu; }});
        } else if (answer == Rps::Answer::YourSaber) {
          static char const* const lines[] = {"one thing at a time~", "hehe, one thing at a time~", "after this one, okay?"};
          s.Nudge("a pump");
          s.LookAtPlayer(2.5f);
          s.Face(Expression::Joy, 0.5f, 2);
          s.HeadTilt(10, 0, 0.6f);
          s.Say(lines[Rng::RangeInt(0, 2)]);
        } else if (answer == Rps::Answer::NotNow) {
          s.Nudge("a pump");
          if (own && s.Lying()) {
            s.Face(Expression::Sleepy, 0.6f, 2);
          } else {
            s.LookAtPlayer(2);
            s.ShakeHead(1.0f);
            s.Face(Expression::Relaxed, 0.5f, 2);
            s.Say(b.herOwn ? "not now~ after this one?" : "not now~");
          }
        }
      }
    } else {
      s.rpsPump = {};
    }
    if (gameHands && (waved || beckoned)) {
      waved = beckoned = false;
    }
    if (Catch::Playing()) waved = beckoned = false;
    if (s.LooksAtYou(headPos, playerHead)) s.lookedAtYouAt = s.time;
    char const* notMeant = nullptr;
    bool inSong = s.world.context == GameContext::Song && !paused;
    if (inSong) {
      auto song = Song::Current();
      float note = Song::TimeToNextNote(song.time) / std::max(0.5f, song.songSpeed);
      s.sinceNote = note < 0.1f ? 0 : s.sinceNote + dt;
      float off = std::acos(std::clamp(dot(norm(playerFwd), norm(sub(headPos, playerHead))), -1.0f, 1.0f)) * RAD;
      s.lookHold.Update(off, dt);
      if (!song.multiplayer && !song.replay) s.UpdateBehind(dt, playerHead, playerFwd, headPos);
      if (!s.lookHold.Really()) notMeant = "no clear look at companion";
      else if (note < 0.4f || s.sinceNote < 0.6f) notMeant = "a note was due";
      if (waved && notMeant) {
        if ((s.waveLog -= 1) < 0) s.waveLog = 9, ((void)0);
        waved = false;
        s.pat.NoWave();
      }
    } else {
      s.lookHold = {}, s.sinceNote = 9, s.behind = {};
    }
    bool seesYou = (beckoned && !waved) || (waved && s.NoticesYou(false));
    if (waved && !(facingIt && seesYou))
      ((void)0);
    if ((waved || beckoned) && facingIt) s.Nudge(waved ? "a wave" : "a beckon");
    if ((waved || beckoned) && facingIt && s.askedHand >= 0 && (HighFive::Up() || !HighFive::ArmBusy())) {
      s.askedHand = -1;
      HighFive::Ask(-1);
      s.brain.ForceNext("");
      if (s.brain.CurrentId() == "high-five") {
        s.brain.Abort(s);
        s.motion.StopHere();
        if (waved) s.waveLater = 0.3f;
      }
    }
    if (waved || beckoned) s.askFive.Spent(), s.askCool = std::max(s.askCool, 1.5f);
    if (s.waveLater > 0) {
      if ((s.waveLater -= dt) <= 0) s.OnWave(true);
    } else if (waved && facingIt && seesYou) s.OnWave();
    else if (beckoned && facingIt && seesYou && !s.held) s.OnBeckon(-1);
    else if (beckoned)
      ((void)0);
    bool scoopCome = s.pat.TakeScoopCome();
    if (waved || beckoned || scoopCome) s.gestures.Quiet(scoopCome ? 5.0f : 1.5f);
    bool scoopShoo = s.pat.TakeScoopShoo();
    bool handsFree = !Catch::Playing() && !gameHands && !HighFive::ArmBusy() && s.holdingWith < 0 &&
                     s.pendingHold < 0 && s.patWith < 0 && !waved && !beckoned;
    if (scoopShoo && handsFree && gesture == HandGestures::Kind::None) gesture = HandGestures::Kind::Shoo;
    static float glanceCool = 0;
    glanceCool -= dt;
    if (s.pat.TakeScoopFlick() && handsFree && facingIt && glanceCool <= 0 && gesture == HandGestures::Kind::None) {
      glanceCool = 3;
      s.gaze.LookAtPlayer(1.0f);
    }
    if (gesture != HandGestures::Kind::None) {
      using K = HandGestures::Kind;
      if (facingIt) s.Nudge(gesture == K::Shoo ? "a shoo" : "a clap");
      if (!s.NoticesYou(true)) ((void)0);
      else if (!facingIt) ((void)0);
      else if (gesture == K::Shoo) s.OnShoo(-1);
      else s.OnClap();
    }
    s.UpdatePauseIdle(paused, pdt);
    s.UpdateWave(paused ? spdt : sdt);
    s.UpdateThumbUp(sdt, playerHead);
    s.UpdateBeckonBack(sdt);
    s.lastPlayerHead = playerHead;
    s.UpdatePointing(sdt);
    for (bool right : {false, true}) s.UpdateHoldOut(right, s.gameHands.fresh > 0 ? dt : sdt);
    Stretch::Apply(*s.body, s.self, sdt);
    s.UpdateMovedHands(sdt);
    s.UpdateGameHands(dt);
    s.UpdateNo(paused ? spdt : dt);
    s.UpdateQuickFive(dt, playerHead, headPos, paused);
    bool fiveLast = SaberPlayDriver::ArmBusy();
    if (!fiveLast) HighFive::LateUpdate(*s.body, playerHead, s.pat.Grips(), paused, pdt);
    HandOver::LateUpdate(s, *s.body, s.self, playerHead, dt);
    if (!Catch::StepsBody() && s.nose.step <= 0 && !s.nose.low) {
      SaberPlayDriver::LateUpdate(s, *s.body, s.self, dt);
    }
    if (fiveLast) HighFive::LateUpdate(*s.body, playerHead, s.pat.Grips(), paused, pdt);
    s.UpdateTrickCheer(sdt, playerHead);
    s.UpdateHeadPat(sdt, playerHead);
    s.UpdateNose(pdt, playerHead);
    MenuHandles::Pose(*s.body, bdt);
    s.body->PostUpdate(bdt);
    Catch::Place(*s.body, ballgame, dt);
    bool handsBusy = s.nose.armW > 0 || HighFive::ArmBusy() || Catch::ArmBusy() || Stretch::Busy() || s.holdingWith >= 0 || s.pendingHold >= 0 || s.patHeadLeft > 0 || s.waveTime >= 0 || s.no.t >= 0 ||
                     s.beckonBackW > 0.01f || s.pointFresh > 0 || s.holdOut[0].now > 0.01f || s.holdOut[1].now > 0.01f || s.movedHand[0].now > 0.01f || s.movedHand[1].now > 0.01f || SaberPlayDriver::ArmBusy() || HandOver::ArmBusy();
    if (s.patWith >= 0 && HandProps::Active() != HandProps::Kind::None && !s.PlayingNow()) s.brain.Abort(s);
    HandProps::LateUpdate(*s.body, root->get_position().y, handsBusy, dt);
    MenuHandles::LateUpdate(*s.body, s.lastPlayerHead, s.world.context == GameContext::Menu || (paused && HandOver::PauseTake() >= 0), bdt);
    s.DrawPointing();
    if (s.world.context == GameContext::Menu) {
      bool popperBusy = s.nose.armW > 0 || HighFive::ArmBusy() || Catch::ArmBusy() || Stretch::Busy() || s.holdingWith >= 0 || s.pendingHold >= 0 || s.patHeadLeft > 0 || s.waveTime >= 0 ||
                        SaberPlayDriver::ArmBusy() || HandOver::ArmBusy() || MenuHandles::Hers(1);
      auto head = s.body->HeadPivot();
      {
        Confetti::LateUpdate(*s.body, root->get_position().y, popperBusy, head ? M::V3(head->get_position()) : M::add(root->get_position(), M::v3(0, 1.55f, 0)), dt);
      }
      WaterBottle::LateUpdate(*s.body, root->get_position().y, popperBusy, dt);
      Snack::LateUpdate(*s.body, root->get_position().y, popperBusy, dt);
      RpsHand::LateUpdate(dt);
    } else {
      Confetti::Clear();
      WaterBottle::Clear();
      Snack::Clear();
      RpsHand::Clear();
    }
  });
}
}
