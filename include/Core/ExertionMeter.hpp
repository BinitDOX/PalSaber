#pragma once
#include <algorithm>
#include <cmath>

namespace PalSaber::Exertion {
struct Vec {
  float x = 0, y = 0, z = 0;
};
inline Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec operator*(Vec a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float Len(Vec a) { return std::sqrt(Dot(a, a)); }

struct Tuning {
  float armKg = 3.0f;
  float bodyKg = 60.0f;
  float downShare = 0.5f;
  float stepJPerM = 60.0f;
  float velTau = 0.025f;
  float headTau = 0.08f;
  float handDead = 0.15f;
  float maxHandSpeed = 20;
  float maxHeadSpeed = 6;
  float calmW = 15, intenseW = 260;
  float fatigueJ = 180000;
  float tauMenu = 1500, tauStill = 700, tauSeated = 360;
  float seatedDrop = 0.32f;
  float seatedFor = 4;
  float stillHeadMs = 0.06f, stillHandMs = 0.10f, stillFor = 60;
  float duckDrop = 0.22f, duckBack = 0.12f;
};

struct SongResult {
  float work = 0;
  float seconds = 0;
  float watts = 0;
  float peakWatts = 0;
  float armShare = 0;
  int ducks = 0;
  float handPath = 0;
  float headPath = 0;
  float intensity = 0;
  bool intense = false;
};

class Meter {
 public:
  Tuning tune;

  void Frame(float dt, Vec head, Vec left, Vec right, bool leftOk, bool rightOk, bool inSong) {
    if (!(dt > 0) || dt > 0.25f) {
      Restart(head, left, right);
      return;
    }
    clock += dt;
    if (!haveHead) Restart(head, left, right);
    float k = 1 - std::exp(-dt / tune.velTau);
    float body = 0, arms = 0;
    if (Len((head - lastHead) * (1 / dt)) < tune.maxHeadSpeed) {
      Vec was = smoothHead;
      smoothHead = smoothHead + (head - smoothHead) * (1 - std::exp(-dt / tune.headTau));
      Vec d = smoothHead - was;
      headVel = d * (1 / dt);
      body += tune.bodyKg * 9.81f * (d.y > 0 ? d.y : -d.y * tune.downShare);
      float floor = std::sqrt(d.x * d.x + d.z * d.z);
      body += tune.stepJPerM * floor;
      if (inSong) song.headPath += floor;
    } else {
      smoothHead = head, headVel = {};
    }
    lastHead = head;
    Vec const* p[2] = {&left, &right};
    bool ok[2] = {leftOk, rightOk};
    float handSpeed = 0;
    for (int h = 0; h < 2; h++) {
      if (!ok[h] || !handKnown[h]) {
        handKnown[h] = ok[h], lastHand[h] = *p[h], handVel[h] = {};
        continue;
      }
      Vec v = (*p[h] - lastHand[h]) * (1 / dt);
      lastHand[h] = *p[h];
      if (Len(v) > tune.maxHandSpeed) {
        handVel[h] = {};
        continue;
      }
      Vec was = handVel[h];
      handVel[h] = handVel[h] + (v - handVel[h]) * k;
      Vec a = (handVel[h] - was) * (1 / dt);
      float s = Len(handVel[h]);
      float swing = std::clamp((s - tune.handDead) / tune.handDead, 0.0f, 1.0f);
      arms += swing * tune.armKg * (std::fabs(Dot(a, handVel[h])) + 9.81f * std::max(0.0f, handVel[h].y)) * dt;
      handSpeed = std::max(handSpeed, s);
      if (inSong) song.handPath += s * dt;
    }
    float work = body + arms;
    float c = 1 - std::exp(-dt / 0.5f);
    calmHead += (Len(headVel) - calmHead) * c, calmHand += (handSpeed - calmHand) * c;
    UpdateRest(dt, smoothHead.y, calmHead, calmHand, inSong);
    fatigue += work;
    if (!inSong) {
      float tau = seated ? tune.tauSeated : still ? tune.tauStill : tune.tauMenu;
      fatigue *= std::exp(-dt / tau);
    }
    if (inSong && songOn) {
      song.work += work, songArms += arms, song.seconds += dt;
      bucket += work, bucketT += dt;
      if (bucketT >= 1) {
        window[windowAt] = bucket;
        windowAt = (windowAt + 1) % kWindow;
        windowN = std::min(windowN + 1, kWindow);
        bucket = bucketT = 0;
        if (windowN == kWindow) {
          float sum = 0;
          for (float w : window) sum += w;
          song.peakWatts = std::max(song.peakWatts, sum / kWindow);
        }
      }
    }
  }

  void SongStart() {
    song = {};
    songArms = bucket = bucketT = 0;
    windowN = windowAt = 0;
    songOn = true;
    ducking = false;
  }
  bool InSong() const { return songOn; }
  SongResult SongEnd() {
    songOn = false;
    SongResult r = song;
    if (r.seconds > 0) r.watts = r.work / r.seconds;
    if (r.peakWatts <= 0) r.peakWatts = r.watts;
    r.armShare = r.work > 0 ? songArms / r.work : 0;
    r.intensity = Scale(r.watts);
    r.intense = r.seconds >= 60 && (r.watts >= tune.intenseW || (r.seconds >= 120 && r.peakWatts >= 1.5f * tune.intenseW && r.watts >= 0.8f * tune.intenseW));
    songs++;
    if (r.seconds >= 30) playSeconds += r.seconds;
    last = r;
    return r;
  }
  float Scale(float watts) const { return std::max(0.0f, (watts - tune.calmW) / (tune.intenseW - tune.calmW)); }

  float Fatigue() const { return fatigue; }
  float Level() const { return fatigue / tune.fatigueJ; }
  bool Seated() const { return seated; }
  bool Still() const { return still; }
  bool Resting() const { return seated || still; }
  float RestSeconds() const { return restFor; }
  float StandingHeight() const { return standH; }
  float HeadHeight() const { return headY; }
  float SessionSeconds() const { return clock; }
  float PlaySeconds() const { return playSeconds; }
  int Songs() const { return songs; }
  SongResult const& Last() const { return last; }
  SongResult const& Current() const { return song; }
  float LevelAfterRest(float seconds, bool sitting) const {
    return Level() * std::exp(-seconds / (sitting ? tune.tauSeated : tune.tauStill));
  }
  void SetFatigue(float level) { fatigue = std::max(0.0f, level) * tune.fatigueJ; }

 private:
  void Restart(Vec head, Vec left, Vec right) {
    lastHead = smoothHead = head, lastHand[0] = left, lastHand[1] = right;
    headVel = handVel[0] = handVel[1] = {};
    haveHead = true;
    handKnown[0] = handKnown[1] = false;
  }
  void UpdateRest(float dt, float y, float headSpeed, float handSpeed, bool inSong) {
    headY = y;
    if (y < 0.5f || y > 2.6f) return;
    if (standH <= 0) {
      warm += dt;
      if (warm < 3) return;
      standH = y;
    }
    bool low = y < standH - tune.seatedDrop;
    if (!low || y > standH) standH += (y - standH) * (1 - std::exp(-dt / (y > standH ? 1.5f : 1200.0f)));
    if (inSong && songOn) {
      if (!ducking && y < standH - tune.duckDrop) ducking = true, song.ducks++;
      else if (ducking && y > standH - tune.duckBack) ducking = false;
    }
    if (inSong) {
      lowFor = stillFor = 0, seated = still = false, restFor = 0;
      return;
    }
    lowFor = low ? std::min(lowFor + dt, tune.seatedFor) : std::max(0.0f, lowFor - 2 * dt);
    bool calm = headSpeed < tune.stillHeadMs && handSpeed < tune.stillHandMs;
    stillFor = calm ? std::min(stillFor + dt, tune.stillFor) : std::max(0.0f, stillFor - 4 * dt);
    bool wasResting = seated || still;
    if (!seated && lowFor >= tune.seatedFor) seated = true;
    else if (seated && y > standH - 0.6f * tune.seatedDrop) seated = false, lowFor = 0;
    if (!still && stillFor >= tune.stillFor) still = true;
    else if (still && stillFor < tune.stillFor * 0.6f) still = false;
    restFor = seated || still ? (wasResting ? restFor + dt : 0) : 0;
  }

  static constexpr int kWindow = 10;
  float clock = 0;
  bool haveHead = false;
  Vec lastHead, smoothHead, headVel, lastHand[2], handVel[2];
  float calmHead = 1, calmHand = 1;
  bool handKnown[2] = {false, false};
  float fatigue = 0;
  bool songOn = false;
  SongResult song, last;
  float songArms = 0, bucket = 0, bucketT = 0, window[kWindow] = {};
  int windowAt = 0, windowN = 0, songs = 0;
  float playSeconds = 0;
  float standH = -1, warm = 0, headY = 0, lowFor = 0, stillFor = 0, restFor = 0;
  bool seated = false, still = false, ducking = false;
};
}
