#pragma once
namespace PalSaber {
class PressOwner {
 public:
  void See(bool left, bool right) {
    frame++;
    bool now[2] = {left, right};
    for (int h : {0, 1}) {
      if (now[h] && !down[h]) since[h] = frame;
      down[h] = now[h];
    }
  }
  int Of(int pointer) const {
    if (down[0] != down[1]) return down[0] ? 0 : 1;
    if (!down[0]) return -1;
    return since[0] != since[1] ? (since[0] > since[1] ? 0 : 1) : pointer;
  }

 private:
  bool down[2] = {false, false};
  long since[2] = {0, 0}, frame = 0;
};
}
