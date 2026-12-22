#pragma once
#include <stdint.h>
#include <time.h>

namespace okw {

constexpr int SCREEN_W = 368;
constexpr int SCREEN_H = 448;

enum class Scene : uint8_t { Dark, Night, Almost, Wake, Setup };
enum class Screen : uint8_t { Scene, Clock, Edit };

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  bool contains(int px, int py, int slop = 8) const {
    return w > 0 && px >= x - slop && px <= x + w + slop && py >= y - slop && py <= y + h + slop;
  }
};

inline const char *sceneName(Scene s) {
  switch (s) {
    case Scene::Night:  return "moon (stay in bed)";
    case Scene::Almost: return "yellow (almost)";
    case Scene::Wake:   return "green (ok to get up)";
    case Scene::Setup:  return "waiting for time";
    default:            return "dark (daytime)";
  }
}

inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

}  // namespace okw
