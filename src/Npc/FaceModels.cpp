#include "Npc/FaceModels.hpp"

#include "Core/Characters.hpp"

#include <string>

namespace PalSaber {
namespace {
constexpr char const* kMiku = R"json({
  "shapes": {"ワ": {"emotion": "extra", "region": "mouth"},
             "▲": {"emotion": "extra", "region": "mouth"},
             "い": {"emotion": "extra", "region": "mouth"},
             "え": {"emotion": "extra", "region": "mouth"},
             "う": {"emotion": "extra", "region": "mouth"},
             "お": {"region": "mouth"},
             "にっこり": {"region": "mouth"},
             "はぅ": {"closes": 1}},
  "eyes": {"gain": 0.6, "upRange": 14, "leftBones": ["Eye_L", "LeftEye"], "rightBones": ["Eye_R", "RightEye"]},
  "expressions": {
    "joy": {"にこり": 1, "にっこり": 0.8, "ワ": 0.55},
    "shy": {"困る": 1, "ウィンク２": 0.35, "ウィンク２右": 0.35, "にっこり": 1, "口角上げ": 0.6, "ワ": 0.22},
    "smug": {"じと目": 1, "怒り": 0.45, "にっこり": 1, "口横広げ": 0.5, "ワ": 0.35, "ウィンク２": 0.15, "ウィンク２右": 0.15},
    "sleepy": {"ウィンク２": 0.95, "ウィンク２右": 0.95, "困る": 0.6, "お": 0.25},
    "relaxed": {"ウィンク２": 0.4, "ウィンク２右": 0.4, "にっこり": 1, "にこり": 0.6},
    "surprised": {"びっくり": 1, "上": 1, "瞳小": 0.45, "お": 0.6},
    "sad": {"困る": 1, "口角下げ": 1, "ウィンク２": 0.45, "ウィンク２右": 0.45, "▲": 0.55},
    "angry": {"怒り": 1, "じと目": 0.9, "口角下げ": 1, "▲": 0.9},
    "disgusted": {"怒り": 1, "じと目": 1, "ウィンク２": 0.3, "ウィンク２右": 0.3, "口角下げ": 1, "い": 1},
    "scared": {"びっくり": 0.8, "困る": 1, "瞳小": 0.6, "▲": 0.7},
    "half-lidded": {"じと目": 1, "ウィンク２": 0.4, "ウィンク２右": 0.4},
    "cry": {"困る": 1, "ウィンク２": 0.42, "ウィンク２右": 0.42, "口角下げ": 1, "▲": 1, "え": 0.4},
    "wink": {"ウィンク": 1, "にっこり": 0.6, "ワ": 0.5},
    "joy!": {"ウィンク": 1, "ウィンク右": 1, "にこり": 1, "ワ": 0.9},
    "pout": {"怒り": 0.3, "じと目": 0.27, "口角下げ": 1, "▲": 0.7, "困る": 0.4},
    "scrunch": {"はぅ": 1, "怒り": 0.7, "困る": 0.5, "う": 0.7, "口角下げ": 0.6}},
  "micros": {
    "browflash": {"上": 1, "びっくり": 0.7, "瞳小": 0.2},
    "twitch": {"ワ": 0.3, "にっこり": 1},
    "smirk": {"じと目": 0.7, "にっこり": 1, "ワ": 0.32},
    "frown": {"怒り": 1, "じと目": 0.5},
    "squint": {"ウィンク２": 0.4, "ウィンク２右": 0.4},
    "pout": {"▲": 0.7, "口角下げ": 1, "困る": 0.4}}
})json";

constexpr char const* kKirito = R"json({
  "shapes": {"Pupil": {"emotion": "extra", "region": "eyes"},
             "△": {"emotion": "extra", "region": "mouth"},
             "∧.001": {"emotion": "extra", "region": "mouth"},
             "U E E": {"emotion": "extra", "region": "mouth"},
             "U.001": {"emotion": "extra", "region": "mouth"},
             "Laugh Big Mouth": {"emotion": "extra", "region": "mouth"},
             "Oh": {"region": "mouth"},
             "Smile.001": {"region": "mouth"},
             "ω": {"region": "mouth"},
             "Big Cry": {"region": "mouth"},
             "Mad Left": {"region": "mouth"},
             "Blink Happy.001": {"closes": 1}},
  "eyes": {"gain": 0.45, "upRange": 18},
  "expressions": {
    "joy": {"Laugh": 0.6, "Laugh Big Mouth": 0.5, "Cheerful": 1, "Up2": 0.5, "Smile.001": 1},
    "shy": {"Sadness.001": 1, "Blink Happy.001": 0.42, "Laugh": 0.33, "Smile.001": 1},
    "smug": {"Grinning Left": 1, "Blink Happy.001": 0.45, "Laugh": 0.3, "Up2": 0.3},
    "sleepy": {"Blink Happy.001": 1, "Sadness.001": 0.6, "U.001": 0.5},
    "relaxed": {"Blink Happy.001": 0.55, "Cheerful": 1, "Smile.001": 1, "Laugh": 0.25},
    "half-lidded": {"Blink Happy.001": 0.7, "U E E": 0.5},
    "surprised": {"Surprised": 1, "Up2": 1, "Pupil": 0.5, "Oh": 0.6},
    "sad": {"Sadness.001": 1, "Blink Happy.001": 0.3, "∧.001": 1, "U E E": 0.5},
    "angry": {"Anger.001": 1, "Serious.001": 0.3, "U E E": 0.8},
    "disgusted": {"Anger.001": 1, "Blink Happy.001": 0.4, "U E E": 1, "Mad Left": 0.6},
    "scared": {"Surprised": 1, "Sadness.001": 1, "Up2": 0.5, "Pupil": 1, "Big Cry": 0.45},
    "cry": {"Big Cry": 0.75, "Sadness.001": 1, "Blink Happy.001": 0.5},
    "wink": {"Wink.001": 1, "Laugh": 0.6},
    "joy!": {"Blink Happy.001": 1, "Cheerful": 1, "Laugh": 1},
    "pout": {"Anger.001": 0.45, "∧.001": 1, "U E E": 0.6, "Sadness.001": 0.3},
    "scrunch": {"Blink Happy.001": 0.9, "Anger.001": 1, "U E E": 1, "∧.001": 0.6}},
  "micros": {
    "browflash": {"Up2": 1, "Surprised": 1, "Pupil": 0.2},
    "twitch": {"Grinning Left": 0.8},
    "smirk": {"Grinning Left": 1, "Blink Happy.001": 0.3, "Up2": 0.4},
    "frown": {"Anger.001": 0.9},
    "squint": {"Blink Happy.001": 0.4},
    "pout": {"U E E": 0.9, "Sadness.001": 0.4}}
})json";

}

char const* BuiltInFaceFile(std::string const& model) {
  std::string_view face = Characters::For(model).face;
  return face == "miku" ? kMiku : face == "kirito" ? kKirito : nullptr;
}
}
