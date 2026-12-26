#pragma once
#include "Brain/Mood.hpp"
#include "Npc/Face.hpp"

namespace PalSaber::RestLook {
enum class Pose { Calm, Content, Hyped, Sulking, Tired };
char const* Name(Pose p);
Pose PoseOf(Mood const& m, Pose last = Pose::Calm);
struct Look {
  Expression e = Expression::Relaxed;
  float weight = 0.1f;
};
Look FaceFor(Mood const& m, float nightFactor, Pose pose);
struct Body {
  float speed = 1, slouch = 0, headDown = 0;
};
Body BodyFor(Mood const& m);
}
